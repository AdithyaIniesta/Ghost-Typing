"use strict";

const $ = (id) => document.getElementById(id);
const token = new URLSearchParams(location.search).get("t") || "";
const screens = ["home", "choice", "locate", "create", "typing", "finished", "ended"]; // programs may add their own
const PAUSE_LIMIT = 5000; // longer gaps between keys count as reading, not typing

/**
 * What one program does differently. app.js fills this in, then calls start().
 * A "cell" is one stretch of typing: a notebook cell, or a part of a file or chapter.
 */
const app = {
  title: "Ghost Type",
  words: {},                                        // texts for data-word="..." in index.html
  settings: [],                                     // {key, label, options: [[value, text], ...]}
  screens: {},                                      // name -> function(data), for extra screens
  cellName: (cell) => `Cell ${cell.number}`,        // in the bar at the bottom
  outputHasEnding: true,                            // a file with an ending, or a folder
  mapMark: () => "",                                // after the number in the map
  mapClass: () => "",
  hangs: () => true,                                // long lines continue under their own beginning
  notes: () => [],                                  // elements shown above the text
  classify: () => [],                               // syntax colour of every character
  accepts: (letter, wanted) => letter === wanted,   // may a key stand for this character?
  isFilledIn: (letter) => letter < " " || letter > "~", // characters no keyboard has
  filterCells: (cells) => cells,
  spaceFits: () => false,                           // a missing space may be added here
  changeSpace: null,                                // (cell, position, add): the cell's new text
  savesAlone: () => false,                          // save in short pauses, without being asked
  copied: () => [],                                 // [start, end] of text that is filled in, not typed
  started: () => {},                                // a notebook, file or chapter was opened
  opened: () => {},                                 // a cell was opened
  moved: () => {},                                  // the cursor moved
  relayout: [],                                     // settings that change what is typed
};

const defaults = { theme: "blueprint", ink: "green", line: "auto", typo: "backspace", size: 24 };
let settings = { ...defaults };
let session = null;   // what the program told us about the notebook
let typingCells = [];   // only the cells that are typed
let current = null;   // the cell on the desk, see openCell()
let busy = false;     // a save is running
let closed = false;   // the program has ended

/* ---------- Talking to the program ---------- */

async function call(name, body = {}) {
  if (session && session.group !== undefined && body.group === undefined) body = { ...body, group: session.group };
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
  else if (state.screen === "locate") showLocate(state.locate);
  else if (app.screens[state.screen]) app.screens[state.screen](state[state.screen]);
  else showHome(state);
}

function showHome(state) {
  document.title = app.title;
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
  $("choice-text").textContent = choice.text;
  drawLocation($("choice-location"), choice);
  show("choice");
  $("choice-resume").focus();
}

/** Earlier work can be anywhere: the person points at it, and the program finds the rest. */
async function continueWork(button) {
  button.disabled = true;
  await attempt(async () => {
    const { path } = await call("browse-typed");
    if (path) apply(await call("continue", { output: path, here: button.classList.contains("here") }));
  });
  button.disabled = false;
}

let located = "";
function showLocate(file) {
  const slash = file.outputFolder.includes("\\") ? "\\" : "/";
  located = file.outputFolder + slash + file.outputName;
  drawLocation($("locate-location"), file);
  $("locate-path").value = "";
  show("locate");
  $("locate-browse").focus();
}
const continueWith = (input) => attempt(async () => apply(await call("continue", { output: located, input })));

function showCreate(file) {
  $("create-text").textContent = app.createText(file);
  $("create-name").value = file.outputName;
  $("create-folder").value = file.outputFolder;
  show("create");
  $("create-name").focus();
  const dot = file.outputName.lastIndexOf(".");
  $("create-name").setSelectionRange(0, app.outputHasEnding && dot > 0 ? dot : file.outputName.length);
}

const createdFile = () => ({ name: $("create-name").value.trim(), folder: $("create-folder").value.trim() });
const createFile = (body) => attempt(async () => apply(await call("create", body)));

const choose = (resume) => attempt(async () => apply(await call("choose", { resume })));
const goHome = () => attempt(async () => apply(await call("home")));

/* ---------- The notebook map ---------- */

function startTyping(opened) {
  session = opened;
  typingCells = app.filterCells(opened.cells.filter((cell) => cell.status), opened);
  typingCells.forEach((cell, i) => { cell.number = i + 1; });
  document.title = `${opened.name} - ${app.title}`;
  $("map-name").textContent = opened.name;
  $("map-cells").replaceChildren(...typingCells.map((cell) => {
    const button = document.createElement("button");
    const number = document.createElement("span");
    button.type = "button";
    number.className = "number";
    number.textContent = cell.number + app.mapMark(cell);
    button.append(number);
    const lines = cell.source.split("\n");
    cell.linesPerBar = Math.ceil(lines.length / (app.mostBars || Infinity)) || 1;
    cell.bars = lines.filter((line, i) => i % cell.linesPerBar === 0).map((line) => {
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
  drawGroups();
  show("typing");
  app.started();
  if (opened.notice) toast(opened.notice);
  const next = typingCells.find((cell) => cell.status === "pending");
  if (next) openCell(next);
  else if (opened.groups) showGroupDone();
  else showFinished();
}

function drawMapCell(cell) {
  const active = current && current.cell === cell;
  cell.button.className = [cell.status, app.mapClass(cell), active ? "current" : ""].join(" ").trim();
  cell.button.disabled = cell.status === "typed";
  cell.button.setAttribute("aria-label", `${app.cellName(cell)}, ${cell.status === "pending" ? "not typed yet" : cell.status}`);
  const done = cell.status === "typed" ? cell.bars.length * cell.linesPerBar : active ? current.line : cell.linesDone || 0;
  cell.bars.forEach((bar, i) => { bar.className = (i + 1) * cell.linesPerBar <= done || (done > 0 && done >= cell.bars.length * cell.linesPerBar) ? "on" : ""; });
}

/* ---------- One cell ---------- */

const isBlank = (letter) => letter === " " || letter === "\t";
const isUntypable = (letter) => letter !== "\n" && letter !== "\t" && app.isFilledIn(letter);

/** Pictures pasted into text are thousands of random letters: 1 = filled in, 2 = the first of them. */
function pictureData(text) {
  const marks = new Uint8Array(text.length);
  for (const match of text.matchAll(/data:[\w/+.-]+;base64,[A-Za-z0-9+/=]+/g)) {
    marks.fill(1, match.index, match.index + match[0].length);
    marks[match.index] = 2;
  }
  return marks;
}

/** Unchanged lines of an edited cell: typed earlier, so filled in now. */
function givenLetters(cell) {
  const marks = new Uint8Array(cell.source.length);
  for (const [start, end] of cell.given || []) marks.fill(1, start, end);
  return marks;
}

/** What the person chose not to type, such as equations. */
function copiedLetters(cell) {
  const marks = new Uint8Array(cell.source.length);
  for (const [start, end] of app.copied(cell)) marks.fill(1, start, end);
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
    pictures: pictureData(cell.source),
    given: givenLetters(cell),
    copied: copiedLetters(cell),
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
  app.opened(cell);
  drawCursor();
  drawStatus();
  drawMapCell(cell);
  cell.button.scrollIntoView({ block: "nearest" });
  focusKeys();
  // Nothing in it can be typed, for example only emoji: it is already done.
  if (current.text.slice(current.at).trim() === "") setTimeout(() => { if (current && current.cell === cell) finishCell(); }, 0);
}

const drawNotes = (cell) => $("notes").replaceChildren(...app.notes(cell));

function drawCode() {
  const { text } = current;
  const kinds = app.classify(text, current.cell);
  const lines = [];
  current.spans = [];
  current.lineOf = new Uint32Array(text.length);
  let line = null;
  for (let i = 0; i < text.length; i += 1) {
    if (!line) {
      line = document.createElement("div");
      line.className = "line";
      lines.push(line);
      // A long line continues under its own beginning.
      const indent = /^[ \t]*/.exec(text.slice(i, i + 200))[0].replace(/\t/g, "    ").length + 2;
      if (app.hangs(current.cell)) {
        line.style.paddingLeft = `${indent}ch`;
        line.style.textIndent = `-${indent}ch`;
      }
    }
    const span = document.createElement("span");
    span.className = "c" + (kinds[i] ? " k-" + kinds[i] : "");
    span.textContent = shown(text[i]);
    // Keep the two halves of an emoji in one span.
    if (/[\uD800-\uDBFF]/.test(text[i]) && i + 1 < text.length) span.textContent = text[i] + text[i + 1];
    if (/[\uDC00-\uDFFF]/.test(text[i]) && i > 0) span.textContent = "";
    if (current.copied[i]) span.classList.add("copied");
    if (current.pictures[i]) span.textContent = current.pictures[i] === 2 ? "[picture data]" : "";
    current.spans.push(span);
    current.lineOf[i] = lines.length - 1;
    line.append(span);
    if (current.cell.given && current.cell.given.length && !current.given[i] && !isBlank(text[i]) && text[i] !== "\n")
      line.classList.add("changed");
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
  const { text, filled, copied } = current;
  // "where $x$ is": one space is typed, the equation and the space after it come along.
  const spaceAfterCopy = (i) => {
    if (!isBlank(text[i]) || !copied[i - 1]) return false;
    let start = i - 1;
    while (start > 0 && copied[start - 1]) start -= 1;
    return start === 0 || /\s/.test(text[start - 1]);
  };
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
    if (!indentation && !isUntypable(text[i]) && !current.given[i] && !current.pictures[i] && !copied[i] && !spaceAfterCopy(i)) return;
    // The space people type after a word is there already when an equation follows.
    if (copied[i]) current.jumped = true;
    filled[i] = 1;
    settle(i);
    current.at += 1;
  }
}

/*
 * Two words can be glued together in the original. A first Space there is a
 * typo like any other; a second one says it was meant, and the space is added.
 * Letters of the original are never removed, and Backspace takes back only a
 * space that was added.
 */
let waitingKeys = null; // keys pressed while the text is being changed
async function changeSpace(add) {
  const run = current;
  const position = add ? run.at : run.at - 1;
  waitingKeys = [];
  let changed = null;
  await attempt(async () => { changed = await app.changeSpace(run.cell, position, add); });
  const letters = waitingKeys;
  waitingKeys = null;
  if (!changed || current !== run) return;
  Object.assign(run.cell, changed, { position: position + (add ? 1 : 0), linesDone: run.line });
  run.at = run.cell.position;
  if (add && run.wrong !== null) run.errors = Math.max(0, run.errors - 1);
  run.characters = Math.max(0, run.characters + (add ? 1 : -1));
  const place = $("scroll").scrollTop;
  carry(run);
  current = null;
  openCell(run.cell);
  $("scroll").scrollTop = place;
  if (current) keepInView(current.lines[Math.min(current.line, current.lines.length - 1)]);
  if (current) current.jumped = false;
  for (const letter of letters) typed(letter);
}

function typed(letter) {
  if (waitingKeys) { waitingKeys.push(letter); return; }
  if (!current || busy || closed || dialogOpen() || !$("problem").hidden) return;
  if (letter === " " && current.refused === current.at && app.spaceFits(current)) { changeSpace(true); return; }
  if (current.wrong !== null) {
    flash();
    return;
  }
  const { text } = current;
  // Enter or Space out of habit after the line changed by itself isn't a typo.
  if (current.jumped && (letter === "\n" || letter === " ") && !app.accepts(letter, text[current.at])) return;
  current.jumped = false;
  tick();
  current.keys += 1;

  // Invisible spaces at the end of a line are filled when Enter is pressed.
  if (letter === "\n") {
    const end = lineEnd(current.at) - 1;
    for (; current.at < end; current.at += 1) { current.filled[current.at] = 1; settle(current.at); }
  }

  if (letter === text[current.at] || app.accepts(letter, text[current.at])) {
    settle(current.at);
    current.at += 1;
    current.characters += 1;
    fillForward();
  } else {
    current.errors += 1;
    current.refused = letter === " " ? current.at : -1;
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
  if (!current || busy || closed || waitingKeys || !$("problem").hidden) return;
  if (current.wrong === null && !wholeWord && (current.cell.added || []).includes(current.at - 1)) { changeSpace(false); return; }
  if (current.wrong !== null) {
    current.wrong = null;
    current.refused = -1;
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
  app.moved(current);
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
  $("stat-cell").textContent = `${app.cellName(cell)}/${typingCells.length}`;
  $("stat-wpm").textContent = speed(characters, milliseconds);
  $("stat-accuracy").textContent = accuracy(keys, errors);
  $("stat-hint").textContent = current.refused === current.at && app.spaceFits(current)
    ? "Press Space again to add this space, or Backspace"
    : wrong === null ? "" : "Press Backspace to fix the typo";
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
function clearCarried() { carried = { keys: 0, errors: 0, characters: 0, milliseconds: 0 }; }
function markSent(run) {
  for (const key of Object.keys(run.sent)) run.sent[key] = Math.round(run[key]);
  clearCarried();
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
  const saved = await attempt(async () => {
    const answer = await call("complete", { cell: run.cell.index, text: run.text, added });
    quiet.waiting = Boolean(answer.waiting);
    quiet.saved = performance.now();
  }, finishCell);
  busy = false;
  if (!saved) return;
  markSent(run);
  addTotals(added);
  run.cell.status = "typed";
  toast(`${app.words.cell} ${run.cell.number} saved: ${speed(run.characters, run.milliseconds)} WPM, ${accuracy(run.keys, run.errors)}`);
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
  toast(`${app.words.cell} ${run.cell.number} skipped`);
  nextCell();
}

function nextCell() {
  const from = current.cell.number;
  const pending = typingCells.filter((cell) => cell.status === "pending");
  const next = pending.find((cell) => cell.number > from) || pending[0];
  if (next) {
    openCell(next);
  } else {
    finishGroup();
  }
}

/* ---------- Files and chapters ---------- */

/** Opens another file or chapter after saving this one. */
async function openGroup(id) {
  if (busy || closed || !session) return;
  busy = true;
  const body = { ...progress(), open: id };
  const opened = await attempt(async () => {
    const state = await call("group", body);
    clearCarried();
    current = null;
    busy = false;
    apply(state);
  }, () => openGroup(id));
  if (!opened) busy = false;
}

/** After the last cell: the next file or chapter, or the end. */
function finishGroup() {
  const groups = (session.groups || []).filter((group) => group.typable);
  const at = groups.findIndex((group) => group.id === session.group);
  if (at >= 0) groups[at].state = "done";
  const open = groups.filter((group) => group.state !== "done");
  const next = groups.slice(at + 1).find((group) => group.state !== "done") || open[0];
  if (next) {
    app.groupFinished?.(groups[at], next);
    openGroup(next.id);
    return;
  }
  carry(current);
  current = null;
  showFinished();
}

/** A finished file or chapter was opened: say so, and offer to type it again. */
function showGroupDone() {
  const group = session.groups.find((entry) => entry.id === session.group);
  const heading = document.createElement("h2");
  const text = document.createElement("p");
  const again = document.createElement("button");
  const skipped = typingCells.filter((cell) => cell.status === "skipped").length;
  heading.textContent = `${group.name} is finished`;
  text.textContent = skipped
    ? `${skipped} of ${typingCells.length} ${app.words.cells} were skipped. Click one on the left to type it.`
    : app.words.groupDone;
  again.type = "button";
  again.textContent = "Type it again";
  again.onclick = () => attempt(async () => {
    const state = await call("restart", { ...progress(), open: group.id });
    clearCarried();
    apply(state);
  });
  $("notes").replaceChildren(heading, text, again);
  $("code").replaceChildren();
  $("stat-cell").textContent = "Finished";
  $("stat-hint").textContent = "";
}

function drawGroups() {
  $("groups").hidden = !session.groups;
  if (session.groups) app.drawGroups($("groups"));
}

/** One row in the list of files or chapters. */
function groupButton(group, label) {
  const button = document.createElement("button");
  button.type = "button";
  button.textContent = label;
  button.className = [group.state, group.id === session.group ? "current" : ""].join(" ").trim();
  button.disabled = !group.typable;
  button.title = group.note || label;
  if (group.id === session.group) button.setAttribute("aria-current", "true");
  button.onclick = () => { if (group.id !== session.group) openGroup(group.id); };
  return button;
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
  if (!session || busy || closed) return;
  busy = true;
  const run = current;
  const body = progress();
  let waiting = false;
  const saved = await attempt(async () => { waiting = quiet.waiting = Boolean((await call("save", body)).waiting); }, saveNow);
  busy = false;
  if (!saved) return;
  if (run) markSent(run); else clearCarried();
  addTotals(body.added);
  const done = typingCells.filter((cell) => cell.status === "typed").length;
  const parts = typingCells.filter((cell) => body.positions[cell.index] > 0).map((cell) => cell.number);
  const { cell, cells } = app.words;
  $("saved-text").textContent = `${done} of ${typingCells.length} ${cells} finished${app.words.where || ""}.` +
    (parts.length ? ` The typed part of ${cell.toLowerCase()} ${parts.join(", ")} is saved too.` : "") +
    (waiting ? " Your progress is safe. The file itself follows in a few seconds, or when the cell that is running in Jupyter has finished." : "");
  drawLocation($("saved-location"));
  $("saved").showModal();
}

/*
 * Saving without being asked: after a pause of a second, and every few seconds
 * while typing goes on. It never gets in the way of the keys.
 */
const quiet = { cell: null, at: 0, seen: 0, since: 0, saved: 0, saving: false, failed: 0, waiting: false, looked: 0 };
/** The file may be open in another program: the server looks whether it is still complete. */
async function lookAfter(body) {
  quiet.looked = performance.now();
  if (!session || closed || !app.savesAlone()) return;
  try { if ((await call("look", body)).waiting) { quiet.waiting = true; quiet.saved = performance.now(); } } catch (error) { /* asked again */ }
}
addEventListener("focus", () => lookAfter({ back: true }));
async function saveQuietly() {
  if (busy || closed || quiet.saving || !session) return;
  const now = performance.now();
  // Another program had the file. Once it is free, everything is written.
  if (quiet.waiting && now - quiet.saved > 1000) quiet.at = -1;
  else if (!current || !app.savesAlone() || $("typing").hidden) {
    if (!current && now - quiet.looked > 2000) await lookAfter({});
    return;
  }
  if (!current) { await saveWaiting(); return; }
  if (quiet.cell !== current.cell && !quiet.waiting) Object.assign(quiet, { cell: current.cell, at: current.at, seen: current.at, saved: now });
  if (quiet.seen !== current.at) { quiet.seen = current.at; quiet.since = now; }
  if (!quiet.waiting && current.at === quiet.at && now - quiet.looked > 2000) { await lookAfter({}); return; }
  if (!quiet.waiting && (current.at === quiet.at || (now - quiet.since < 1000 && now - quiet.saved < 4000))) return;
  if (quiet.waiting && now - quiet.saved <= 1000) return;
  const run = current;
  quiet.cell = run.cell;
  const body = progress();
  markSent(run);
  quiet.saving = true;
  quiet.at = run.at;
  try {
    quiet.waiting = (await call("save", body)).waiting;
    addTotals(body.added);
    quiet.failed = 0;
  } catch (error) {
    for (const key of Object.keys(carried)) carried[key] += body.added[key];
    quiet.at = -1; // tried again in a moment
    quiet.failed += 1;
    if (quiet.failed === 5) toast("Your file can't be saved right now. Press Ctrl+S to see why.");
  }
  quiet.saved = performance.now();
  quiet.saving = false;
}
/** The same when nothing is left to type. */
async function saveWaiting() {
  quiet.saving = true;
  try { quiet.waiting = (await call("save", {})).waiting; } catch (error) { /* tried again */ }
  quiet.saved = performance.now();
  quiet.saving = false;
}
setInterval(saveQuietly, 250);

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
    ? app.words.endedText
    : "Start it again whenever you want to type.";
  $("ended-location").hidden = !session;
  if ($("ended-tip")) $("ended-tip").hidden = !session;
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
  const grouped = session.groups && session.groups.filter((group) => group.typable);
  const typedCells = grouped ? grouped.filter((group) => group.state === "done").length : typingCells.length - skipped;
  const { keys, errors, characters, milliseconds } = session.totals;
  $("finished-title").textContent = skipped ? app.words.end : app.words.allTyped;
  $("finished-text").textContent = skipped ? `Saved. ${skipped} skipped.` : "Saved.";
  drawLocation($("finished-location"));
  const minutes = Math.round(milliseconds / 60000);
  const rows = [
    ["words per minute", speed(characters, milliseconds)],
    ["accuracy", accuracy(keys, errors)],
    [grouped ? `${app.words.groups} finished` : `${app.words.cells} typed`, typedCells],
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
  $("type-skipped").hidden = skipped === 0 || Boolean(grouped);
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

const keywords = new Set(("and as assert async auto await bool break case catch char class const constexpr continue def default " +
  "del delete do double elif else enum except explicit extern false False final finally float for friend from function global " +
  "goto if import in inline int is lambda let long match mutable namespace new noexcept None nonlocal not null nullptr " +
  "operator or override pass private protected public raise return short signed sizeof static struct super switch template " +
  "this throw True true try typedef typename union unsigned using var virtual void volatile while with yield").split(" "));

const codeStrings = String.raw`("""[\s\S]*?(?:"""|$)|'''[\s\S]*?(?:'''|$)|"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?)`;
const codeWords = String.raw`(\b\d[\w.]*)|([A-Za-z_]\w*)`;
const hashComments = new RegExp(codeStrings + String.raw`|(#.*)|` + codeWords, "g");
const slashComments = new RegExp(codeStrings + String.raw`|(\/\/.*|\/\*[\s\S]*?(?:\*\/|$))|` + codeWords + String.raw`|(^[ \t]*#[ \t]*\w+)`, "gm");

/** Colours for code. `comments` is "#" or "//". */
function classifyCode(text, comments = "#") {
  const kinds = new Array(text.length).fill("");
  for (const match of text.matchAll(comments === "#" ? hashComments : slashComments)) {
    const end = match.index + match[0].length;
    let kind = match[1] ? "text" : match[2] ? "note" : match[3] ? "number" : match[5] ? "word" : "";
    if (match[4]) kind = keywords.has(match[4]) ? "word" : text[end] === "(" ? "call" : "";
    if (kind) kinds.fill(kind, match.index, end);
  }
  return kinds;
}

/** Colours the groups of a pattern, in the order of `names`. */
function classifyBy(text, pattern, names) {
  const kinds = new Array(text.length).fill("");
  for (const match of text.matchAll(pattern)) {
    const group = match.slice(1).findIndex((part) => part !== undefined);
    if (group >= 0) kinds.fill(names[group], match.index, match.index + match[0].length);
  }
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
  const typingNow = !$("typing").hidden && !dialogOpen() && $("problem").hidden;
  if (key === "s") {
    event.preventDefault();
    if (!event.repeat && typingNow) saveNow();
  } else if (key === "k") {
    event.preventDefault();
    if (!event.repeat && typingNow) skipCell();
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
  for (const { key } of app.settings) $("set-" + key).value = settings[key];
  $("set-size").value = settings.size;
}
$("settings").addEventListener("input", () => {
  settings = {
    theme: $("set-theme").value,
    ink: $("set-ink").value,
    line: $("set-line").value,
    typo: $("set-typo").value,
    size: Number($("set-size").value),
  };
  for (const { key } of app.settings) settings[key] = $("set-" + key).value;
  applySettings();
});
let settingsBefore = {};
$("settings").addEventListener("close", () => {
  attempt(async () => {
    await call("settings", settings);
    if (!session) return;
    if (app.relayout.every((key) => settings[key] === settingsBefore[key])) {
      if (current && current.wrong === null) { fillForward(); drawCursor(); }
      return;
    }
    // Something else is typed now: keep the progress, then lay it out again.
    if (current) await call("save", progress());
    clearCarried();
    current = null;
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
for (const button of document.querySelectorAll(".continue")) button.onclick = () => continueWork(button);
$("locate-browse").onclick = async () => {
  $("locate-browse").disabled = true;
  await attempt(async () => {
    const { path } = await call("browse");
    if (path) await continueWith(path);
  });
  $("locate-browse").disabled = false;
};
$("locate-form").onsubmit = (event) => { event.preventDefault(); continueWith($("locate-path").value.trim()); };
$("locate-back").onclick = goHome;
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
    if (!path) return;
    if (app.outputHasEnding) await createFile({ path });
    else $("create-folder").value = path; // a folder to put the new one in
  });
  $("create-browse").disabled = false;
};
$("reveal").onclick = () => attempt(() => call("reveal"));
$("type-skipped").onclick = typeSkipped;
$("settings-open").onclick = () => { settingsBefore = { ...settings }; $("settings").showModal(); };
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

/* ---------- Start ---------- */

function start() {
  for (const element of document.querySelectorAll("[data-word]")) {
    element.textContent = app.words[element.dataset.word] || "";
    if (!element.textContent && element.classList.contains("tip")) element.remove();
  }
  for (const button of document.querySelectorAll(".continue")) button.hidden = !app.words.locateTitle;
  for (const { key, label, options } of app.settings) {
    const row = document.createElement("label");
    const select = document.createElement("select");
    select.id = "set-" + key;
    select.append(...options.map(([value, text]) => new Option(text, value)));
    row.append(label, select);
    $("extra-settings").append(row);
    defaults[key] = options[0][0];
  }
  attempt(async () => apply(await call("state")));
}
