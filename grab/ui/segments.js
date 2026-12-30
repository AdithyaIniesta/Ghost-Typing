"use strict";
// Splits a page, or HTML from the clipboard, into text and code in reading
// order: [{code: true, text: "..."}]. Ghost Grab also runs this file inside
// the AI Mode page (live = true), where real layout and styles are known.
function pageSegments(root, live) {
  const BLOCK = /^(P|DIV|LI|UL|OL|DL|DT|DD|TR|TABLE|H[1-6]|SECTION|ARTICLE|PRE|BLOCKQUOTE|HR|HEADER|FOOTER|MAIN|ASIDE|FORM)$/;
  const SKIP = /^(SCRIPT|STYLE|NOSCRIPT|TEMPLATE|BUTTON|SVG|TEXTAREA|INPUT|SELECT|HEAD|TITLE)$/;
  const segments = [];

  const styleOf = (element) => (live ? getComputedStyle(element) : element.style) || {};
  const skipped = (element, style) =>
    SKIP.test(element.tagName.toUpperCase()) || style.display === "none" || style.visibility === "hidden" ||
    // Line-number columns and "Copy" labels can't be selected.
    style.userSelect === "none" || style.webkitUserSelect === "none";
  const isBlock = (element, style) =>
    style.display ? /^(block|flex|grid|table|table-row|list-item)$/.test(style.display) : BLOCK.test(element.tagName);
  const isCode = (element, style) =>
    element.tagName === "PRE" ||
    (/^(pre|pre-wrap|break-spaces)$/.test(style.whiteSpace || "") && /mono|consolas|courier|menlo/i.test(style.fontFamily || ""));

  function add(code, text, block) {
    let last = segments[segments.length - 1];
    if (!last || last.code !== code) segments.push((last = { code, text: "" }));
    if (block && last.text && !last.text.endsWith("\n")) last.text += "\n";
    last.text += text;
  }

  function codeText(element) {
    let text = "";
    const newline = () => { if (text && !text.endsWith("\n")) text += "\n"; };
    (function walk(node) {
      for (const child of node.childNodes) {
        if (child.nodeType === 3) text += child.data;
        else if (child.nodeType === 1) {
          if (child.tagName === "BR") { text += "\n"; continue; }
          const style = styleOf(child);
          if (skipped(child, style)) continue;
          const block = isBlock(child, style);
          if (block) newline();
          walk(child);
          if (block) newline();
        }
      }
    })(element);
    return text;
  }

  (function walk(node) {
    for (const child of node.childNodes) {
      if (child.nodeType === 3) {
        const text = child.data.replace(/[ \t\r\n]+/g, " ");
        const last = segments[segments.length - 1];
        if (text !== " " || (last && !last.code && !/\s$/.test(last.text))) add(false, text, false);
      } else if (child.nodeType === 1) {
        if (child.tagName === "BR") { add(false, "\n", false); continue; }
        const style = styleOf(child);
        if (skipped(child, style)) continue;
        const block = isBlock(child, style);
        if (isCode(child, style)) {
          // Two code boxes must not run together; pieces of one line may.
          if (child.tagName === "PRE") segments.push({ code: true, text: codeText(child) });
          else add(true, codeText(child), block);
          continue;
        }
        if (block) add(false, "", true);
        let inside = child.shadowRoot || child;
        if (child.tagName === "IFRAME") {
          try { inside = child.contentDocument.body || child; } catch { inside = child; }
        }
        walk(inside);
        if (block) add(false, "", true);
      }
    }
  })(root);
  return segments.filter((segment) => segment.text.trim());
}
if (typeof module !== "undefined") module.exports = { pageSegments };
