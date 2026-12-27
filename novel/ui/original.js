"use strict";

/*
 * The original PDF beside the typing, with a highlighter that follows it.
 *
 * The book's text was read out of the PDF, tidied and cut into chapters. To
 * know where each word is on its page, the letters of the book are matched with
 * the letters of the PDF, in order. Only letters and digits count: hyphens at
 * line ends, quotes and spaces differ between the two and don't matter.
 */

const isLetter = (sign) => /[\p{L}\p{N}]/u.test(sign);
const lettersIn = (text) => (text.match(/[\p{L}\p{N}]/gu) || []).length;
/** Letters of a text that was typed. In LaTeX, the names of commands don't count. */
const typedLetters = (text, latex) => lettersIn(latex ? text.replace(/\\[A-Za-z]+/g, " ") : text);

/* ---------- Matching the book with the PDF ---------- */

/** All letters of the PDF in reading order, and which piece of which page each belongs to. */
class PageLetters {
  constructor() {
    this.pieces = []; // {text, cap, x, y, width, size, page}
    this.signs = [];
    this.piece = [];
    this.place = [];  // where in the piece's text
  }

  add(lines) {
    for (const line of lines)
      for (const piece of line.pieces) {
        const index = this.pieces.length;
        this.pieces.push({ ...piece, page: line.page });
        for (let i = 0; i < piece.text.length; i += 1) {
          if (!isLetter(piece.text[i])) continue;
          this.signs.push(piece.text[i].toLowerCase()[0]);
          this.piece.push(index);
          this.place.push(i);
        }
      }
  }

  finish() {
    this.text = this.signs.join("");
    this.signs = null;
    this.piece = Uint32Array.from(this.piece);
    this.place = Uint32Array.from(this.place);
  }
}

/** For every letter of the book its number in the PDF, or -1. `blocks` are the book's paragraphs, letters only. */
function matchLetters(blocks, page) {
  const total = blocks.reduce((sum, block) => sum + block.length, 0);
  const places = new Int32Array(total).fill(-1);

  // Long paragraphs are found first, one after the other. They pin down the
  // short ones between them, such as a title that is also in the contents.
  const LONG = 60;
  const SAMPLE = 30;
  const starts = new Array(blocks.length).fill(-1);
  let from = 0;
  blocks.forEach((block, i) => {
    if (block.length < LONG) return;
    // A running title can interrupt a sample, so a few places are tried.
    for (let offset = 0; offset + SAMPLE <= block.length && offset <= SAMPLE * 6; offset += SAMPLE) {
      const at = page.indexOf(block.slice(offset, offset + SAMPLE), from);
      if (at < 0) continue;
      starts[i] = Math.max(from, at - offset);
      from = at + SAMPLE;
      return;
    }
  });
  const limits = new Array(blocks.length);
  let limit = page.length;
  for (let i = blocks.length - 1; i >= 0; i -= 1) {
    limits[i] = limit;
    if (starts[i] >= 0) limit = starts[i];
  }

  let first = 0;
  let next = 0; // the first letter of the PDF that isn't taken
  blocks.forEach((block, i) => {
    let at = starts[i];
    if (at < 0 && block) {
      // A title stands right before its text, so the last place counts for it.
      const beforeText = i + 1 < blocks.length && starts[i + 1] >= 0;
      const spot = page.slice(next, limits[i]);
      const found = beforeText ? spot.lastIndexOf(block) : spot.indexOf(block);
      at = found < 0 ? next : next + found;
    }
    at = Math.max(at, next);
    for (let k = 0; k < block.length; k += 1) {
      if (at < limits[i] && block[k] === page[at]) {
        places[first + k] = at;
        at += 1;
        continue;
      }
      // A page number, a running title or a letter read differently: find where both go on.
      const sample = block.slice(k, k + 14);
      const skip = sample.length < 4 ? -1 : page.slice(at, Math.min(at + 900, limits[i])).indexOf(sample);
      if (skip < 0) continue;
      at += skip;
      places[first + k] = at;
      at += 1;
    }
    for (let k = first + block.length - 1; k >= first; k -= 1)
      if (places[k] >= 0) { next = places[k] + 1; break; }
    first += block.length;
  });
  return places;
}

/* ---------- The panel ---------- */

const original = (() => {
  let input = "";       // which PDF is shown, and for which output
  let visit = 0;        // a new one makes unfinished work stop
  let pdf = null;
  let letters = null;   // PageLetters, once the whole PDF is read
  let places = null;    // book letter -> PDF letter
  let onPage = [];      // page -> [first, last] book letter on it
  let sides = [];       // page -> [left, right] edge of its text
  let usualWidth = 0;   // of the text on most pages, so the size stays the same
  let chapters = [];    // chapters -> parts: {text, first, count, typed, words}
  let shown = 0;        // the page on the screen
  let view = null;
  let drawnFor = 0;     // width of the panel when the page was drawn
  let looking = false;  // leafing through instead of following the typing
  let lastWord = "";
  const pen = document.createElement("canvas").getContext("2d");
  const note = (text) => { $("original-note").textContent = text; };

  async function open(session) {
    const wanted = [session.input, session.outputFolder, session.outputName, session.style].join("\n");
    if (wanted === input) { lastWord = ""; looking = false; follow(true); return; }
    close();
    input = wanted;
    const mine = visit;
    note("Opening the original");
    try {
      const [document, book] = await Promise.all([openPdf("pdf"), call("original")]);
      if (mine !== visit) { document.destroy(); return; }
      pdf = document;
      const found = new PageLetters();
      for (let number = 1; number <= pdf.numPages; number += 1) {
        found.add(await readPage(pdf, number, false));
        if (mine !== visit) return;
        if (number % 10 === 0) note(`Finding your place: page ${number} of ${pdf.numPages}`);
      }
      found.finish();
      let first = 0;
      const blocks = [];
      const latex = session.style === "latex";
      chapters = book.chapters.map((parts) => parts.map((part) => {
        for (const block of part.text.split("\n\n")) blocks.push([...block].filter(isLetter).map((sign) => sign.toLowerCase()[0]).join(""));
        const count = lettersIn(part.text);
        const entry = { text: part.text, first, count, typed: part.done ? count : typedLetters(part.started, latex) };
        first += count;
        return entry;
      }));
      places = matchLetters(blocks, found.text);
      letters = found;
      for (let i = 0; i < places.length; i += 1) {
        if (places[i] < 0) continue;
        const { page } = letters.pieces[letters.piece[places[i]]];
        if (onPage[page]) onPage[page][1] = i;
        else onPage[page] = [i, i];
      }
      for (const { page, x, width } of letters.pieces) {
        const side = sides[page];
        if (side) { side[0] = Math.min(side[0], x); side[1] = Math.max(side[1], x + width); }
        else sides[page] = [x, x + width];
      }
      const widths = Object.values(sides).map(([left, right]) => right - left).sort((a, b) => a - b);
      usualWidth = widths[Math.floor(widths.length * 0.8)] || 0;
      note("");
      follow(true);
    } catch (error) {
      if (mine === visit) note("The original can't be shown here. You can keep typing.");
    }
  }

  function close() {
    visit += 1;
    pdf?.destroy();
    pdf = letters = places = view = null;
    chapters = [];
    onPage = [];
    sides = [];
    shown = 0;
    input = lastWord = "";
    looking = false;
    $("original-sheet").hidden = true;
    $("original-sheet").replaceChildren();
    $("original-page").textContent = "";
    $("original-place").hidden = true;
  }

  /** The words of a part as [first letter, letter after the last]. */
  function wordsOf(part) {
    if (part.words) return part.words;
    part.words = [];
    let at = 0;
    for (const [word] of part.text.matchAll(/[^\s\u2014\u2013]+/g)) {
      const count = lettersIn(word);
      if (count) part.words.push([at, at + count]);
      at += count;
    }
    return part.words;
  }

  /** Brings the chapter being typed up to date. */
  function update() {
    const parts = chapters[Number(session.group)];
    if (!parts) return null;
    const latex = session.style === "latex";
    for (const cell of typingCells) {
      const part = parts[cell.index];
      if (!part) continue;
      if (!latex && part.text !== cell.source) Object.assign(part, { text: cell.source, words: null }); // a space was added
      const position = current && current.cell === cell ? current.at : cell.position || 0;
      part.typed = cell.status === "typed" ? part.count : Math.min(part.count, typedLetters(cell.source.slice(0, position), latex));
    }
    return parts;
  }

  /** Moves the highlighter to where the typing is, and turns the page if needed. */
  function follow(force = false) {
    if (!letters || !session || sideTab !== "original") return;
    const parts = update();
    if (!parts) return;
    const part = current ? parts[current.cell.index] : parts[0];
    if (!part) return;
    const word = wordsOf(part).find(([, end]) => end > part.typed);
    const key = `${session.group}/${current?.cell.index}/${word ? word[0] : "end"}`;
    if (key === lastWord && !force) return;
    lastWord = key;
    if (!force) looking = false;
    const page = pageAt(part.first + (word ? word[0] : Math.max(0, part.count - 1)));
    if (!looking && page !== shown) show(page);
    else mark();
    drawTools();
  }

  /** The page of a book letter, or of the nearest one after or before it that was found. */
  function pageAt(letter) {
    for (let distance = 0; distance < 3000; distance += 1)
      for (const at of [letter + distance, letter - distance])
        if (places[at] >= 0) return letters.pieces[letters.piece[places[at]]].page;
    return shown || 1;
  }

  function drawTools() {
    $("original-page").textContent = shown ? `${shown} / ${pdf.numPages}` : "";
    $("original-before").disabled = shown <= 1;
    $("original-after").disabled = !pdf || shown >= pdf.numPages;
    $("original-place").hidden = !looking;
  }

  /** Draws a page. The old one stays until the new one is ready. */
  async function show(number) {
    shown = number;
    drawTools();
    const mine = visit;
    const source = await pdf.getPage(number);
    if (mine !== visit || shown !== number) return;
    const width = $("original").clientWidth - 28;
    if (width < 50) { shown = 0; return; } // hidden: drawn when it's back
    const sharpness = window.devicePixelRatio || 1;
    const viewport = frame(source, number, width);
    const canvas = document.createElement("canvas");
    canvas.width = Math.floor(width * sharpness);
    canvas.height = Math.floor(viewport.height * sharpness);
    canvas.setAttribute("role", "img");
    canvas.setAttribute("aria-label", `Page ${number} of the original`);
    await source.render({ canvasContext: canvas.getContext("2d"), viewport, transform: [sharpness, 0, 0, sharpness, 0, 0] }).promise.catch(() => {});
    if (mine !== visit || shown !== number) return;
    view = viewport;
    drawnFor = width + 28;
    $("original-sheet").replaceChildren(canvas);
    $("original-sheet").hidden = false;
    $("original").scrollTop = 0;
    mark();
  }

  /** The view of a page without its empty side margins, so the print is as big as it can be. */
  function frame(source, number, width) {
    const whole = source.getViewport({ scale: 1 });
    const side = sides[number];
    if (!side || source.rotate) return source.getViewport({ scale: width / whole.width });
    const margin = whole.width * 0.035;
    const wanted = Math.min(whole.width, Math.max(side[1] - side[0], usualWidth) + margin * 2);
    const scale = width / wanted;
    const middle = (side[1] - side[0] > usualWidth * 0.7 ? (side[0] + side[1]) / 2 : whole.viewBox[0] + whole.width / 2) - whole.viewBox[0];
    const left = Math.min(Math.max(0, middle - wanted / 2), whole.width - wanted);
    return source.getViewport({ scale, offsetX: -left * scale });
  }

  /** How far into a piece of text a sign is, as a part of its width. */
  function along(piece, place) {
    const text = piece.cap ? piece.text.slice(piece.cap.text.length) : piece.text;
    const start = piece.cap ? place - piece.cap.text.length : place;
    pen.font = "100px Georgia, serif";
    const all = pen.measureText(text).width || 1;
    return piece.x + piece.width * (pen.measureText(text.slice(0, Math.max(0, start))).width / all);
  }

  /** Boxes around book letters from `from` up to `to` that are on the shown page. */
  function boxes(from, to) {
    const result = [];
    const box = (x0, x1, y, size) => {
      const last = result[result.length - 1];
      if (last && Math.abs(last.y - y) < size * 0.3 && x0 - last.x1 < size * 1.5 && x0 >= last.x0 - 1) last.x1 = Math.max(last.x1, x1);
      else result.push({ x0, x1, y, size });
    };
    const range = onPage[shown];
    if (!range) return result;
    to = Math.min(to, range[1] + 1);
    for (let i = Math.max(from, range[0]); i < to;) {
      const at = places[i];
      if (at < 0) { i += 1; continue; }
      const index = letters.piece[at];
      const piece = letters.pieces[index];
      if (piece.page !== shown) { i += 1; continue; }
      let end = i;
      while (end + 1 < to && places[end + 1] >= 0 && letters.piece[places[end + 1]] === index) end += 1;
      let start = letters.place[at];
      let stop = letters.place[places[end]] + 1;
      // Quotes and full stops belong to their word.
      while (start > 0 && !/\s/.test(piece.text[start - 1]) && !isLetter(piece.text[start - 1])) start -= 1;
      while (stop < piece.text.length && !/\s/.test(piece.text[stop]) && !isLetter(piece.text[stop])) stop += 1;
      if (piece.cap && start < piece.cap.text.length) box(piece.cap.x, piece.cap.x + piece.cap.width, piece.cap.y, piece.cap.size);
      if (!piece.cap || stop > piece.cap.text.length) box(along(piece, start), along(piece, stop), piece.y, piece.size);
      i = end + 1;
    }
    return result;
  }

  function mark() {
    if (!view || !letters) return;
    const sheet = $("original-sheet");
    const draw = ({ x0, x1, y, size }, now) => {
      const [a, b, c, d] = view.convertToViewportRectangle([x0 - size * 0.06, y - size * 0.24, x1 + size * 0.06, y + size * 0.8]);
      const ink = document.createElement("i");
      if (now) ink.className = "now";
      ink.style.left = `${Math.min(a, c)}px`;
      ink.style.top = `${Math.min(b, d)}px`;
      ink.style.width = `${Math.abs(c - a)}px`;
      ink.style.height = `${Math.abs(d - b)}px`;
      return ink;
    };
    const marks = [];
    let now = null;
    const active = current && chapters[Number(session.group)]?.[current.cell.index];
    for (const parts of chapters)
      for (const part of parts) {
        if (!onPage[shown] || part.first > onPage[shown][1] || part.first + part.count <= onPage[shown][0]) continue;
        // Whole words only: the highlighter moves when a word is finished.
        const open = part.typed < part.count ? wordsOf(part).find(([, end]) => end > part.typed) : null;
        const done = open ? open[0] : part.typed;
        if (done) marks.push(...boxes(part.first, part.first + done).map((box) => draw(box, false)));
        if (part === active && open) {
          const word = boxes(part.first + open[0], part.first + open[1]).map((box) => draw(box, true));
          now = word[0] || null;
          marks.push(...word);
        }
      }
    for (const old of sheet.querySelectorAll("i")) old.remove();
    sheet.append(...marks);
    if (now && !looking) {
      const box = $("original");
      const top = sheet.offsetTop - box.offsetTop + parseFloat(now.style.top);
      if (top < box.scrollTop + 40 || top > box.scrollTop + box.clientHeight * 0.7)
        box.scrollTo({ top: top - box.clientHeight * 0.3, behavior: "auto" });
    }
  }

  const leaf = (step) => {
    if (!pdf || shown + step < 1 || shown + step > pdf.numPages) return;
    looking = true;
    show(shown + step);
    focusKeys();
  };
  $("original-before").onclick = () => leaf(-1);
  $("original-after").onclick = () => leaf(1);
  $("original-place").onclick = () => { looking = false; follow(true); focusKeys(); };

  /** The word at a point of the page, and its box on the screen. */
  function wordAt(event) {
    if (!view || !letters) return null;
    const sheet = $("original-sheet").getBoundingClientRect();
    const [x, y] = view.convertToPdfPoint(event.clientX - sheet.left, event.clientY - sheet.top);
    const onLine = letters.pieces.filter((piece) => piece.page === shown && y > piece.y - piece.size * 0.3 && y < piece.y + piece.size * 0.9)
      .sort((a, b) => a.x - b.x);
    // The signs of the line with their places. Pieces that touch belong together.
    const signs = [];
    let before = null;
    for (const piece of onLine) {
      if (before && piece.x - (before.x + before.width) > piece.size * 0.12) signs.push({ sign: " " });
      const text = piece.cap ? piece.text.slice(piece.cap.text.length) : piece.text;
      const shift = piece.cap ? piece.cap.text.length : 0;
      if (shift) signs.push({ sign: piece.cap.text, from: piece.cap.x, to: piece.cap.x + piece.cap.width, piece });
      for (let i = 0; i < text.length; i += 1) signs.push({ sign: text[i], from: along(piece, shift + i), to: along(piece, shift + i + 1), piece });
      before = piece;
    }
    const isPart = (entry) => entry && /[\p{L}\p{M}\p{N}'\u2019\u2010-]/u.test(entry.sign);
    let first = signs.findIndex((entry) => entry.piece && x >= entry.from && x <= entry.to);
    if (first < 0 || !isPart(signs[first])) return null;
    let last = first;
    while (isPart(signs[first - 1])) first -= 1;
    while (isPart(signs[last + 1])) last += 1;
    const piece = signs[first].piece;
    const [a, b, c, d] = view.convertToViewportRectangle([signs[first].from, piece.y - piece.size * 0.24, signs[last].to, piece.y + piece.size * 0.8]);
    const word = signs.slice(first, last + 1).map((entry) => entry.sign).join("");
    return { word, box: { left: sheet.left + Math.min(a, c), right: sheet.left + Math.max(a, c), top: sheet.top + Math.min(b, d), bottom: sheet.top + Math.max(b, d) } };
  }
  $("original-sheet").addEventListener("click", (event) => {
    const found = wordAt(event);
    dictionaryLoaded.then(() => (found ? dictionary.show(found.word, found.box) : dictionary.close())).catch(() => {});
    focusKeys();
  });

  let resized = 0;
  new ResizeObserver(() => {
    clearTimeout(resized);
    resized = setTimeout(() => {
      if (!pdf || !letters || $("original").clientWidth < 80) return;
      if (!shown) follow(true);
      else if ($("original").clientWidth !== drawnFor) show(shown);
    }, 150);
  }).observe($("original"));

  return { open, follow, close };
})();
