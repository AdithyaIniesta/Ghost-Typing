"use strict";

const $ = (id) => document.getElementById(id);
const token = new URLSearchParams(location.search).get("t") || "";
const screens = ["home", "choice", "create", "typing", "finished", "ended"];
const PAUSE_LIMIT = 5000; // longer gaps between keys count as reading, not typing

const defaults = { theme: "blueprint", ink: "green", line: "auto", typo: "backspace", scope: "all", size: 24 };
let settings = { ...defaults };
let session = null;   // what the program told us about the notebook
let typingCells = [];   // only the cells that are typed
let current = null;   // the cell on the desk, see openCell()
let busy = false;     // a save is running
let closed = false;   // the program has ended

/* ---------- Talking to the program ---------- */

async function call(name, body = {}) {
  let response;
  try {
    response = await fetch("/api/" + name, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-Token": token },
      body: JSON.stringify(body),
    });
  } catch {
    throw new Error("Ghost Type isn't running any more. Start it again; every finished cell is saved.");
  }
  const result = await response.json().catch(() => ({ error: "The program sent an unreadable answer" }));
  if (!response.ok) throw new Error(result.error || "Something went wrong");
  return result;
}

function showProblem(message, retry) {
  $("problem-text").textContent = message;
  $("problem-retry").hidden = !retry;
  $("problem-retry").onclick = () => { hideProblem(); retry(); };
  $("problem").hidden = false;
}
function hideProblem() {
  $("problem").hidden = true;
  focusKeys();
}

/** Runs an action and shows its error, with a retry button if `retry` is given. */
async function attempt(action, retry) {
  try {
    await action();
    return true;
  } catch (error) {
    showProblem(error.message, retry);
    return false;
  }
}

/* ---------- Screens ---------- */

function show(name) {
  for (const screen of screens) $(screen).hidden = screen !== name;
}

function apply(state) {
  if (state.settings) settings = { ...defaults, ...state.settings };
  applySettings();
  $("problem").hidden = true;
  session = null;
  current = null;
  if (state.screen === "typing") startTyping(state.session);
  else if (state.screen === "choice") showChoice(state.choice);
  else if (state.screen === "create") showCreate(state.create);
  else showHome(state);
}

function showHome(state) {
  document.title = "Ghost Type";
  const list = $("recent-list");
  list.replaceChildren(...state.recent.map((path) => {
    const button = document.createElement("button");
    const folder = document.createElement("small");
    const cut = Math.max(path.lastIndexOf("\\"), path.lastIndexOf("/"));
    button.type = "button";
    button.append(path.slice(cut + 1), folder);
    folder.textContent = path.slice(0, cut);
    button.onclick = () => openNotebook(path);
    const item = document.createElement("li");
    item.append(button);
    return item;
  }));
  $("recent").hidden = state.recent.length === 0;
  $("sample").hidden = !state.sample;
  $("sample").onclick = () => openNotebook(state.sample);
  show("home");
  playDemo();
}

/** The headline types itself once, which is also the shortest explanation of the program. */
let demoTimer = 0;
function playDemo() {
  clearInterval(demoTimer);
  const letters = [..."Type over the ghost"].map((letter) => {
    const span = document.createElement("span");
    span.textContent = letter;
    return span;
  });
  $("demo").replaceChildren(...letters);
  let at = matchMedia("(prefers-reduced-motion: reduce)").matches ? 9 : 0;
  const draw = () => letters.forEach((span, i) => { span.className = i < at ? "on" : i === at ? "at" : ""; });
  draw();
  if (at === 0) demoTimer = setInterval(() => { at += 1; draw(); if (at >= 9) clearInterval(demoTimer); }, 130);
}

function openNotebook(path) {
  return attempt(async () => apply(await call("open", { input: path })));
}

function showChoice(choice) {
  $("choice-title").textContent = choice.name;
  $("choice-text").textContent = `You've finished ${choice.done} of ${choice.total} cells. Continue in the same file, or create a new one.`;
  drawLocation($("choice-location"), choice);
  show("choice");
  $("choice-resume").focus();
}

function showCreate(file) {
  $("create-text").textContent = `It will hold only what you type from ${file.name}, and it's saved after every cell.`;
  $("create-name").value = file.outputName;
  $("create-folder").value = file.outputFolder;
  show("create");
  $("create-name").focus();
  $("create-name").setSelectionRange(0, file.outputName.length - ".ipynb".length);
}

const createdFile = () => ({ name: $("create-name").value.trim(), folder: $("create-folder").value.trim() });
const createFile = (body) => attempt(async () => apply(await call("create", body)));

const choose = (resume) => attempt(async () => apply(await call("choose", { resume })));
const goHome = () => attempt(async () => apply(await call("home")));

/* ---------- The notebook map ---------- */

function startTyping(opened) {
  session = opened;
  const typable = opened.cells.filter((cell) => cell.status);
  typingCells = opened.scope === "all" ? typable : typable.filter((cell) => cell.type === opened.scope);
  typingCells.forEach((cell, i) => { cell.number = i + 1; });
  document.title = `${opened.name} - Ghost Type`;
  $("map-name").textContent = opened.name;
  $("map-cells").replaceChildren(...typingCells.map((cell) => {
    const button = document.createElement("button");
    const number = document.createElement("span");
    button.type = "button";
    number.className = "number";
    number.textContent = cell.type === "markdown" ? `${cell.number}\u00B6` : cell.number;
    button.append(number);
    cell.bars = cell.source.split("\n").map((line) => {
      const bar = document.createElement("i");
      const indent = line.length - line.trimStart().length;
      bar.style.marginLeft = Math.min(indent * 1.6, 60) + "%";
      bar.style.width = line.trim() ? Math.min(6 + line.trim().length * 1.6, 100 - Math.min(indent * 1.6, 60)) + "%" : "0";
      button.append(bar);
      return bar;
    });
    // Leave the clicked cell first, so its place is kept.
    button.onclick = () => { if (!busy) openCell(cell); };
    cell.button = button;
    const item = document.createElement("li");
    item.append(button);
    return item;
  }));
  typingCells.forEach(drawMapCell);
  show("typing");
  const next = typingCells.find((cell) => cell.status === "pending");
  if (next) openCell(next); else showFinished();
}

function drawMapCell(cell) {
  const active = current && current.cell === cell;
  cell.button.className = [cell.status, cell.type, active ? "current" : ""].join(" ").trim();
  cell.button.disabled = cell.status === "typed";
  cell.button.setAttribute("aria-label", `${typeName(cell)} cell ${cell.number}, ${cell.status === "pending" ? "not typed yet" : cell.status}`);
  const done = cell.status === "typed" ? cell.bars.length : active ? current.line : cell.linesDone || 0;
  cell.bars.forEach((bar, i) => { bar.className = i < done ? "on" : ""; });
}

/* ---------- One cell ---------- */

const isBlank = (letter) => letter === " " || letter === "\t";
// Letters a normal keyboard can't produce are filled in.
const isUntypable = (letter) => letter !== "\n" && letter !== "\t" && (letter < " " || letter > "~");

/** Pictures pasted into text are thousands of random letters: 1 = filled in, 2 = the first of them. */
function pictureData(text) {
  const marks = new Uint8Array(text.length);
  for (const match of text.matchAll(/data:[\w/+.-]+;base64,[A-Za-z0-9+/=]+/g)) {
    marks.fill(1, match.index, match.index + match[0].length);
    marks[match.index] = 2;
  }
  return marks;
}

function openCell(cell) {
  const leaving = current;
  if (leaving) {
    leaving.cell.position = placeOf(leaving);
    leaving.cell.linesDone = leaving.line;
    carry(leaving);
  }
  current = {
    cell,
    text: cell.source,
    at: 0,                 // how many characters are done
    line: 0,
    wrong: null,           // the wrong key waiting for Backspace
    filled: new Uint8Array(cell.source.length), // 1 = indentation etc. filled in for you
    given: pictureData(cell.source),
    characters: 0,
    keys: 0,
    errors: 0,
    milliseconds: 0,
    lastKey: 0,
    jumped: true,          // just arrived on a line without pressing Enter
    sent: { keys: 0, errors: 0, characters: 0, milliseconds: 0 },
  };
  if (leaving && leaving.cell !== cell) drawMapCell(leaving.cell);
  drawNotes(cell);
  drawCode();
  fillForward();
  // Return to where this cell was left. That typing is already counted.
  while (current.at < Math.min(cell.position || 0, current.text.length)) {
    current.filled[current.at] = current.filled[current.at] || 0;
    settle(current.at);
    current.at += 1;
    fillForward();
  }
  $("scroll").scrollTop = 0;
  drawCursor();
  drawStatus();
  drawMapCell(cell);
  cell.button.scrollIntoView({ block: "nearest" });
  focusKeys();
}

const typeName = (cell) => (cell.type === "markdown" ? "Markdown" : "Code");

/** The text just above a code cell, for context. */
function drawNotes(cell) {
  const all = session.cells;
  let from = cell.index;
  if (cell.type === "code") while (from > 0 && all[from - 1].type !== "code") from -= 1;
  const parts = [];
  for (const note of all.slice(from, cell.index)) {
    if (note.type !== "markdown") continue;
    let paragraph = [];
    const flush = () => {
      if (!paragraph.length) return;
      const p = document.createElement("p");
      p.textContent = paragraph.join("\n");
      parts.push(p);
      paragraph = [];
    };
    for (const line of note.source.split("\n")) {
      const heading = /^#{1,6}\s+(.*)$/.exec(line);
      if (heading) {
        flush();
        const h = document.createElement("h2");
        h.textContent = heading[1];
        parts.push(h);
      } else if (line.trim() === "") flush();
      else paragraph.push(line);
    }
    flush();
  }
  $("notes").replaceChildren(...parts);
}

function drawCode() {
  const { text } = current;
  const kinds = current.cell.type === "markdown" ? classifyMarkdown(text) : classify(text);
  const lines = [];
  current.spans = [];
  current.lineOf = new Uint32Array(text.length);
  let line = null;
  for (let i = 0; i < text.length; i += 1) {
    if (!line) {
      line = document.createElement("div");
      line.className = "line";
      lines.push(line);
    }
    const span = document.createElement("span");
    span.className = "c" + (kinds[i] ? " k-" + kinds[i] : "");
    span.textContent = shown(text[i]);
    // Keep the two halves of an emoji in one span.
    if (/[\uD800-\uDBFF]/.test(text[i]) && i + 1 < text.length) span.textContent = text[i] + text[i + 1];
    if (/[\uDC00-\uDFFF]/.test(text[i]) && i > 0) span.textContent = "";
    if (current.given[i]) span.textContent = current.given[i] === 2 ? "[picture data]" : "";
    current.spans.push(span);
    current.lineOf[i] = lines.length - 1;
    line.append(span);
    if (text[i] === "\n") line = null;
  }
  current.lines = lines;
  $("code").replaceChildren(...lines);
}

const shown = (letter) => (letter === "\n" ? " " : letter);
const shownWrong = (letter) => (letter === "\n" ? "\u21B5" : letter === " " ? "\u2423" : letter);

function settle(i) { current.spans[i].classList.add("ok"); }
function unsettle(i) { current.spans[i].classList.remove("ok"); }

/** Where the next line starts if nothing visible is left on this one, otherwise 0. */
function lineEnd(from) {
  const { text } = current;
  let end = from;
  while (end < text.length && isBlank(text[end])) end += 1;
  return text[end] === "\n" ? end + 1 : 0;
}

/** Fills what nobody should have to type: line ends, indentation and letters no keyboard has. */
function fillForward() {
  const { text, filled } = current;
  for (;;) {
    const i = current.at;
    if (i >= text.length) return;
    const next = settings.line === "auto" ? lineEnd(i) : 0;
    if (next) {
      for (; current.at < next; current.at += 1) { filled[current.at] = 1; settle(current.at); }
      current.jumped = true;
      continue;
    }
    const lineStart = i === 0 || text[i - 1] === "\n" || (filled[i - 1] && isBlank(text[i - 1]));
    const indentation = isBlank(text[i]) && lineStart;
    if (!indentation && !isUntypable(text[i]) && !current.given[i]) return;
    filled[i] = 1;
    settle(i);
    current.at += 1;
  }
}

function typed(letter) {
  if (!current || busy || closed || dialogOpen() || !$("problem").hidden) return;
  if (current.wrong !== null) {
    flash();
    return;
  }
  const { text } = current;
  // Enter or Space out of habit after the line changed by itself isn't a typo.
  if (current.jumped && (letter === "\n" || letter === " ") && letter !== text[current.at]) return;
  current.jumped = false;
  tick();
  current.keys += 1;

  // Invisible spaces at the end of a line are filled when Enter is pressed.
  if (letter === "\n") {
    const end = lineEnd(current.at) - 1;
    for (; current.at < end; current.at += 1) { current.filled[current.at] = 1; settle(current.at); }
  }

  if (letter === text[current.at]) {
    settle(current.at);
    current.at += 1;
    current.characters += 1;
    fillForward();
  } else {
    current.errors += 1;
    if (settings.typo === "reject") flash();
    else current.wrong = letter;
  }
  afterKey();
}

/** Tab stands for up to four spaces, or for a real tab. */
function typedTab() {
  if (!current || busy || closed || dialogOpen() || !$("problem").hidden) return;
  if (current.wrong !== null) { flash(); return; }
  const { text } = current;
  if (text[current.at] === "\t") { typed("\t"); return; }
  if (text[current.at] !== " ") { flash(); return; }
  tick();
  current.keys += 1;
  for (let n = 0; n < 4 && text[current.at] === " "; n += 1) {
    current.filled[current.at] = 1;
    settle(current.at);
    current.at += 1;
  }
  fillForward();
  afterKey();
}

function erase(wholeWord) {
  if (!current || busy || closed || !$("problem").hidden) return;
  if (current.wrong !== null) {
    current.wrong = null;
    afterKey();
    return;
  }
  current.jumped = false;
  const { text, filled } = current;
  const back = () => {
    let i = current.at;
    while (i > 0 && filled[i - 1]) i -= 1; // step over what was filled in
    if (i === 0) return false;
    i -= 1;
    for (let k = i; k < current.at; k += 1) { unsettle(k); filled[k] = 0; }
    current.at = i;
    current.characters = Math.max(0, current.characters - 1);
    return true;
  };
  const word = (i) => /\w/.test(text[i] || "");
  if (back() && wholeWord) while (current.at > 0 && word(current.at) && word(current.at - 1) && back());
  afterKey();
}

function flash() {
  const span = current.spans[current.at];
  if (!span) return;
  span.classList.add("flash");
  setTimeout(() => span.classList.remove("flash"), 140);
}

/** Counts typing time; a long pause adds at most PAUSE_LIMIT. */
function tick() {
  const now = performance.now();
  if (current.lastKey) current.milliseconds += Math.min(now - current.lastKey, PAUSE_LIMIT);
  current.lastKey = now;
}

function afterKey() {
  drawCursor();
  drawStatus();
  if (current.wrong === null && current.text.slice(current.at).trim() === "") finishCell();
}

function drawCursor() {
  const { at, spans, wrong, text, lines } = current;
  if (current.marked) {
    current.marked.classList.remove("at", "bad");
    current.marked.textContent = shown(current.markedLetter);
  }
  const span = spans[at];
  current.marked = span || null;
  current.markedLetter = text[at];
  if (span) {
    span.classList.add(wrong === null ? "at" : "bad");
    if (wrong !== null) span.textContent = shownWrong(wrong);
  }
  const line = span ? current.lineOf[at] : lines.length;
  if (line !== current.line || !current.placed) {
    current.line = line;
    current.placed = true;
    lines.forEach((element, i) => element.classList.toggle("settled", i < line));
    drawMapCell(current.cell);
    keepInView(lines[Math.min(line, lines.length - 1)]);
  }
}

/** Keeps the line being typed in the middle of the desk. */
function keepInView(line) {
  const scroll = $("scroll");
  const box = scroll.getBoundingClientRect();
  const spot = line.getBoundingClientRect();
  if (spot.top > box.top + box.height * 0.6 || spot.top < box.top + 20)
    scroll.scrollTop += spot.top - box.top - box.height * 0.35;
}

function drawStatus() {
  const { cell, characters, milliseconds, keys, errors, wrong } = current;
  $("stat-cell").textContent = `${typeName(cell)} Cell ${cell.number}/${typingCells.length}`;
  $("stat-wpm").textContent = speed(characters, milliseconds);
  $("stat-accuracy").textContent = accuracy(keys, errors);
  $("stat-hint").textContent = wrong === null ? "" : "Press Backspace to fix the typo";
}

// Five characters count as one word. Below two seconds the number means nothing.
const speed = (characters, milliseconds) =>
  milliseconds < 2000 ? "\u2013" : Math.round(characters / 5 / (milliseconds / 60000));
const accuracy = (keys, errors) =>
  keys === 0 ? "100%" : Math.floor(((keys - errors) / keys) * 100) + "%";

/** Totals since the last save of this cell. */
let carried = { keys: 0, errors: 0, characters: 0, milliseconds: 0 };
function measure(run) {
  const total = {};
  for (const key of Object.keys(run.sent)) total[key] = Math.round(run[key]) - run.sent[key] + carried[key];
  return total;
}
function markSent(run) {
  for (const key of Object.keys(run.sent)) run.sent[key] = Math.round(run[key]);
  carried = { keys: 0, errors: 0, characters: 0, milliseconds: 0 };
}
/** Leaving a cell halfway: its numbers go out with the next save. */
function carry(run) {
  const total = measure(run);
  markSent(run);
  carried = total;
}
function addTotals(added) {
  for (const key of Object.keys(added)) session.totals[key] += added[key];
}

async function finishCell() {
  if (busy) return;
  busy = true;
  const run = current;
  const added = measure(run);
  const saved = await attempt(() => call("complete", { cell: run.cell.index, text: run.text, added }), finishCell);
  busy = false;
  if (!saved) return;
  markSent(run);
  addTotals(added);
  run.cell.status = "typed";
  toast(`Cell ${run.cell.number} saved: ${speed(run.characters, run.milliseconds)} WPM, ${accuracy(run.keys, run.errors)}`);
  nextCell();
}

async function skipCell() {
  if (!current || busy || closed) return;
  busy = true;
  const run = current;
  const saved = await attempt(() => call("skip", { cell: run.cell.index }), skipCell);
  busy = false;
  if (!saved) return;
  run.cell.status = "skipped";
  run.at = 0;
  run.line = 0;
  toast(`Cell ${run.cell.number} skipped`);
  nextCell();
}

function nextCell() {
  const from = current.cell.number;
  const pending = typingCells.filter((cell) => cell.status === "pending");
  const next = pending.find((cell) => cell.number > from) || pending[0];
  if (next) {
    openCell(next);
  } else {
    carry(current);
    current = null;
    showFinished();
  }
}

/** How far a run got; indentation filled in on its own isn't typing yet. */
const placeOf = (run) => (run.filled.slice(0, run.at).every(Boolean) ? 0 : run.at);

/** How far every unfinished cell got. Cells left at the start are sent too, to clear older progress. */
function progress() {
  const positions = {};
  for (const cell of typingCells) if (cell.status === "pending") positions[cell.index] = cell.position || 0;
  if (current && current.cell.status !== "typed") {
    positions[current.cell.index] = placeOf(current);
  }
  return { positions, added: current ? measure(current) : carried };
}

function drawLocation(element, file = session) {
  const name = document.createElement("strong");
  const folder = document.createElement("span");
  name.textContent = file.outputName;
  folder.textContent = file.outputFolder;
  element.replaceChildren(name, folder);
}

async function saveNow() {
  if (!current || busy || closed) return;
  busy = true;
  const run = current;
  const body = progress();
  const saved = await attempt(() => call("save", body), saveNow);
  busy = false;
  if (!saved) return;
  markSent(run);
  addTotals(body.added);
  const done = typingCells.filter((cell) => cell.status === "typed").length;
  const parts = typingCells.filter((cell) => body.positions[cell.index] > 0).map((cell) => cell.number);
  $("saved-text").textContent = `${done} of ${typingCells.length} cells finished.` +
    (parts.length ? ` The typed part of cell ${parts.join(", ")} is saved too.` : "");
  drawLocation($("saved-location"));
  $("saved").showModal();
}

async function saveAndQuit() {
  if (busy || closed) return;
  busy = true;
  const body = { quit: true, ...(session ? progress() : {}) };
  const saved = await attempt(() => call("save", body), saveAndQuit);
  busy = false;
  if (!saved) return;
  closed = true;
  for (const dialog of document.querySelectorAll("dialog[open]")) dialog.close();
  $("ended-title").textContent = session ? "Saved" : "Ghost Type has stopped";
  $("ended-text").textContent = session
    ? "What you typed is in this file. Open the notebook again to continue where you stopped."
    : "Start it again whenever you want to type.";
  $("ended-location").hidden = !session;
  if (session) drawLocation($("ended-location"));
  show("ended");
  $("ended-close").focus();
}

function toast(message) {
  $("toast").textContent = message;
  $("toast").classList.add("show");
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => $("toast").classList.remove("show"), 2600);
}

/* ---------- Finished ---------- */

function showFinished() {
  const skipped = typingCells.filter((cell) => cell.status === "skipped").length;
  const typedCells = typingCells.length - skipped;
  const { keys, errors, characters, milliseconds } = session.totals;
  const cells = (n) => `${n} cell${n === 1 ? "" : "s"}`;
  $("finished-title").textContent = skipped ? "End of the notebook" : "You typed the whole notebook";
  $("finished-text").textContent = skipped ? `Saved. ${cells(skipped)} skipped.` : "Saved.";
  drawLocation($("finished-location"));
  const minutes = Math.round(milliseconds / 60000);
  const rows = [
    ["words per minute", speed(characters, milliseconds)],
    ["accuracy", accuracy(keys, errors)],
    ["cells typed", typedCells],
    ["typing time", minutes < 1 ? "<1 min" : `${minutes} min`],
  ];
  $("finished-stats").replaceChildren(...rows.map(([label, value]) => {
    const row = document.createElement("div");
    const term = document.createElement("dt");
    const detail = document.createElement("dd");
    term.textContent = label;
    detail.textContent = value;
    row.append(term, detail);
    return row;
  }));
  $("type-skipped").hidden = skipped === 0;
  show("finished");
  $("reveal").focus();
}

function typeSkipped() {
  for (const cell of typingCells) if (cell.status === "skipped") { cell.status = "pending"; cell.position = 0; cell.linesDone = 0; }
  show("typing");
  typingCells.forEach(drawMapCell);
  openCell(typingCells.find((cell) => cell.status === "pending"));
}

/* ---------- Syntax colours ---------- */

const words = new Set(("and as assert async await break case class const continue def del do elif else enum except " +
  "false False finally for from function global if import in is lambda let match new None nonlocal not null or pass raise " +
  "return static struct switch template this throw True true try using var void while with yield").split(" "));

function classify(text) {
  const kinds = new Array(text.length).fill("");
  const pattern = /("""[\s\S]*?(?:"""|$)|'''[\s\S]*?(?:'''|$)|"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?)|(#.*)|(\b\d[\w.]*)|([A-Za-z_]\w*)/g;
  for (const match of text.matchAll(pattern)) {
    const end = match.index + match[0].length;
    let kind = match[1] ? "text" : match[2] ? "note" : match[3] ? "number" : "";
    if (match[4]) kind = words.has(match[4]) ? "word" : text[end] === "(" ? "call" : "";
    if (kind) kinds.fill(kind, match.index, end);
  }
  return kinds;
}

function classifyMarkdown(text) {
  const kinds = new Array(text.length).fill("");
  const pattern = /(^#{1,6} .*)|(`[^`]+`)|(\$\$[\s\S]+?\$\$|\$[^$\n]+\$)|(\*\*[^*\n]+\*\*)/gm;
  for (const match of text.matchAll(pattern))
    kinds.fill(match[1] ? "call" : match[2] ? "text" : match[3] ? "number" : "word", match.index, match.index + match[0].length);
  return kinds;
}

/* ---------- Keyboard ---------- */

function focusKeys() {
  if (!$("typing").hidden && !dialogOpen()) $("keys").focus({ preventScroll: true });
}

function dialogOpen() { return $("settings").open || $("saved").open; }

const keys = $("keys");
let composing = false;

keys.addEventListener("beforeinput", (event) => {
  if (composing || event.inputType === "insertCompositionText") return; // accents and dead keys, handled below
  event.preventDefault();
  if (event.inputType === "insertText" && event.data) for (const letter of event.data) typed(letter);
});
keys.addEventListener("compositionstart", () => { composing = true; });
keys.addEventListener("compositionend", (event) => {
  composing = false;
  keys.value = "";
  for (const letter of event.data || "") typed(letter);
});
keys.addEventListener("keydown", (event) => {
  if (event.isComposing) return;
  if (event.key === "Enter" && !event.ctrlKey) { event.preventDefault(); typed("\n"); }
  else if (event.key === "Tab" && !event.shiftKey) { event.preventDefault(); typedTab(); }
  else if (event.key === "Backspace") { event.preventDefault(); erase(event.ctrlKey); }
});

document.addEventListener("keydown", (event) => {
  if (!event.ctrlKey || event.altKey || event.shiftKey) return;
  const key = event.key.toLowerCase();
  if (key === "s") {
    event.preventDefault();
    if (!event.repeat && !$("typing").hidden && !dialogOpen() && $("problem").hidden) skipCell();
  } else if (key === "q") {
    event.preventDefault();
    if (!event.repeat) saveAndQuit();
  }
});

$("desk").addEventListener("mousedown", (event) => {
  // Clicking the page keeps the keyboard on the code. The scrollbar still works.
  if (event.target === $("scroll") && event.offsetX > $("scroll").clientWidth) return;
  event.preventDefault();
  focusKeys();
});

/* ---------- Settings ---------- */

function applySettings() {
  document.documentElement.dataset.theme = settings.theme;
  document.documentElement.dataset.ink = settings.ink;
  document.documentElement.style.setProperty("--code-size", settings.size + "px");
  $("set-theme").value = settings.theme;
  $("set-ink").value = settings.ink;
  $("set-line").value = settings.line;
  $("set-typo").value = settings.typo;
  $("set-scope").value = settings.scope;
  $("set-size").value = settings.size;
}
$("settings").addEventListener("input", () => {
  settings = {
    theme: $("set-theme").value,
    ink: $("set-ink").value,
    line: $("set-line").value,
    typo: $("set-typo").value,
    scope: $("set-scope").value,
    size: Number($("set-size").value),
  };
  applySettings();
});
let scopeBefore = "all";
$("settings").addEventListener("close", () => {
  attempt(async () => {
    await call("settings", settings);
    if (!session) return;
    if (settings.scope === scopeBefore) {
      if (current && current.wrong === null) { fillForward(); drawCursor(); }
      return;
    }
    // Another choice of cells: keep what's typed, then lay the notebook out again.
    await call("save", progress());
    carried = { keys: 0, errors: 0, characters: 0, milliseconds: 0 };
    apply(await call("rescope"));
  });
  focusKeys();
});
$("saved").addEventListener("close", focusKeys);

/* ---------- Buttons and window ---------- */

$("browse").onclick = async () => {
  $("browse").disabled = true;
  await attempt(async () => {
    const { path } = await call("browse");
    if (path) await openNotebook(path);
  });
  $("browse").disabled = false;
};
$("path-form").onsubmit = (event) => { event.preventDefault(); openNotebook($("path").value.trim()); };
$("choice-resume").onclick = () => choose(true);
$("choice-fresh").onclick = () => choose(false);
$("choice-back").onclick = goHome;
$("another").onclick = goHome;
$("create-back").onclick = goHome;
$("create-form").onsubmit = (event) => { event.preventDefault(); createFile(createdFile()); };
$("create-browse").onclick = async () => {
  $("create-browse").disabled = true;
  await attempt(async () => {
    const { path } = await call("choose-file", createdFile());
    if (path) await createFile({ path });
  });
  $("create-browse").disabled = false;
};
$("reveal").onclick = () => attempt(() => call("reveal"));
$("type-skipped").onclick = typeSkipped;
$("settings-open").onclick = () => { scopeBefore = settings.scope; $("settings").showModal(); };
$("save").onclick = saveNow;
$("saved-reveal").onclick = () => attempt(() => call("reveal"));
$("ended-close").onclick = () => window.close();
$("skip").onclick = () => { skipCell(); focusKeys(); };
$("quit").onclick = saveAndQuit;
$("problem-close").onclick = hideProblem;

// Closing the window saves the place in the current cell and ends the program.
addEventListener("pagehide", () => {
  if (closed) return;
  const body = {};
  if (current && !busy) {
    Object.assign(body, progress());
    markSent(current);
  }
  navigator.sendBeacon("/api/bye?t=" + encodeURIComponent(token), JSON.stringify(body));
});
addEventListener("pageshow", (event) => { if (event.persisted) location.reload(); });
addEventListener("focus", focusKeys);
setInterval(() => { if (!closed) call("ping").catch(() => {}); }, 30000);

attempt(async () => apply(await call("state")));
