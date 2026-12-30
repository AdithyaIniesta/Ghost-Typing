"use strict";
// Turns answers from AI Mode into clean code. No page access in this file.
//
// The AI is asked to write each line as  number|level|code , for example
// 012|2|return total . The number shows missing or repeated lines, the level
// gives the indentation back even when every leading space was lost.
const Clean = (() => {
  const UNIT = 4;
  const MARK = /^\s*(\d{1,5})\s*[|¦｜]\s*(\d{1,2})\s*[|¦｜](.*)$/;
  const SIGNAL = /^\s*(?:#|\/\/)?\s*[*_`]*(END|MORE)[*_`]*\.?\s*$/;

  const tidy = (text) =>
    text.replace(/\r\n?/g, "\n").replace(/[\u00a0\u2007\u202f]/g, " ").replace(/[\u200b\u200c\u200d\u2060\ufeff]/g, "");

  // Pasting can also lose the line breaks: 001|0|import os002|0|import sys
  function splitGlued(line) {
    const parts = [];
    for (;;) {
      const mark = MARK.exec(line);
      if (!mark) break;
      const next = String(Number(mark[1]) + 1).padStart(mark[1].length, "0");
      const start = line.length - mark[3].length;
      const found = mark[1].length < 3 ? -1 : line.slice(start).search(new RegExp(next + "\\s*[|¦｜]\\s*\\d{1,2}\\s*[|¦｜]"));
      if (found < 0) break;
      parts.push(line.slice(0, start + found));
      line = line.slice(start + found);
    }
    parts.push(line);
    return parts;
  }

  // [{n, indent, code}] in one run, or {signal}, or {stray} for a line without a mark.
  function readMarks(text) {
    const found = [];
    for (const raw of tidy(text).split("\n"))
      for (const line of splitGlued(raw)) {
        const mark = MARK.exec(line);
        if (mark) {
          const signal = SIGNAL.exec(mark[3]);
          if (signal) found.push({ signal: signal[1] });
          else found.push({ n: Number(mark[1]), indent: Number(mark[2]) * UNIT, code: mark[3].trim() });
        } else if (SIGNAL.test(line)) found.push({ signal: SIGNAL.exec(line)[1] });
        else if (line.trim() && !/^\s*```/.test(line)) found.push({ stray: line.trim() });
      }
    return found;
  }
  const marksIn = (text) => readMarks(text).filter((item) => item.n !== undefined).length;

  const empty = () => ({ lines: new Map(), blocks: [], end: 0, more: false, last: 0, strays: [], notes: [] });
  const copy = (state) => ({
    ...state, lines: new Map(state.lines), blocks: state.blocks.map((block) => ({ ...block })),
    strays: [...state.strays], notes: [],
  });

  function addRun(state, run) {
    if (!run.length) return;
    const first = run[0].n;
    if (run.some((line) => line.n === 1) && state.lines.size) {
      const both = run.filter((line) => state.lines.has(line.n));
      const changed = both.filter((line) => state.lines.get(line.n).code !== line.code);
      if (changed.length * 2 > both.length) {
        state.lines.clear();
        Object.assign(state, { end: 0, more: false, strays: [], last: 0 });
        state.notes.push("A new program starts at line 1, so the earlier one was replaced.");
      }
    }
    // Continues the part before it, or starts the program again.
    state.inOrder = first === 1 || first === state.last + 1;
    const replaced = [];
    for (const line of run) {
      const before = state.lines.get(line.n);
      if (before && (before.code !== line.code || before.indent !== line.indent)) replaced.push(line.n);
      state.lines.set(line.n, { indent: line.indent, code: line.code });
      state.last = line.n;
    }
    if (replaced.length) state.notes.push(`${lineWord(replaced)} replaced by the newer version.`);
    if (state.end && state.last > state.end) state.end = 0;
  }

  function signal(state, word) {
    if (!state.last || !state.inOrder) return;
    if (word === "MORE") { state.more = true; state.end = 0; return; }
    state.more = false;
    state.end = state.last;
    for (const n of [...state.lines.keys()]) if (n > state.end) state.lines.delete(n);
  }

  // Adds one paste or one page. Returns a new state, so undo is keeping the old one.
  function add(before, segments, wholePage) {
    const state = wholePage ? empty() : copy(before);
    const codes = segments.filter((segment) => segment.code);
    const marked = codes.some((segment) => marksIn(segment.text) >= 1);
    const useText = !marked && segments.some((segment) => marksIn(segment.text) >= 1);
    if (marked || useText) {
      state.blocks = [];
      if (!before.lines.size || before.blocks.length) { state.lines = new Map(); state.end = 0; state.last = 0; }
      for (const segment of segments) {
        const inCode = segment.code || useText;
        const items = readMarks(segment.text);
        if (inCode && !items.some((item) => item.n !== undefined) && segment.code) continue;
        let run = [];
        const flush = () => { addRun(state, run); run = []; };
        items.forEach((item, index) => {
          if (item.signal) { flush(); signal(state, item.signal); }
          else if (item.n !== undefined && inCode) {
            if (run.length && item.n === 1) flush();
            run.push(item);
          } else if (item.stray && segment.code && items.slice(0, index).some((x) => x.n !== undefined))
            state.strays.push({ after: run.length ? run[run.length - 1].n : state.last, text: item.stray });
        });
        flush();
      }
      return state;
    }
    // No marks: keep the code as it is.
    const plain = (codes.length ? codes : segments).map((segment) => tidy(segment.text)).filter((text) => text.trim());
    if (!plain.length) return copy(before);
    if (before.lines.size && !before.blocks.length) { state.lines = new Map(); state.notes.push("This code has no line marks, so it starts a new program."); }
    Object.assign(state, { end: 0, more: false, last: 0, strays: [] });
    plain.forEach((text, index) =>
      state.blocks.push({ text: dedent(text), on: !wholePage || index === plain.length - 1 }));
    return useBlocks(state);
  }

  function dedent(text) {
    const lines = text.replace(/\t/g, "    ").split("\n").map((line) => line.trimEnd());
    while (lines.length && !lines[0]) lines.shift();
    while (lines.length && !lines[lines.length - 1]) lines.pop();
    const margin = Math.min(...lines.filter(Boolean).map((line) => line.length - line.trimStart().length));
    return lines.map((line) => line.slice(margin)).join("\n");
  }

  // Rebuilds the lines from the code blocks that are switched on.
  function useBlocks(state) {
    state.lines = new Map();
    let n = 0;
    for (const block of state.blocks.filter((item) => item.on))
      for (const line of block.text.split("\n")) {
        const code = line.trimStart();
        state.lines.set(++n, { indent: line.length - code.length, code });
      }
    return state;
  }

  const numbers = (state) => [...state.lines.keys()].sort((a, b) => a - b);

  function ranges(list) {
    const result = [];
    for (const n of list) {
      const last = result[result.length - 1];
      if (last && n === last[1] + 1) last[1] = n;
      else result.push([n, n]);
    }
    return result;
  }
  const rangeText = (list) => {
    const all = ranges(list).map(([from, to]) => (from === to ? `${from}` : `${from} to ${to}`));
    return all.length < 2 ? all.join("") : all.slice(0, -1).join(", ") + " and " + all[all.length - 1];
  };
  const lineWord = (list) => (list.length === 1 ? "Line " : "Lines ") + rangeText(list);

  function missing(state) {
    const all = numbers(state);
    const top = all.length ? all[all.length - 1] : 0;
    const gaps = [];
    for (let n = 1; n < top; ++n) if (!state.lines.has(n)) gaps.push(n);
    return gaps;
  }

  function guessLanguage(state) {
    let python = 0, braces = 0;
    for (const { code } of state.lines.values()) {
      if (/^(def |class |if .*:$|for .*:$|elif |import \w+$|from \w[\w.]* import|print\(|with .*:$|@\w|self\.)/.test(code)) ++python;
      if (/[;{}]\s*$|^#include|^\/\//.test(code)) ++braces;
    }
    return python === 0 && braces === 0 ? "" : python >= braces ? "python" : "cpp";
  }

  // Follows strings, comments and brackets over the lines.
  // Per line: depth and open string before it, and whether it ends with ":".
  function scan(state, python) {
    const result = [];
    let depth = 0, open = "", braces = 0;
    for (const n of numbers(state)) {
      const { code } = state.lines.get(n);
      const info = { n, depth, inside: open, braces, opens: false, joined: false };
      let bare = "", quote = open, line = false;
      let lowest = braces;
      for (let i = 0; i < code.length; ++i) {
        const letter = code[i], three = code.substr(i, 3), two = code.substr(i, 2);
        if (quote) {
          if (quote === "*/") { if (two === "*/") { quote = ""; ++i; } }
          else if (letter === "\\") ++i;
          else if (code.startsWith(quote, i)) { i += quote.length - 1; quote = ""; bare += "s"; }
          continue;
        }
        if (python && letter === "#") break;
        if (!python && two === "//") { line = true; break; }
        if (!python && two === "/*") { quote = "*/"; ++i; continue; }
        if (python && (three === '"""' || three === "'''")) { quote = three; bare += "s"; i += 2; continue; }
        if (letter === '"' || (letter === "'" && (python || !/[0-9a-fA-F]/.test(code[i - 1] || "")))) { quote = letter; continue; }
        if ("([".includes(letter) || (python && letter === "{")) ++depth;
        if (")]".includes(letter) || (python && letter === "}")) depth = Math.max(0, depth - 1);
        if (!python && letter === "{") ++braces;
        if (!python && letter === "}") lowest = Math.min(lowest, --braces);
        bare += letter;
      }
      // Ordinary quotes end with their line.
      open = quote.length > 1 ? quote : "";
      bare = bare.trim();
      Object.assign(info, { bare, lowest, note: line, opens: python && depth === 0 && !open && bare.endsWith(":"), joined: bare.endsWith("\\") });
      result.push(info);
    }
    return { lines: result, depth, open, braces };
  }

  // [{lines: [n...], text, ask}]. `ask` is what to request from the AI.
  function problems(state, language) {
    const list = [];
    if (!state.lines.size) return list;
    const gaps = missing(state);
    const reprint = (from, to) => `Print ${from === to ? `line ${from}` : `lines ${from} to ${to}`} again`;
    if (gaps.length) list.push({ lines: gaps, text: `${lineWord(gaps)} ${gaps.length === 1 ? "is" : "are"} missing.`, ask: `Print ${lineWord(gaps).toLowerCase()} again` });
    for (const stray of state.strays)
      if (!gaps.length || !gaps.includes(stray.after + 1))
        list.push({ lines: [stray.after], text: `After line ${stray.after} there was text without a line number, left out: ${stray.text.slice(0, 60)}`, ask: reprint(Math.max(1, stray.after - 1), stray.after + 3) });
    if (gaps.length) return list;  // the rest can only be judged with every line

    const python = language === "python";
    const { lines, depth, open, braces } = scan(state, python);
    if (python) {
      const real = lines.filter((info) => state.lines.get(info.n).code);
      const indented = real.some((info) => state.lines.get(info.n).indent > 0);
      if (!indented && real.some((info, index) => info.opens && index + 1 < real.length)) {
        list.push({ lines: real.filter((info) => info.opens).map((info) => info.n), lost: true,
          text: "The indentation is lost and this code has no line marks. Python can't be repaired safely by guessing, so ask AI Mode to print it again with marks.", ask: "" });
        return list;
      }
      const levels = [0];
      let before = null;
      for (const info of lines) {
        const { indent, code } = state.lines.get(info.n);
        if (before && (info.inside || info.depth > 0 || before.joined)) {
          // Still the same statement; its last line says whether a block follows.
          before = { ...info, n: before.n };
          continue;
        }
        if (!code || !info.bare) continue;
        const top = levels[levels.length - 1];
        if (before && before.opens) {
          if (indent > top) levels.push(indent);
          else list.push({ lines: [info.n], text: `Line ${info.n} should be indented under line ${before.n}.`, ask: reprint(before.n, info.n + 2) });
        } else if (indent > top) {
          list.push({ lines: [info.n], text: `Line ${info.n} is indented more than line ${before ? before.n : info.n}, without a reason.`, ask: reprint(Math.max(1, info.n - 2), info.n + 2) });
        }
        if (indent < top) {
          while (levels.length > 1 && levels[levels.length - 1] > indent) levels.pop();
          if (levels[levels.length - 1] !== indent)
            list.push({ lines: [info.n], text: `The indentation of line ${info.n} matches no line above it.`, ask: reprint(Math.max(1, info.n - 2), info.n + 2) });
        }
        before = info;
      }
      if (!state.more && before && before.opens)
        list.push({ lines: [before.n], text: `The code stops after line ${before.n}, where an indented part should follow.`, ask: `Continue from line ${before.n + 1}` });
    }
    if (!state.more && lines.length) {
      const last = lines[lines.length - 1].n;
      if (open) list.push({ lines: [last], text: "A text or comment is never closed.", ask: `Continue from line ${last + 1}` });
      else if (depth > 0) list.push({ lines: [last], text: "A bracket is never closed.", ask: `Continue from line ${last + 1}` });
      else if (!python && braces > 0) list.push({ lines: [last], text: `${braces} closing ${braces === 1 ? "brace is" : "braces are"} missing at the end.`, ask: `Continue from line ${last + 1}` });
      else if (!python && lines.some((info) => info.lowest < 0)) {
        const n = lines.find((info) => info.lowest < 0).n;
        list.push({ lines: [n], text: `Line ${n} closes a brace that was never opened.`, ask: reprint(Math.max(1, n - 5), n) });
      }
    }
    return list;
  }

  // C, C++, Java and the like carry their structure in braces, so lost
  // indentation can be put back.
  function indentFromBraces(state) {
    const result = copy(state);
    const labels = [];
    let single = 0, inside = "", stack = 0;
    for (const info of scan(state, false).lines) {
      const line = result.lines.get(info.n);
      const { code } = line;
      if (!code) { line.indent = 0; continue; }
      if (info.inside) { line.indent = stack * UNIT + (code.startsWith("*") ? 1 : 0); continue; }
      const closing = /^}+/.exec(info.bare);
      const depth = Math.max(0, info.braces - (closing ? closing[0].length : 0));
      labels.length = Math.min(labels.length, depth + 1);
      let level = depth;
      for (let i = 0; i <= depth; ++i) if (labels[i]) ++level;
      const isCase = /^(case\b.*:|default\s*:)/.test(info.bare);
      if (closing || isCase) { if (labels[depth] && isCase) --level; }
      if (isCase) labels[depth] = true;
      if (/^(public|private|protected)\s*:/.test(info.bare)) level = Math.max(0, level - 1);
      if (/^#/.test(code)) level = 0;
      else if (info.depth > 0 && !/^[)\]]/.test(code)) ++level;
      else if (single && !info.bare.startsWith("{")) level += single;
      line.indent = level * UNIT;
      stack = level;
      if (info.bare && !/^#/.test(code))
        single = /^(}?\s*else\s*)?(if|for|while)\b.*\)$|^(}\s*)?else$|^do$/.test(info.bare) ? single + 1 : info.depth > 0 ? single : 0;
      if (info.bare.startsWith("{")) single = 0;
    }
    result.blocks = [];
    return result;
  }
  const noIndent = (state) => state.lines.size > 2 && ![...state.lines.values()].some((line) => line.indent);

  function shift(state, chosen, levels) {
    const result = copy(state);
    for (const n of chosen) {
      const line = result.lines.get(n);
      if (line) result.lines.set(n, { ...line, indent: Math.max(0, line.indent + levels * UNIT) });
    }
    return result;
  }

  function text(state, language) {
    const gaps = new Map(ranges(missing(state)).map(([from, to]) => [from, to]));
    const top = Math.max(0, ...state.lines.keys());
    const sign = language === "python" || !language ? "#" : "//";
    const out = [];
    for (let n = 1; n <= top; ++n) {
      const line = state.lines.get(n);
      if (line) out.push(line.code ? " ".repeat(line.indent) + line.code : "");
      else if (gaps.has(n)) out.push(`${sign} MISSING: ${gaps.get(n) === n ? `line ${n}` : `lines ${n} to ${gaps.get(n)}`}`);
    }
    return out.length ? out.join("\n") + "\n" : "";
  }

  const RULES = (size) =>
    `Format for the code: put it in a code block. Start every line with its line number, a |, its indentation level, and another |. ` +
    `For example 007|2|return total is line 7, indented 2 levels. One level is 4 spaces, and level 0 is not indented. ` +
    `Number every line without gaps, including blank lines and comments. ` +
    `Write at most ${size} lines in one answer. After the code block write MORE on its own line if there is more code, or END if the code is complete. ` +
    `When I write next, continue with the next line number. Never shorten the code or replace parts with "...".`;
  const NAMES = { python: "Python", cpp: "C++" };
  const question = (wish, language, size) =>
    wish.trim() + "\n\n" + (NAMES[language] ? `Write it in ${NAMES[language]}. ` : "") + RULES(size);
  const again = (size) => "Print your last code again, complete and unchanged. " + RULES(size);

  function fixRequest(state, language, size) {
    const found = problems(state, language).filter((problem) => problem.ask);
    if (problems(state, language).some((problem) => problem.lost)) return again(size);
    if (!found.length) return "";
    return [...new Set(found.map((problem) => problem.ask))].slice(0, 4).join(". ") +
      ". Use the same format: line number | indentation level | code, in a code block, with the same line numbers as before. Write only these lines, and no MORE or END.";
  }

  return { empty, add, useBlocks, numbers, missing, problems, guessLanguage, indentFromBraces, noIndent, shift, text, question, again, fixRequest, rangeText, copy };
})();
if (typeof module !== "undefined") module.exports = Clean;
