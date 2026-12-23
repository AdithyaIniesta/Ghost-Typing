"use strict";

/* Ghost Type: Jupyter notebooks. The typing screen itself is in typing.js. */

const isMarkdown = (cell) => cell.type === "markdown";

Object.assign(app, {
  title: "Ghost Type",
  outputHasEnding: true,
  words: {
    lead: "Open a Jupyter notebook and type over its text and code, cell by cell. What you type is saved in a new file.",
    browse: "Choose a notebook",
    recent: "Recent notebooks",
    sample: "Try the sample notebook",
    createNew: "Create a new file",
    another: "Choose another notebook",
    openAnother: "Open another notebook",
    createTitle: "Create a file for your typing",
    createName: "File name",
    createFolder: "Folder",
    createButton: "Create file",
    skip: "Skip cell",
    cell: "Cell",
    cells: "cells",
    typeSkipped: "Type the skipped cells",
    reload: "Is it open in Jupyter? Choose File, then Reload Notebook from Disk to see this there.",
    end: "End of the notebook",
    allTyped: "You typed the whole notebook",
    endedText: "What you typed is in this file. Open the notebook again to continue where you stopped.",
  },
  createText: (file) => `It will hold only what you type from ${file.name}, and it's saved after every cell.`,
  settings: [
    { key: "scope", label: "What I type", options: [["all", "Markdown and code"], ["code", "Code only"], ["markdown", "Markdown only"]] },
    { key: "edited", label: "When a cell changed in the original", options: [["lines", "Type only the changed lines"], ["whole", "Type the whole cell again"]] },
    { key: "placeholders", label: "Cells I haven't typed", options: [["off", "Leave them out of my file"], ["on", "Show a note in their place"]] },
  ],
  relayout: ["scope", "placeholders"],
  filterCells: (cells, opened) => (opened.scope === "all" ? cells : cells.filter((cell) => cell.type === opened.scope)),
  cellName: (cell) => `${isMarkdown(cell) ? "Markdown" : "Code"} Cell ${cell.number}`,
  mapMark: (cell) => (isMarkdown(cell) ? "\u00B6" : ""),
  mapClass: (cell) => cell.type,
  classify: (text, cell) =>
    isMarkdown(cell)
      ? classifyBy(text, /(^#{1,6} .*)|(`[^`]+`)|(\$\$[\s\S]+?\$\$|\$[^$\n]+\$)|(\*\*[^*\n]+\*\*)/gm, ["call", "text", "number", "word"])
      : classifyCode(text, "#"),
  hangs: (cell) => !isMarkdown(cell),
  notes: notesAbove,
  screens: { changes: showChanges },
});

/** The text just above a code cell, for context. */
function notesAbove(cell) {
  const all = session.cells;
  let from = cell.index;
  if (cell.type === "code") while (from > 0 && all[from - 1].type !== "code") from -= 1;
  const parts = [];
  const add = (tag, text) => {
    const element = document.createElement(tag);
    element.textContent = text;
    parts.push(element);
  };
  for (const note of all.slice(from, cell.index).filter(isMarkdown)) {
    let paragraph = [];
    const flush = () => {
      if (paragraph.length) add("p", paragraph.join("\n"));
      paragraph = [];
    };
    for (const line of note.source.split("\n")) {
      const heading = /^#{1,6}\s+(.*)$/.exec(line);
      if (heading) {
        flush();
        add("h2", heading[1]);
      } else if (line.trim() === "") flush();
      else paragraph.push(line);
    }
    flush();
  }
  return parts;
}

/* ---------- Changes in the original ---------- */

screens.push("changes");
$("extra-screens").innerHTML = `
  <main id="changes" class="sheet" hidden>
    <h1>The original has changed</h1>
    <p class="lead" id="changes-text"></p>
    <div id="changes-lists"></div>
    <label class="check" id="changes-remove-row"><input id="changes-remove" type="checkbox" checked>
      <span>Remove deleted cells from my file too. A backup is saved first.</span></label>
    <div class="buttons">
      <button id="changes-apply" class="primary large" type="button">Continue typing</button>
      <button id="changes-later" class="large" type="button">Not now</button>
    </div>
  </main>`;

function showChanges(changes) {
  const count = (n, one, many) => (n ? [`${n} ${n === 1 ? one : many}`] : []);
  $("changes-text").textContent = [
    ...count(changes.added.length, "new cell", "new cells"),
    ...count(changes.edited.length, "edited", "edited"),
    ...count(changes.deleted.length, "deleted", "deleted"),
    ...count(changes.moved, "moved", "moved"),
    `${changes.unchanged} unchanged`,
  ].join(", ") + ". You type only what's new.";
  const list = (title, rows, describe) => {
    if (!rows.length) return [];
    const section = document.createElement("section");
    const heading = document.createElement("h2");
    const items = document.createElement("ul");
    section.className = "change-list";
    heading.textContent = title;
    items.append(...rows.map((row) => {
      const item = document.createElement("li");
      const line = document.createElement("code");
      const note = document.createElement("small");
      line.textContent = row.line;
      note.textContent = describe(row);
      item.append(line, note);
      return item;
    }));
    section.append(heading, items);
    return [section];
  };
  const lines = (n) => `${n} line${n === 1 ? "" : "s"} to type`;
  $("changes-lists").replaceChildren(
    ...list("New", changes.added, (row) => lines(row.lines)),
    ...list("Edited", changes.edited, (row) => (row.lines ? lines(row.lines) : "nothing to type")),
    ...list("Deleted", changes.deleted, () => ""),
  );
  $("changes-remove-row").hidden = changes.deleted.length === 0;
  $("changes-remove").checked = true;
  show("changes");
  $("changes-apply").focus();
}

$("changes-apply").onclick = () => attempt(async () => apply(await call("apply-changes", { removeDeleted: $("changes-remove").checked })));
$("changes-later").onclick = () => attempt(async () => apply(await call("drop-changes")));

const checkButton = document.createElement("button");
checkButton.type = "button";
checkButton.textContent = "Check for changes";
checkButton.onclick = async () => {
  if (!current || busy) return;
  busy = true;
  await attempt(async () => {
    const state = await call("check-changes", progress());
    clearCarried();
    current = null;
    apply(state);
  });
  busy = false;
};
$("extra-buttons").append(checkButton);

start();
