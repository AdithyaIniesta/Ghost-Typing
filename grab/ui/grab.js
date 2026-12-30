"use strict";
// The same window for both: inside Ghost Grab it can read the browser and the
// clipboard; opened as a plain HTML file it works with copy and paste.
const token = new URLSearchParams(location.search).get("t");
const inProgram = location.hostname === "127.0.0.1" && Boolean(token);
document.body.classList.toggle("program", inProgram);

const $ = (id) => document.getElementById(id);
let state = Clean.empty();
let earlier = [];
let picked = new Set(), pickedLast = 0;
let messageTimer = 0;

function say(text) {
  $("message").textContent = text;
  $("message").classList.add("show");
  clearTimeout(messageTimer);
  messageTimer = setTimeout(() => $("message").classList.remove("show"), Math.max(3500, text.length * 70));
}

async function call(name, body = {}) {
  const response = await fetch(`/api/${name}`, {
    method: "POST", headers: { "Content-Type": "application/json", "X-Token": token }, body: JSON.stringify(body),
  });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error);
  return result;
}
// Buttons wait for their answer and show what went wrong.
function on(id, action) {
  $(id).addEventListener("click", async () => {
    if ($(id).dataset.busy) return;
    $(id).dataset.busy = "1";
    try { await action(); } catch (error) { say(error.message === "Failed to fetch" ? "Ghost Grab has stopped. Start it again." : error.message); }
    delete $(id).dataset.busy;
  });
}

const language = () => $("language").value;
const size = () => Math.min(200, Math.max(10, Number($("size").value) || 40));
const plural = (count, word) => `${count} ${word}${count === 1 ? "" : "s"}`;

function remember() {
  try { localStorage.setItem("ghost-grab", JSON.stringify({ wish: $("wish").value, language: language(), size: size() })); } catch { /* optional */ }
}
try {
  const saved = JSON.parse(localStorage.getItem("ghost-grab") || "{}");
  if (saved.wish) $("wish").value = saved.wish;
  if (saved.language !== undefined) $("language").value = saved.language;
  if (saved.size) $("size").value = saved.size;
} catch { /* optional */ }

async function copyText(text, note) {
  try {
    if (inProgram) await call("copy", { text });
    else await navigator.clipboard.writeText(text);
  } catch {
    const box = document.createElement("textarea");
    box.value = text;
    document.body.append(box);
    box.select();
    const copied = document.execCommand("copy");
    box.remove();
    if (!copied) throw new Error("The browser didn't allow copying.");
  }
  say(note);
}

// Showing the result

function change(next) {
  earlier.push(state);
  if (earlier.length > 50) earlier.shift();
  state = next;
  picked.clear();
  show();
}

function verdict(found) {
  const count = state.lines.size;
  if (!count) return ["No code yet", ""];
  const lines = plural(count, "line");
  if (found.length) return [`${lines}, ${plural(found.length, "problem")}`, "wait"];
  if (state.blocks.length) return [`${lines}, no line marks to check against`, ""];
  if (state.end) return [`${lines}, complete`, "good"];
  if (state.more) return [`${lines}, more to come`, "wait"];
  return [`${lines}, nothing missing so far`, "good"];
}

function show() {
  const found = Clean.problems(state, language());
  const [text, look] = verdict(found);
  $("verdict").textContent = text;
  $("verdict").className = look;
  for (const id of ["save", "save-as", "copy-code"]) $(id).disabled = !state.lines.size;
  $("clear").disabled = !state.lines.size;
  $("undo").disabled = !earlier.length;

  const braces = Clean.noIndent(state) && (language() === "cpp" || (language() === "" && Clean.guessLanguage(state) === "cpp"));
  const items = found.slice(0, 6).map((problem) => {
    const item = document.createElement("li"), jump = document.createElement("button");
    jump.textContent = problem.text;
    jump.onclick = () => scrollToLine(problem.lines[0]);
    item.append(jump);
    return item;
  });
  if (found.length > 6) items.push(Object.assign(document.createElement("li"), { textContent: `And ${found.length - 6} more.` }));
  if (braces) items.push(Object.assign(document.createElement("li"), { textContent: "The indentation is lost. It can be put back from the braces." }));
  $("problem-list").replaceChildren(...items);
  $("problems").hidden = !items.length;
  $("fix").hidden = !Clean.fixRequest(state, language(), size());
  $("fix").textContent = inProgram ? "Write the repair request in AI Mode" : "Copy a repair request for AI Mode";
  $("braces").hidden = !braces;

  $("blocks").hidden = state.blocks.length < 2;
  $("block-list").replaceChildren(...state.blocks.map((block, index) => {
    const label = document.createElement("label"), box = document.createElement("input");
    box.type = "checkbox";
    box.checked = block.on;
    box.onchange = () => {
      const next = Clean.copy(state);
      next.blocks[index].on = box.checked;
      change(Clean.useBlocks(next));
    };
    label.append(box, `Block ${index + 1}, ${plural(block.text.split("\n").length, "line")}`);
    return label;
  }));
  showPicked();
  showSheet(found);
}

function showSheet(found) {
  if (!state.lines.size) {
    const welcome = document.createElement("div");
    welcome.className = "welcome";
    for (const text of inProgram
      ? ["Write what you need and press Ask AI Mode. It opens in its own browser window.", "When the answer is finished, press Grab code. The clean code appears here."]
      : ["Write what you need and press Ask AI Mode. Google opens in a new tab.", "When the answer is finished, copy it, come back and press Ctrl+V. The clean code appears here."])
      welcome.append(Object.assign(document.createElement("p"), { textContent: text }));
    $("sheet").replaceChildren(welcome);
    return;
  }
  const bad = new Set(found.flatMap((problem) => problem.lines));
  const rows = [];
  let before = 0;
  for (const n of Clean.numbers(state)) {
    if (n > before + 1) {
      const gap = document.createElement("div");
      gap.className = "gap-line";
      gap.textContent = n === before + 2 ? `Line ${n - 1} is missing` : `Lines ${before + 1} to ${n - 1} are missing`;
      rows.push(gap);
    }
    before = n;
    const { indent, code } = state.lines.get(n);
    const row = document.createElement("div"), number = document.createElement("button"), text = document.createElement("span"), lead = document.createElement("span");
    row.className = "row-line" + (bad.has(n) ? " bad" : "") + (picked.has(n) ? " picked" : "");
    row.dataset.n = n;
    number.className = "number";
    number.textContent = n;
    number.tabIndex = -1;
    number.title = "Choose this line to change its indentation";
    text.className = "code";
    lead.className = "lead";
    lead.textContent = " ".repeat(code ? indent : 0);
    text.append(lead, code || " ");
    row.append(number, text);
    rows.push(row);
  }
  const top = $("sheet").scrollTop;
  $("sheet").replaceChildren(...rows);
  $("sheet").scrollTop = top;
}

const scrollToLine = (n) => $("sheet").querySelector(`[data-n="${n}"]`)?.scrollIntoView({ block: "center" });

// Changing the indentation by hand

function showPicked() {
  $("shift").hidden = !picked.size;
  const list = [...picked].sort((a, b) => a - b);
  $("chosen").textContent = `${list.length === 1 ? "Line" : "Lines"} ${Clean.rangeText(list)}`;
  for (const row of $("sheet").querySelectorAll(".row-line")) row.classList.toggle("picked", picked.has(Number(row.dataset.n)));
}
$("sheet").addEventListener("click", (event) => {
  if (!event.target.classList.contains("number")) return;
  const n = Number(event.target.textContent);
  if (event.shiftKey && pickedLast) for (const other of Clean.numbers(state)) { if (other >= Math.min(n, pickedLast) && other <= Math.max(n, pickedLast)) picked.add(other); }
  else if (picked.has(n)) picked.delete(n);
  else picked.add(n);
  pickedLast = n;
  showPicked();
});
function shiftPicked(levels) {
  const keep = new Set(picked);
  change(Clean.shift(state, keep, levels));
  picked = keep;
  show();
}
on("left", () => shiftPicked(-1));
on("right", () => shiftPicked(1));
on("none", () => { picked.clear(); showPicked(); });

// Taking code in

function take(segments, wholePage) {
  const next = Clean.add(state, segments, wholePage);
  if (!next.lines.size) { say("No code was found in this."); return false; }
  const before = state.lines.size;
  change(next);
  if (!$("language").dataset.chosen) {
    const guess = Clean.guessLanguage(state);
    if (guess && guess !== language()) { $("language").value = guess; show(); }
  }
  const added = state.lines.size - before;
  say([...next.notes, wholePage || added <= 0 ? `${plural(state.lines.size, "line")} of code.` : `${plural(added, "line")} added.`].join(" "));
  const first = Clean.problems(state, language())[0];
  if (first) scrollToLine(first.lines[0]);
  return true;
}

// Browsers also copy a formatted version, and that one keeps the indentation.
function takeCopy(html, plain) {
  let segments = [];
  if (html) segments = pageSegments(new DOMParser().parseFromString(html, "text/html").body, false);
  if (!segments.some((segment) => segment.code)) segments = plain ? [{ code: false, text: plain }] : segments;
  return take(segments, false);
}
document.addEventListener("paste", (event) => {
  if (event.target === $("wish") || event.target === $("size")) return;
  event.preventDefault();
  takeCopy(event.clipboardData.getData("text/html"), event.clipboardData.getData("text/plain"));
});
$("paste").addEventListener("click", async () => {
  try {
    const item = (await navigator.clipboard.read())[0];
    const read = async (type) => (item.types.includes(type) ? (await item.getType(type)).text() : "");
    takeCopy(await read("text/html"), await read("text/plain"));
  } catch { say("Press Ctrl+V now."); }
});

on("read", async () => {
  const page = await call("read");
  const count = page.segments.length;
  if (!count) return say("That page is empty.");
  take(page.segments, true);
});

let watchFrom = -1;
$("watch").addEventListener("change", async () => {
  watchFrom = -1;
  while ($("watch").checked) {
    try {
      const copied = await call("clipboard", { after: watchFrom });
      if (watchFrom >= 0 && copied.number !== watchFrom && (copied.html || copied.text)) takeCopy(copied.html, copied.text);
      watchFrom = copied.number;
    } catch (error) { say(error.message); $("watch").checked = false; }
    await new Promise((done) => setTimeout(done, 400));
  }
});

// Asking

function question() {
  if (!$("wish").value.trim()) { $("wish").focus(); throw new Error("Write first what the code should do."); }
  return Clean.question($("wish").value, language(), size());
}
on("ask", async () => {
  const text = question();
  const address = "https://www.google.com/search?udm=50&q=" + encodeURIComponent(text);
  // Very long questions don't fit in a web address.
  if (address.length > 7000) {
    await copyText(text, "The question is too long for the address, so it was copied. Paste it into AI Mode.");
    if (inProgram) await call("open", { address: "https://www.google.com/search?udm=50" });
    else window.open("https://www.google.com/search?udm=50", "_blank", "noopener");
  } else if (inProgram) await call("open", { address });
  else window.open(address, "_blank", "noopener");
});
on("copy-question", () => copyText(question(), "The question is copied."));

async function request(text, name) {
  if (!inProgram) return copyText(text, `The ${name} is copied. Paste it into AI Mode.`);
  await call("write", { text });
  say(`The ${name} is in the AI Mode box. Press Enter there to send it.`);
}
on("again", () => request(Clean.again(size()), "request"));
on("next", () => request("next", `word "next"`));
on("copy-next", () => request("next", `word "next"`));
on("fix", () => request(Clean.fixRequest(state, language(), size()), "repair request"));
on("braces", () => change(Clean.indentFromBraces(state)));

// Saving

const suggested = () => {
  const ending = { python: "py", cpp: "cpp" }[language()] || "txt";
  for (const { code } of state.lines.values()) {
    const name = /^(?:class|struct|def)\s+([A-Za-z]\w*)/.exec(code);
    if (name) return `${name[1].replace(/([a-z0-9])([A-Z])/g, "$1_$2").toLowerCase()}.${ending}`;
  }
  return `code.${ending}`;
};
let chosenFile = null;
async function save(asNew) {
  const text = Clean.text(state, language());
  const gaps = Clean.missing(state).length ? " Lines are still missing; each gap is marked in the file." : "";
  if (inProgram) {
    const result = await call("save", { text, suggested: suggested(), choose: asNew, python: language() === "python" });
    if (!result.path) return;
    $("saved").hidden = false;
    $("saved").textContent = `Saved to ${result.path}`;
    say((result.check ? `Saved, but Python reports: ${result.check}` : result.checked ? "Saved. Python can read it without a syntax error." : "Saved.") + gaps);
    return;
  }
  if (window.showSaveFilePicker) {
    try {
      chosenFile = chosenFile || (await window.showSaveFilePicker({ suggestedName: suggested() }));
      const file = await chosenFile.createWritable();
      await file.write(text);
      await file.close();
      $("saved").hidden = false;
      $("saved").textContent = `Saved to ${chosenFile.name}`;
      return say("Saved." + gaps);
    } catch (error) {
      if (error.name === "AbortError") return;
      chosenFile = null;
    }
  }
  const link = document.createElement("a");
  link.href = URL.createObjectURL(new Blob([text], { type: "text/plain" }));
  link.download = suggested();
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 10000);
  say("Saved to your Downloads folder." + gaps);
}
on("save", () => save(false));
on("save-as", () => save(true));
on("copy-code", () => copyText(Clean.text(state, language()), "The clean code is copied."));
on("undo", () => { state = earlier.pop() || Clean.empty(); picked.clear(); show(); });
on("clear", () => { change(Clean.empty()); chosenFile = null; $("saved").hidden = true; if (inProgram) call("forget-file"); });

$("language").addEventListener("change", () => { $("language").dataset.chosen = "1"; remember(); show(); });
$("size").addEventListener("change", remember);
$("wish").addEventListener("input", remember);
document.addEventListener("keydown", (event) => {
  if (!event.ctrlKey || event.altKey) return;
  if (event.key === "s") { event.preventDefault(); if (!$("save").disabled) $("save").click(); }
  if (event.key === "z" && event.target !== $("wish")) { event.preventDefault(); if (!$("undo").disabled) $("undo").click(); }
});
if (inProgram) {
  setInterval(() => call("ping").catch(() => {}), 60000);
  addEventListener("pagehide", () => navigator.sendBeacon(`/api/bye?t=${token}`));
}
show();
