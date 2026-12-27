"use strict";

/* A click on a word shows what it means. Typing on closes the card again. */

const dictionary = (() => {
  const card = document.createElement("aside");
  card.id = "meaning";
  card.hidden = true;
  card.setAttribute("aria-live", "polite");
  document.body.append(card);
  let asked = 0;

  function close() {
    asked += 1;
    card.hidden = true;
  }

  const element = (name, className, text) => {
    const made = document.createElement(name);
    if (className) made.className = className;
    if (text) made.textContent = text;
    return made;
  };

  function fill({ word, entries }) {
    card.replaceChildren();
    if (!entries.length) {
      card.append(element("h2", "", word), element("p", "nothing", "This word isn't in the dictionary. It may be a name or a word from another language."));
      return;
    }
    for (const entry of entries.slice(0, 3)) {
      card.append(element("h2", "", entry.word));
      for (const [kind, meanings] of entry.kinds) {
        if (kind) card.append(element("h3", "", kind));
        const list = element(meanings.length > 1 ? "ol" : "ul");
        for (const [text, example] of meanings) {
          const item = element("li", "", text);
          if (example) item.append(element("q", "", example));
          list.append(item);
        }
        card.append(list);
      }
      if (entry.old) card.append(element("p", "source", "From Webster's dictionary of 1913"));
    }
  }

  /** Under the word, or above it if there is more room. */
  function place(box) {
    card.hidden = false;
    card.scrollTop = 0;
    const gap = 8;
    const below = innerHeight - box.bottom - gap * 2;
    const above = box.top - gap * 2;
    const under = below >= Math.min(card.scrollHeight, 260) || below >= above;
    card.style.maxHeight = `${Math.max(120, Math.min(420, under ? below : above))}px`;
    card.style.left = `${Math.max(gap, Math.min(box.left, innerWidth - card.offsetWidth - gap))}px`;
    card.style.top = `${under ? box.bottom + gap : box.top - gap - card.offsetHeight}px`;
  }

  async function show(word, box) {
    asked += 1;
    const mine = asked;
    let found;
    try {
      found = await call("meaning", { word });
    } catch (error) {
      found = null;
      card.replaceChildren(element("p", "nothing", error.message));
    }
    if (mine !== asked) return;
    if (found) fill(found);
    place(box);
  }

  // Words in the text that is typed.
  $("code").addEventListener("click", (event) => {
    const at = current && event.target.closest(".c") ? current.spans.indexOf(event.target.closest(".c")) : -1;
    const { text } = current || {};
    const isPart = (i) => /[\p{L}\p{M}\p{N}'\u2019-]/u.test(text[i] || "") && !(text[i] === "-" && (text[i - 1] === "-" || text[i + 1] === "-"));
    if (at < 0 || !isPart(at)) { close(); return; }
    let first = at;
    let last = at;
    while (first > 0 && isPart(first - 1)) first -= 1;
    while (isPart(last + 1)) last += 1;
    const start = current.spans[first].getBoundingClientRect();
    const end = current.spans[last].getBoundingClientRect();
    const oneLine = start.top === end.top;
    show(text.slice(first, last + 1), { left: oneLine ? start.left : event.clientX, right: end.right, top: start.top, bottom: end.bottom });
  });
  document.addEventListener("mousedown", (event) => { if (!card.contains(event.target)) close(); });
  card.addEventListener("mousedown", (event) => event.preventDefault()); // the keyboard stays on the text
  document.addEventListener("keydown", (event) => { if (event.key === "Escape") close(); });
  $("scroll").addEventListener("scroll", close);
  $("original").addEventListener("scroll", close);
  addEventListener("resize", close);

  return { show, close };
})();
