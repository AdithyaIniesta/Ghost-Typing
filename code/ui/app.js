"use strict";

/* Ghost Code: folders of source files. The typing screen itself is in typing.js. */

Object.assign(app, {
  title: "Ghost Code",
  outputHasEnding: false,
  words: {
    lead: "Open a folder of code and type over its files, one by one. You get a second folder with the same files, all empty, that fill up as you type.",
    browse: "Choose a folder",
    recent: "Recent folders",
    sample: "Try the sample project",
    createNew: "Create a new folder",
    another: "Choose another folder",
    openAnother: "Open another folder",
    createTitle: "Create a folder for your typing",
    createName: "Folder name",
    createFolder: "Inside",
    createButton: "Create folder",
    skip: "Skip part",
    cell: "Part",
    cells: "parts",
    groups: "files",
    where: " in this file",
    end: "You typed the whole folder",
    allTyped: "You typed the whole folder",
    groupDone: "Your copy is the same as the original.",
    endedText: "What you typed is in this folder. Open the original folder again to continue where you stopped.",
  },
  createText: (file) => `It gets every file and subfolder of ${file.name}, all empty. The original isn't changed.`,
  cellName: (cell) => `${fileName()}, part ${cell.number}`,
  classify,
  mostBars: 12,
  drawGroups: drawTree,
  groupFinished: (done, next) => toast(`${done.name} finished. Next: ${next.name}`),
});

const fileName = () => session.group.slice(session.group.lastIndexOf("/") + 1);

function classify(text) {
  const name = fileName().toLowerCase();
  const ending = name.slice(name.lastIndexOf(".") + 1);
  if (["md", "rst"].includes(ending)) return classifyBy(text, /(^#{1,6} .*)|(`[^`\n]+`)|(\*\*[^*\n]+\*\*)/gm, ["call", "text", "word"]);
  if (["py", "pyi", "sh", "bash", "yaml", "yml", "toml", "ini", "cfg", "cmake", "rb", "r", "jl", "pl", "launch", "msg"].includes(ending) ||
      ["cmakelists.txt", "makefile", "dockerfile"].includes(name)) return classifyCode(text, "#");
  if (["txt", "csv", "json", "xml", "html", "tex"].includes(ending)) return classifyCode(text, "#").map((kind) => (kind === "note" ? "" : kind));
  return classifyCode(text, "//");
}

const openFolders = new Set();

/** The files as a tree. Folders open by click; the one with the open file is always open. */
function drawTree(box) {
  const place = box.scrollTop;
  const folders = new Map([["", { element: box, done: 0, all: 0 }]]);
  box.replaceChildren();
  const folderOf = (path) => {
    if (folders.has(path)) return folders.get(path);
    const cut = path.lastIndexOf("/");
    const parent = folderOf(cut < 0 ? "" : path.slice(0, cut));
    const element = document.createElement("details");
    const summary = document.createElement("summary");
    summary.textContent = path.slice(cut + 1);
    element.append(summary);
    element.open = openFolders.has(path) || session.group.startsWith(path + "/");
    element.ontoggle = () => (element.open ? openFolders.add(path) : openFolders.delete(path));
    parent.element.append(element);
    const folder = { element };
    folders.set(path, folder);
    return folder;
  };
  for (const group of session.groups) {
    const cut = group.id.lastIndexOf("/");
    folderOf(cut < 0 ? "" : group.id.slice(0, cut)).element.append(groupButton(group, group.name));
  }
  box.scrollTop = place;
  box.querySelector(".current")?.scrollIntoView({ block: "nearest" });
}

start();
