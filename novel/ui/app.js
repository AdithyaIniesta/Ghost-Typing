"use strict";

/* Ghost Novel: PDF novels, written as LaTeX. The typing screen itself is in typing.js. */

const sheet = document.createElement("link");
sheet.rel = "stylesheet";
sheet.href = "/novel.css";
document.head.append(sheet);
const load = (address) => new Promise((resolve, reject) => {
  const script = document.createElement("script");
  script.src = address;
  script.onload = resolve;
  script.onerror = () => reject(new Error("A part of the program didn't load. Start it again."));
  document.head.append(script);
});
const readerLoaded = load("/reader.js");
const dictionaryLoaded = load("/dictionary.js");
const originalLoaded = readerLoaded.then(() => load("/original.js"));

const inLatex = () => session && session.style === "latex";

// Keys that stand for typographic signs.
const keyFor = {
  "\u2018": "'", "\u2019": "'", "\u201A": "'", "\u201B": "'", "\u2032": "'",
  "\u201C": '"', "\u201D": '"', "\u201E": '"', "\u2033": '"', "\u00AB": '"', "\u00BB": '"',
  "\u2013": "-", "\u2014": "-", "\u2010": "-", "\u2011": "-", "\u2212": "-", "\u2026": ".", "\u00A0": " ",
};

Object.assign(app, {
  title: "Ghost Novel",
  outputHasEnding: false,
  words: {
    lead: "Open a novel as a PDF and type over it, chapter by chapter. What you type is written as a LaTeX document that you can render as a book.",
    browse: "Choose a PDF",
    recent: "Recent novels",
    sample: "Try the sample story",
    createNew: "Create a new folder",
    another: "Choose another novel",
    openAnother: "Open another novel",
    locateTitle: "Where is the novel?",
    locateText: "Choose the PDF this book was typed from. Then you continue where you stopped.",
    createTitle: "Create a folder for your book",
    createName: "Folder name",
    createFolder: "Inside",
    createButton: "Create folder",
    skip: "Skip part",
    cell: "Part",
    cells: "parts",
    groups: "chapters",
    where: " in this chapter",
    end: "You typed the whole novel",
    allTyped: "You typed the whole novel",
    groupDone: "Every word of it is in your LaTeX document.",
    endedText: "What you typed is in this folder. Open the PDF again to continue where you stopped.",
  },
  createText: () => "It gets the LaTeX document, its fonts and, when you render it, the finished PDF.",
  settings: [
    { key: "style", label: "What I type", options: [["words", "The words of the novel"], ["latex", "The LaTeX code"]] },
  ],
  relayout: ["style"],
  mostBars: 6,
  hangs: () => false,
  cellName: (cell) => `Part ${cell.number}`,
  isFilledIn: (letter) => (letter < " " || letter > "~") && !keyFor[letter],
  accepts: (letter, wanted) => keyFor[wanted] === letter,
  classify: (text, cell) => {
    if (inLatex()) return classifyBy(text, /(\\[A-Za-z]+|\\[^A-Za-z])|([{}])|(``|''|---?)/g, ["word", "number", "text"]);
    const kinds = new Array(text.length).fill("");
    for (const [start, end] of cell.italic || []) kinds.fill("italic", start, end);
    return kinds;
  },
  drawGroups: (box) => {
    const place = box.scrollTop;
    box.replaceChildren(...session.groups.map((group) => groupButton(group, group.name)));
    box.scrollTop = place;
    box.querySelector(".current")?.scrollIntoView({ block: "nearest" });
  },
  groupFinished: (done, next) => toast(`${done.name} finished. Next: ${next.name}`),
  opened: () => {
    document.body.classList.toggle("prose", !inLatex());
  },
  started: () => {
    $("side").hidden = false;
    originalLoaded.then(() => original.open(session)).catch(() => {});
  },
  spaceFits: (run) => {
    const between = (sign) => sign && !/[\s\uD800-\uDFFF]/.test(sign);
    return !inLatex() && between(run.text[run.at - 1]) && between(run.text[run.at]);
  },
  changeSpace: (cell, position, add) => call("space", { cell: cell.index, position, add }),
  moved: (run) => {
    dictionaryLoaded.then(() => dictionary.close()).catch(() => {});
    if (sideTab === "latex") showLatex(run);
    originalLoaded.then(() => original.follow()).catch(() => {});
  },
  screens: { reading: readPdf },
});

/* ---------- Beside the text: the original page, or the LaTeX being written ---------- */

$("side").innerHTML = `
  <header id="side-bar">
    <button id="tab-original" type="button" aria-pressed="true">Original</button>
    <button id="tab-latex" type="button" aria-pressed="false">LaTeX</button>
    <kbd>F2</kbd>
    <span class="gap"></span>
    <span id="original-tools">
      <button id="original-place" type="button" hidden>My place</button>
      <button id="original-before" type="button" aria-label="Page before">&lsaquo;</button>
      <span id="original-page"></span>
      <button id="original-after" type="button" aria-label="Next page">&rsaquo;</button>
    </span>
  </header>
  <div id="original"><p id="original-note" role="status"></p><div id="original-sheet" hidden></div></div>
  <div id="latex-box" hidden><pre id="latex"></pre></div>`;

let sideTab = "original";
function showTab(name) {
  sideTab = name;
  for (const tab of ["original", "latex"]) $("tab-" + tab).setAttribute("aria-pressed", String(tab === name));
  $("original").hidden = $("original-tools").hidden = name !== "original";
  $("latex-box").hidden = name !== "latex";
  latexShown = "";
  if (name === "latex" && current) showLatex(current);
  if (name === "original") originalLoaded.then(() => original.follow(true)).catch(() => {});
  focusKeys();
}
$("tab-original").onclick = () => showTab("original");
$("tab-latex").onclick = () => showTab("latex");
document.addEventListener("keydown", (event) => {
  if (event.key !== "F2" || event.ctrlKey || event.altKey || event.shiftKey) return;
  event.preventDefault();
  if (!event.repeat && !$("typing").hidden && !dialogOpen()) showTab(sideTab === "original" ? "latex" : "original");
});

let latexTimer = 0;
let latexShown = "";

function showLatex(run) {
  const wanted = `${session.group}/${run.cell.index}/${run.at}`;
  if (latexTimer || wanted === latexShown) return;
  latexTimer = setTimeout(async () => {
    latexTimer = 0;
    if (!current || closed) return;
    latexShown = `${session.group}/${current.cell.index}/${current.at}`;
    try {
      const { latex } = await call("latex", { cell: current.cell.index, position: placeOf(current) });
      $("latex").textContent = latex;
      $("latex-box").scrollTop = $("latex-box").scrollHeight;
    } catch { /* the next key tries again */ }
    if (current && latexShown !== `${session.group}/${current.cell.index}/${current.at}`) showLatex(current);
  }, 120);
}

/* ---------- Extra screens ---------- */

screens.push("reading", "found", "paper");
$("extra-screens").innerHTML = `
  <main id="reading" class="sheet" hidden>
    <h1 id="reading-title"></h1>
    <p class="lead" id="reading-text" role="status"></p>
    <progress id="reading-bar" value="0" max="1"></progress>
    <div class="buttons"><button id="reading-back" class="large" type="button">Choose another novel</button></div>
  </main>
  <main id="found" class="sheet" hidden>
    <h1>Check your book</h1>
    <p class="lead" id="found-text"></p>
    <form id="found-form">
      <label for="found-title">Title</label>
      <input id="found-title" type="text" autocomplete="off" spellcheck="false">
      <label for="found-author">Author</label>
      <input id="found-author" type="text" autocomplete="off" spellcheck="false">
      <h2>Chapters</h2>
      <ul id="found-chapters"></ul>
      <div class="buttons">
        <button class="primary large" type="submit">Continue</button>
        <button id="found-back" class="large" type="button">Choose another novel</button>
      </div>
    </form>
  </main>
  <div id="paper" hidden>
    <header>
      <b id="paper-name"></b>
      <span id="paper-pages"></span>
      <span class="gap"></span>
      <button id="paper-show" type="button">Show the file</button>
      <button id="paper-back" class="primary" type="button">Back to typing</button>
    </header>
    <div id="paper-scroll"></div>
  </div>`;

let pdfLibrary = null;
async function openPdf(download) {
  if (!pdfLibrary) {
    pdfLibrary = await import("/pdf/pdf.min.mjs");
    pdfLibrary.GlobalWorkerOptions.workerSrc = "/pdf/pdf.worker.min.mjs";
  }
  const response = await fetch(`/api/${download}`, { method: "POST", headers: { "X-Token": token } });
  if (!response.ok) throw new Error((await response.json()).error);
  return pdfLibrary.getDocument({ data: await response.arrayBuffer(), isEvalSupported: false, verbosity: 0 }).promise
    .catch((error) => {
      throw new Error(error?.name === "PasswordException"
        ? "This PDF is locked with a password. Save an unlocked copy first."
        : "This PDF is damaged and can't be read.");
    });
}

let reading = 0;
let found = null;

async function readPdf({ name, stem }) {
  const mine = ++reading;
  $("reading-title").textContent = name;
  $("reading-text").textContent = "Reading the text of the PDF";
  $("reading-bar").removeAttribute("value");
  show("reading");
  const good = await attempt(async () => {
    await readerLoaded;
    const pdf = await openPdf("pdf");
    const book = await readNovel(pdf, stem.replace(/[_-]+/g, " "), (page, pages) => {
      if (mine !== reading) throw new Error("");
      $("reading-text").textContent = `Reading page ${page} of ${pages}`;
      $("reading-bar").max = pages;
      $("reading-bar").value = page;
    });
    pdf.destroy();
    if (mine === reading) showFound(book);
  });
  if (!good && mine === reading) $("reading-text").textContent = "This PDF can't be used.";
  if (mine !== reading) $("problem").hidden = true;
}

function showFound(book) {
  found = book;
  const words = (chapter) => chapter.paragraphs.reduce((sum, { runs = [] }) => sum + runs.map((run) => run.text).join("").split(/\s+/).filter(Boolean).length, 0);
  const counts = book.chapters.map(words);
  const letters = book.chapters.flatMap((chapter) => chapter.paragraphs.flatMap(({ runs = [] }) => runs.map((run) => run.text))).join("");
  const typable = letters.replace(/[^\x21-\x7E\u2018-\u201F\u2013\u2014\u2026]/g, "").length / Math.max(1, letters.replace(/\s/g, "").length);
  $("found-text").textContent = `Found ${counts.reduce((a, b) => a + b, 0).toLocaleString("en")} words in ${book.chapters.length} chapter${book.chapters.length === 1 ? "" : "s"}. ` +
    (typable < 0.6 ? "Most letters aren't on an English keyboard, so they would be filled in for you." : "You can skip any part while typing.");
  $("found-title").value = book.title;
  $("found-author").value = book.author;
  $("found-chapters").replaceChildren(...book.chapters.map((chapter, i) => {
    const row = document.createElement("li");
    const name = document.createElement("span");
    const count = document.createElement("small");
    name.textContent = chapter.title || (book.chapters.length === 1 ? "Text" : "Opening pages");
    count.textContent = `${counts[i].toLocaleString("en")} words`;
    row.append(name, count);
    return row;
  }));
  show("found");
  $("found-title").focus();
}

$("found-form").onsubmit = (event) => {
  event.preventDefault();
  const book = { ...found, title: $("found-title").value.trim() || "Untitled", author: $("found-author").value.trim() };
  attempt(async () => apply(await call("book", { book })));
};
$("reading-back").onclick = $("found-back").onclick = () => { reading += 1; goHome(); };

/* ---------- Render ---------- */

const renderButton = document.createElement("button");
renderButton.type = "button";
renderButton.className = "primary";
renderButton.textContent = "Render";
renderButton.onclick = render;
$("extra-buttons").append(renderButton);
let paper = null;

async function render() {
  if (!session || busy || closed) return;
  busy = true;
  renderButton.disabled = true;
  renderButton.textContent = "Rendering";
  const good = await attempt(async () => {
    const run = current;
    const body = progress();
    await call("save", body);
    if (run) markSent(run); else clearCarried();
    addTotals(body.added);
    const result = await call("render");
    if (!result.ok) throw new Error(result.problem);
    await showPaper(result.file);
  });
  busy = false;
  renderButton.disabled = false;
  renderButton.textContent = "Render";
  if (!good) focusKeys();
}

async function showPaper(name) {
  paper?.destroy();
  paper = await openPdf("rendered");
  $("paper-name").textContent = name;
  $("paper-pages").textContent = `${paper.numPages} page${paper.numPages === 1 ? "" : "s"}`;
  show("paper");
  const box = $("paper-scroll");
  const first = (await paper.getPage(1)).getViewport({ scale: 1 });
  const width = Math.min(box.clientWidth - 60, 720);
  const scale = width / first.width;
  const draw = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (!entry.isIntersecting) continue;
      draw.unobserve(entry.target);
      drawPage(entry.target, scale);
    }
  }, { root: box, rootMargin: "800px" });
  box.replaceChildren(...Array.from({ length: paper.numPages }, (unused, i) => {
    const canvas = document.createElement("canvas");
    canvas.dataset.page = i + 1;
    canvas.style.width = `${width}px`;
    canvas.style.height = `${first.height * scale}px`;
    canvas.setAttribute("aria-label", `Page ${i + 1}`);
    draw.observe(canvas);
    return canvas;
  }));
  box.scrollTop = 0;
  $("paper-back").focus();
}

async function drawPage(canvas, scale) {
  const page = await paper.getPage(Number(canvas.dataset.page));
  const viewport = page.getViewport({ scale: scale * (window.devicePixelRatio || 1) });
  canvas.width = viewport.width;
  canvas.height = viewport.height;
  await page.render({ canvasContext: canvas.getContext("2d"), viewport }).promise.catch(() => {});
}

$("paper-show").onclick = () => attempt(() => call("reveal"));
$("paper-back").onclick = () => { show("typing"); focusKeys(); };

start();
