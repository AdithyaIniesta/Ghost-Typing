"use strict";

/*
 * Reads the text of a novel out of a PDF. A PDF only says which letters go
 * where on the page, so lines, paragraphs and chapters are worked out here from
 * positions, sizes and the PDF's own bookmarks.
 */

const median = (numbers) => {
  if (!numbers.length) return 0;
  const sorted = [...numbers].sort((a, b) => a - b);
  return sorted[Math.floor(sorted.length / 2)];
};

/** The value that occurs most, after rounding to `step`. `weight` counts one entry more than once. */
function mostCommon(entries, step) {
  const counts = new Map();
  for (const [value, weight] of entries) {
    const key = Math.round(value / step) * step;
    counts.set(key, (counts.get(key) || 0) + weight);
  }
  return [...counts].sort((a, b) => b[1] - a[1])[0]?.[0] ?? 0;
}

const ligatures = { "\uFB00": "ff", "\uFB01": "fi", "\uFB02": "fl", "\uFB03": "ffi", "\uFB04": "ffl", "\uFB05": "st", "\uFB06": "st" };
// Older TeX fonts don't name these letters, so they arrive as control codes.
const texLetters = {
  "\u001B": "ff", "\u001C": "fi", "\u001D": "fl", "\u001E": "ffi", "\u001F": "ffl",
  "\u000B": "ff", "\u000C": "fi", "\u000D": "fl", "\u000E": "ffi", "\u000F": "ffl",
  "\u0010": "\u201C", "\u0011": "\u201D", "\u0012": "\u201E", "\u0015": "\u2013", "\u0016": "\u2014",
};
const cleaned = (text) => text
  .replace(/[\uFB00-\uFB06]/g, (letter) => ligatures[letter])
  .replace(/[\u0000-\u0008\u000B-\u001F\uFFFD]/g, (letter) => texLetters[letter] || "")
  .replace(/[\t\u2002-\u200A\u202F]/g, " ")
  .replace(/[\u200B-\u200D\uFEFF]/g, "");

/* ---------- Pages to lines ---------- */

/** `fonts` false skips italics and bold, which is much faster. */
async function readPage(pdf, number, fonts = true) {
  const page = await pdf.getPage(number);
  const [, , , height] = page.getViewport({ scale: 1 }).viewBox;
  const content = await page.getTextContent({ includeMarkedContent: false });
  // Font names tell italics and bold. They are known once the page is laid out.
  if (fonts) await page.getOperatorList();
  const styles = new Map();
  const styleOf = (fontName) => {
    if (!styles.has(fontName)) {
      let font = null;
      try { font = page.commonObjs.get(fontName); } catch { /* not loaded: plain */ }
      const name = font?.name || "";
      styles.set(fontName, {
        italic: Boolean(font?.italic) || /ital|obli|slant|cmti|cmsl/i.test(name),
        bold: Boolean(font?.bold || font?.black) || /bold|black|heavy|cmbx/i.test(name),
      });
    }
    return styles.get(fontName);
  };

  const pieces = [];
  for (const item of content.items) {
    const [a, b, c, d, x, y] = item.transform;
    if (!item.str || Math.abs(b) > Math.abs(a) * 0.2) continue; // turned text: stamps, spines
    pieces.push({ text: cleaned(item.str), x, y, width: item.width, size: Math.hypot(c, d), ...styleOf(item.fontName) });
  }
  page.cleanup();

  // A drop cap reaches down over two or three lines. Its letter belongs to the
  // first of them, and those lines aren't indented.
  const usual = median(pieces.filter((piece) => piece.text.trim()).map((piece) => piece.size));
  const caps = pieces.filter((piece) => /^["\u201C\u2018']?[A-Z]$/.test(piece.text.trim()) && piece.size > usual * 1.8);
  const beside = (cap) => pieces.filter((piece) => piece !== cap && piece.text.trim() && piece.size < cap.size * 0.6 &&
    piece.x > cap.x && piece.y >= cap.y - 1 && piece.y < cap.y + cap.size);
  const dropCaps = [];
  for (const cap of caps) {
    const near = beside(cap);
    if (!near.length) continue;
    const top = Math.max(...near.map((piece) => piece.y));
    const first = near.filter((piece) => Math.abs(piece.y - top) < 2).sort((p, q) => p.x - q.x)[0];
    if (new Set(near.map((piece) => Math.round(piece.y / 3))).size < 2 || first.x - cap.x > cap.size * 2) continue;
    first.text = cap.text.trim() + first.text;
    first.cap = { ...cap, text: cap.text.trim() }; // where that letter is on the page
    dropCaps.push({ x: cap.x, bottom: cap.y - 1, top: top + 1 });
    cap.text = "";
  }

  // Pieces at about the same height are one line. The biggest letter sets the height.
  const lines = [];
  for (const piece of pieces.sort((p, q) => q.y - p.y || p.x - q.x)) {
    const line = lines.find((entry) => Math.abs(entry.y - piece.y) < Math.max(entry.size, piece.size) * 0.45);
    if (line) {
      line.pieces.push(piece);
      if (piece.text.trim() && piece.size > line.size) { line.size = piece.size; line.y = piece.y; }
    } else if (piece.text.trim()) lines.push({ y: piece.y, size: piece.size, pieces: [piece] });
  }
  const result = [];
  for (const line of lines.sort((p, q) => q.y - p.y)) {
    line.pieces.sort((p, q) => p.x - q.x);
    const runs = [];
    let end = null;
    for (const piece of line.pieces) {
      let { text } = piece;
      const last = runs[runs.length - 1];
      const gap = end === null ? 0 : piece.x - end;
      if (last && gap > piece.size * 0.16 && !/\s$/.test(last.text) && !/^\s/.test(text)) text = " " + text;
      end = Math.max(end ?? 0, piece.x + piece.width);
      if (!text) continue;
      if (last && ((last.italic === piece.italic && last.bold === piece.bold) || !text.trim())) last.text += text;
      else runs.push({ text, italic: piece.italic, bold: piece.bold });
    }
    const text = runs.map((run) => run.text).join("");
    if (!text.trim()) continue;
    const visible = line.pieces.filter((piece) => piece.text.trim());
    result.push({
      page: number, y: line.y, size: line.size, runs, text: text.replace(/\s+/g, " ").trim(),
      left: dropCaps.find((cap) => line.y >= cap.bottom && line.y <= cap.top && visible[0].x > cap.x)?.x ?? visible[0].x,
      right: Math.max(...visible.map((piece) => piece.x + piece.width)), pageHeight: height,
      pieces: line.pieces,
    });
  }
  return result;
}

/* ---------- What isn't part of the story ---------- */

/** Page numbers, and the title that repeats at the top or bottom of pages. */
function withoutRunningLines(pages, names) {
  const isNumber = (line) => /^[\s\-\u2013\u2014|.\[\]]*(\d{1,4}|[ivxlc]{1,7})[\s\-\u2013\u2014|.\[\]]*$/i.test(line.text);
  // The page number at either end differs on every page. "Chapter 2" keeps its
  // number: it differs because it is a real heading.
  const shape = (line) => {
    const text = line.text.toLowerCase().replace(/^\d{1,4}\b[\s|]*/, "");
    const shorter = text.replace(/[\s|]*\b\d{1,4}$/, "").trim();
    return /^(chapter|part|book|section|canto|act)?$/.test(shorter) ? text.trim() : shorter;
  };
  const atEdge = (line) => line.y > line.pageHeight * 0.86 || line.y < line.pageHeight * 0.14;
  const edges = (lines) => (lines.length > 2 ? [lines[0], lines[lines.length - 1]] : lines).filter(atEdge);
  const counts = new Map();
  for (const lines of pages) for (const key of new Set(edges(lines).map(shape))) counts.set(key, (counts.get(key) || 0) + 1);
  const known = new Set(names.map((name) => name.toLowerCase().replace(/[\u2018\u2019]/g, "'")).filter((name) => name.length > 3));
  const drop = (line) => isNumber(line) || (pages.length > 1 && pages[0] && !pages[0].includes(line) && known.has(shape(line).replace(/[\u2018\u2019]/g, "'"))) || (shape(line).length > 1 && counts.get(shape(line)) >= 2);
  return pages.map((lines) => {
    let rest = lines.filter((line) => !edges(lines).includes(line) || !drop(line));
    // A page number right beside a running title that was a line of its own.
    if (rest.length < lines.length) rest = rest.filter((line) => !edges(rest).includes(line) || !isNumber(line));
    return rest;
  });
}

/** The table of contents: a page with that heading, and pages after it that are mostly "title ... number". */
function withoutContents(pages) {
  let inside = false;
  return pages.map((lines) => {
    const listed = lines.filter((line) => /(\s|\.)(\d{1,4}|[ivxlc]{1,6})$/.test(line.text)).length;
    if (lines.slice(0, 4).some((line) => /^(table of )?contents$/i.test(line.text))) inside = true;
    else if (inside && listed < lines.length * 0.5) inside = false;
    return inside ? [] : lines;
  });
}

/* ---------- Lines to paragraphs ---------- */

const endsSentence = (text) => /[.!?\u2026:]["'\u201D\u2019)\]]*$/.test(text) || /[\u2014\u2013-]["\u201D\u2019]$/.test(text);
const isSceneBreak = (text) => /^([*\u2022\u2042\u2217\u25C6\u2766\u2767#~]\s*){1,7}$/.test(text) || /^(\u2014|\u2013|-|_|\s){3,}$/.test(text);
const chapterName = /^(chapter|part|book|prologue|epilogue|preface|foreword|introduction|afterword|interlude|canto|act|section)\b[\s\S]{0,60}$/i;
const onlyNumber = /^(\d{1,3}|[IVXLC]{1,7}|one|two|three|four|five|six|seven|eight|nine|ten|eleven|twelve)\.?$/i;

function measurePages(pages) {
  const all = pages.flat();
  const size = mostCommon(all.map((line) => [line.size, line.text.length]), 0.5);
  const body = all.filter((line) => Math.abs(line.size - size) < 0.8);
  const gaps = [];
  for (const lines of pages)
    for (let i = 1; i < lines.length; i += 1) {
      const gap = lines[i - 1].y - lines[i].y;
      if (gap > size * 0.8 && gap < size * 2.6) gaps.push([gap, 1]);
    }
  const spacing = mostCommon(gaps, 0.5) || size * 1.25;
  // Left and right pages can have different margins.
  const margins = new Map();
  for (const lines of pages) {
    const long = lines.filter((line) => Math.abs(line.size - size) < 0.8 && line.text.length > 25);
    if (!long.length) continue;
    // The leftmost place where more than one line begins. On a page of dialogue
    // most lines are indented, so the usual place would be wrong.
    const lefts = long.map((line) => line.left).sort((a, b) => a - b);
    const left = lefts.find((value, i) => lefts[i + 1] - value < 1.5) ?? lefts[0];
    margins.set(long[0].page, { left, right: Math.max(...long.map((line) => line.right)) });
  }
  const usual = { left: median(body.map((line) => line.left)), right: median([...margins.values()].map((margin) => margin.right)) };
  return { size, spacing, margin: (page) => margins.get(page) || usual };
}

function joinRuns(target, runs) {
  for (const run of runs) {
    const last = target[target.length - 1];
    if (last && last.italic === run.italic && last.bold === run.bold) last.text += run.text;
    else target.push({ ...run });
  }
}

function tidyRuns(runs) {
  const result = [];
  joinRuns(result, runs.filter((run) => run.text));
  let space = true;
  for (const run of result) {
    run.text = run.text.replace(/\s+/g, " ");
    if (space) run.text = run.text.replace(/^ /, "");
    if (run.text) space = run.text.endsWith(" ");
  }
  const last = result[result.length - 1];
  if (last) last.text = last.text.trimEnd();
  return result.filter((run) => run.text);
}

/**
 * Decides if a hyphen at the end of a line belongs to the word: "looking-glass"
 * but "consider-ing". The rest of the book shows how the word is written.
 */
function hyphenJudge(pages) {
  const compounds = new Set();
  const words = new Map();
  let cut = false;
  for (const line of pages.flat()) {
    // The rest of a cut word at the start of a line isn't a word.
    const text = cut ? line.text.replace(/^[A-Za-z]+/, "") : line.text;
    cut = /[-\u00AD\u2010]$/.test(line.text);
    for (const match of text.matchAll(/[A-Za-z]+(?:-[A-Za-z]+)+(?=[^A-Za-z-])/g)) compounds.add(match[0].toLowerCase());
    for (const match of text.matchAll(/(?<![A-Za-z-])[A-Za-z]+(?![A-Za-z-])/g)) {
      const word = match[0].toLowerCase();
      words.set(word, (words.get(word) || 0) + 1);
    }
  }
  return (first, second) => {
    const [a, b] = [first.toLowerCase(), second.toLowerCase()];
    if (compounds.has(`${a}-${b}`)) return true;
    if (words.has(a + b)) return false;
    return a.length > 2 && b.length > 2 && words.has(a) && words.has(b);
  };
}

function toParagraphs(pages, measures) {
  const { size, spacing } = measures;
  const keepsHyphen = hyphenJudge(pages);
  const paragraphs = [];
  let open = null;
  let before = null;
  for (const line of pages.flat()) {
    const margin = measures.margin(line.page);
    const width = margin.right - margin.left;
    const samePage = before && before.page === line.page;
    const gap = samePage ? before.y - line.y : 0;
    const indent = line.left - margin.left;
    const beforeMargin = before && measures.margin(before.page);
    const beforeShort = before && before.right < beforeMargin.right - width * 0.12;
    const centered = Math.abs((line.left - margin.left) - (margin.right - line.right)) < width * 0.06 && indent > width * 0.08;
    const heading = line.size > size * 1.15;
    const big = open && open.heading;
    const lineGap = heading ? Math.max(spacing, line.size * 1.3) : spacing;
    const indented = indent > size * 0.7 && indent < width * 0.45;
    // Inside a quotation every line is indented.
    const quoted = open && Math.abs(line.left - open.left) < 1.5 &&
      (open.lines > 1 ? open.indented === open.lines : before.right < beforeMargin.right - size * 1.2 && !endsSentence(before.text));
    const starts =
      !open || isSceneBreak(line.text) || open.sceneBreak ||
      (samePage && gap > lineGap * 1.45) ||
      heading !== big || (heading && Math.abs(line.size - open.size) > size * 0.12) ||
      (!heading && indented && !centered && !quoted) ||
      (!heading && centered !== open.centered && (centered || open.centered)) ||
      (!heading && beforeShort && endsSentence(before.text));
    if (starts) {
      open = {
        page: line.page, y: line.y, pageHeight: line.pageHeight, size: line.size, left: line.left, heading, centered,
        sceneBreak: isSceneBreak(line.text), space: samePage ? gap / spacing : 9, lines: 0, indented: 0, runs: [],
      };
      paragraphs.push(open);
      joinRuns(open.runs, line.runs);
    } else {
      const last = open.runs[open.runs.length - 1];
      const broken = /([A-Za-z\u00C0-\u024F]+)[-\u00AD\u2010]\s*$/.exec(last.text);
      const next = /^\s*([A-Za-z\u00C0-\u024F]+)/.exec(line.runs[0].text);
      const runs = line.runs.map((run) => ({ ...run }));
      if (broken && next) {
        const compound = keepsHyphen(broken[1], next[1]);
        const capital = /^[A-Z]/.test(next[1]) && !/^[A-Z]{2,}$/.test(broken[1]);
        if (!compound && !capital) last.text = last.text.replace(/[-\u00AD\u2010]\s*$/, "");
        else last.text = last.text.trimEnd();
        runs[0].text = runs[0].text.trimStart();
      } else last.text = last.text.trimEnd() + (/\u2014\s*$/.test(last.text) ? "" : " ");
      joinRuns(open.runs, runs);
    }
    open.lines += 1;
    if (indented) open.indented += 1;
    before = line;
  }
  for (const paragraph of paragraphs) {
    paragraph.runs = tidyRuns(paragraph.runs);
    paragraph.text = paragraph.runs.map((run) => run.text).join("").replace(/\u00AD/g, "");
    for (const run of paragraph.runs) run.text = run.text.replace(/\u00AD/g, "");
    if (/^\S\s\S(\s\S)+$/.test(paragraph.text) && paragraph.heading) paragraph.text = paragraph.text.replace(/ /g, ""); // s p a c e d
  }
  return paragraphs.filter((paragraph) => paragraph.text);
}

/** A big first letter is its own piece in the PDF: put it back in front of its word. */
function joinDropCaps(paragraphs) {
  for (let i = 0; i + 1 < paragraphs.length; i += 1) {
    const cap = paragraphs[i];
    const rest = paragraphs[i + 1];
    if (/^["\u201C\u2018']?[A-Z]$/.test(cap.text) && cap.heading && !rest.heading && cap.page === rest.page && !onlyNumberLine(cap, rest)) {
      rest.runs[0] = { ...rest.runs[0], text: cap.text + rest.runs[0].text };
      rest.text = cap.text + rest.text;
      paragraphs.splice(i, 1);
    }
  }
  return paragraphs;
}
const onlyNumberLine = (cap, rest) => /^[IVXLC]$/.test(cap.text) && cap.centered && !/^[a-z]/.test(rest.text);

/* ---------- Paragraphs to chapters ---------- */

const isChapterHeading = (paragraph) =>
  paragraph.text.length < 90 && paragraph.lines <= 4 && !paragraph.sceneBreak &&
  (paragraph.heading ||
    (chapterName.test(paragraph.text) && paragraph.text.length < 60 && !/[a-z][.,;]$/.test(paragraph.text) && (paragraph.space > 1.4 || paragraph.centered)) ||
    (onlyNumber.test(paragraph.text) && paragraph.centered && paragraph.space > 1.4));

/** Bookmarks of the PDF: [{title, page, y}] in reading order. */
async function readBookmarks(pdf) {
  const outline = await pdf.getOutline().catch(() => null);
  if (!outline) return [];
  const marks = [];
  const visit = async (items) => {
    for (const item of items) {
      try {
        const target = typeof item.dest === "string" ? await pdf.getDestination(item.dest) : item.dest;
        if (target) {
          const page = (typeof target[0] === "object" ? await pdf.getPageIndex(target[0]) : target[0]) + 1;
          marks.push({ title: cleaned(item.title).replace(/\s+/g, " ").trim(), page, y: target[1]?.name === "XYZ" ? target[3] : null });
        }
      } catch { /* a broken bookmark */ }
      if (item.items?.length) await visit(item.items);
    }
  };
  await visit(outline);
  return marks.filter((mark) => mark.title);
}

const plain = (text) => text.toLowerCase().replace(/[^a-z0-9]+/g, "");

function toChapters(paragraphs, marks) {
  const chapters = [];
  const start = (title) => { chapters.push({ title, paragraphs: [] }); };
  const add = (paragraph) => {
    if (!chapters.length) start("");
    const { paragraphs: list } = chapters[chapters.length - 1];
    if (paragraph.sceneBreak) {
      if (list.length && !list[list.length - 1].break) list.push({ break: true });
      return;
    }
    list.push({ runs: paragraph.runs });
  };

  if (marks.length >= 2) {
    // Where each bookmark points: the heading with its words, or the first text from there on.
    const starts = new Map();
    let from = 0;
    for (const mark of marks) {
      let at = -1;
      for (let i = from; i < paragraphs.length && paragraphs[i].page <= mark.page + 1; i += 1) {
        const text = plain(paragraphs[i].text);
        if (paragraphs[i].page >= mark.page && text && text.length < 90 && (plain(mark.title).includes(text) || text.includes(plain(mark.title)))) { at = i; break; }
      }
      if (at < 0) at = paragraphs.findIndex((paragraph, i) => i >= from && (paragraph.page > mark.page || (paragraph.page === mark.page && (mark.y === null || paragraph.y <= mark.y + 2))));
      if (at < 0) continue;
      // "Chapter 2" above the title belongs to the heading.
      while (at > from && paragraphs[at - 1].page === paragraphs[at].page && isChapterHeading(paragraphs[at - 1])) at -= 1;
      if (starts.has(at)) starts.set(at, `${starts.get(at)}: ${mark.title}`);
      else starts.set(at, mark.title);
      from = at;
    }
    let title = "";
    let headings = 0;
    paragraphs.forEach((paragraph, i) => {
      if (starts.has(i)) { title = plain(starts.get(i)); start(starts.get(i)); headings = 4; }
      // The heading itself is in the title already.
      if (headings > 0 && (isChapterHeading(paragraph) || (plain(paragraph.text) && title.includes(plain(paragraph.text))))) { headings -= 1; return; }
      headings = 0;
      add(paragraph);
    });
  } else {
    let heading = null;
    for (const paragraph of paragraphs) {
      const below = heading && heading.page === paragraph.page && paragraph.centered && paragraph.text.length < 90 && paragraph.lines <= 3;
      if (isChapterHeading(paragraph) || below) {
        // "Chapter 1" and "The Storm" right below it are one title.
        if (heading && heading.page === paragraph.page) {
          const joined = chapters[chapters.length - 1];
          joined.title += (/[.:!?]$/.test(joined.title) ? " " : ": ") + paragraph.text;
        } else start(paragraph.text);
        heading = paragraph;
      } else {
        heading = null;
        add(paragraph);
      }
    }
  }
  for (const chapter of chapters) {
    while (chapter.paragraphs.length && chapter.paragraphs[chapter.paragraphs.length - 1].break) chapter.paragraphs.pop();
    // "Chapter I The Two Poets" is a number and a name.
    chapter.title = chapter.title.replace(/^((?:chapter|part|book)\s+(?:[ivxlc]+|\d+|one|two|three|four|five|six|seven|eight|nine|ten|eleven|twelve|thirteen|fourteen|fifteen))\b[.:]?\s+(?=\S)/i, "$1: ").replace(/\.: /, ": ");
    if (/^[A-Z\s\d.,:;'!?\u2019&-]+$/.test(chapter.title) && /[A-Z]{4}/.test(chapter.title)) chapter.title = titleCase(chapter.title);
  }
  return chapters.filter((chapter) => chapter.paragraphs.length);
}

function titleCase(text) {
  const small = new Set(["a", "an", "and", "as", "at", "but", "by", "for", "in", "of", "on", "or", "the", "to", "with"]);
  return text.toLowerCase().split(" ").map((word, i, all) =>
    /^[ivxlc]+[.:]?$/.test(word) && word.length > 1 ? word.toUpperCase()
      : i > 0 && small.has(word) && !/:$/.test(all[i - 1]) ? word : word.replace(/[a-z]/, (letter) => letter.toUpperCase())).join(" ");
}

/* ---------- All together ---------- */

/** Reads a whole PDF. `progress(page, pages)` is called along the way. */
async function readNovel(pdf, fallbackTitle, progress) {
  const pages = [];
  for (let number = 1; number <= pdf.numPages; number += 1) {
    pages.push(await readPage(pdf, number));
    progress(number, pdf.numPages);
  }
  const letters = pages.flat().reduce((sum, line) => sum + line.text.length, 0);
  if (letters < Math.max(200, pdf.numPages * 25))
    throw new Error("This PDF holds pictures of pages, not text, so there is nothing to type. Look for a PDF whose text you can select.");
  const { info } = await pdf.getMetadata().catch(() => ({ info: {} }));
  const kept = withoutContents(withoutRunningLines(pages, [info?.Title, info?.Author, fallbackTitle].filter((name) => typeof name === "string")));
  const paragraphs = joinDropCaps(toParagraphs(kept, measurePages(kept)));
  const chapters = toChapters(paragraphs, await readBookmarks(pdf));
  const usable = (text) => typeof text === "string" && text.trim().length > 1 && !/\.(docx?|indd|qxd|tex|dvi|pdf)$|^untitled|microsoft word/i.test(text.trim());
  return {
    title: usable(info?.Title) ? info.Title.trim() : fallbackTitle,
    author: usable(info?.Author) ? info.Author.trim() : "",
    chapters,
  };
}
