#include "book.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include "files.hpp"

using nlohmann::json;

namespace {

constexpr std::int64_t kDropCapNeeds = 150;  // letters, so the text fills both lines beside it
constexpr std::int64_t kPartLength = 900;
constexpr const char* kSceneBreak = "* * *";

struct Letter {
  std::string bytes;
  bool italic = false, bold = false;
};

std::vector<Letter> letters_of(const std::vector<Run>& runs) {
  std::vector<Letter> letters;
  for (const Run& run : runs)
    for (std::size_t i = 0; i < run.text.size();) {
      const unsigned char lead = static_cast<unsigned char>(run.text[i]);
      const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
      std::string letter = run.text.substr(i, length);
      letters.push_back({letter == kAddedSpace ? " " : letter, run.italic, run.bold});
      i += length;
    }
  return letters;
}

bool opens_after(const std::string& previous) {
  return previous.empty() || previous == " " || previous == "\n" || previous == "(" || previous == "[" ||
         previous == "\xE2\x80\x94" || previous == "\xE2\x80\x93" || previous == "\xE2\x80\x9C" || previous == "\xE2\x80\x98";
}

// Letters to LaTeX: typographic signs become their LaTeX input, and italics
// and bold become commands with the spaces kept outside.
std::string latex_from(const std::vector<Letter>& letters) {
  std::string out, previous;
  bool italic = false, bold = false;
  std::string spaces;
  const auto close = [&] {
    if (bold) out += "}";
    if (italic) out += "}";
    italic = bold = false;
  };
  const auto quote = [&](const char* sign) {
    // `` next to ` needs a thin space to stay readable.
    if (!out.empty() && (out.back() == '`' || out.back() == '\'') && spaces.empty() && out.back() == sign[0]) out += "\\,";
    out += sign;
  };
  for (std::size_t i = 0; i < letters.size(); ++i) {
    const Letter& letter = letters[i];
    const std::string& c = letter.bytes;
    if (c == " " || c == "\n") {
      spaces += " ";
      previous = c;
      continue;
    }
    if (letter.italic != italic || letter.bold != bold) {
      close();
      out += spaces;
      spaces.clear();
      if (letter.italic) out += "\\emph{";
      if (letter.bold) out += "\\textbf{";
      italic = letter.italic;
      bold = letter.bold;
    }
    out += spaces;
    if (!spaces.empty()) spaces.clear();
    // A straight quote after a dash closes when a space or nothing follows.
    const bool closes = i + 1 == letters.size() || letters[i + 1].bytes == " ";
    if (c == "\xE2\x80\x9C") quote("``");
    else if (c == "\xE2\x80\x9D") quote("''");
    else if (c == "\"") quote(opens_after(previous) && !closes ? "``" : "''");
    else if (c == "\xE2\x80\x98") quote("`");
    else if (c == "\xE2\x80\x99") quote("'");
    else if (c == "'") quote(opens_after(previous) && !closes ? "`" : "'");
    else if (c == "\xE2\x80\x94") out += "---";
    else if (c == "\xE2\x80\x93") out += "--";
    else if (c == "\xE2\x80\xA6") out += "\\ldots{}";
    else if (c == "\xC2\xA0") out += "~";
    else if (c == "." && i + 2 < letters.size() && letters[i + 1].bytes == "." && letters[i + 2].bytes == ".") {
      out += "\\ldots{}";
      i += 2;
    } else if (c == "\\") out += "\\textbackslash{}";
    else if (c == "~") out += "\\textasciitilde{}";
    else if (c == "^") out += "\\textasciicircum{}";
    else if (c == "#" || c == "$" || c == "%" || c == "&" || c == "_" || c == "{" || c == "}") out += "\\" + c;
    else out += c;
    previous = c;
  }
  close();
  return out + spaces;
}

bool plain_letter(const std::string& c) { return c.size() == 1 && ((c[0] >= 'A' && c[0] <= 'Z') || (c[0] >= 'a' && c[0] <= 'z')); }

std::string paragraph_latex(const Block& block, std::vector<Letter> letters) {
  if (block.opening && static_cast<std::int64_t>(letters.size()) >= kDropCapNeeds && plain_letter(letters[0].bytes) &&
      !letters[0].italic && !letters[0].bold) {
    std::size_t end = 1;
    while (end < letters.size() && plain_letter(letters[end].bytes) && !letters[end].italic && !letters[end].bold) ++end;
    std::string rest;
    for (std::size_t i = 1; i < end; ++i) rest += letters[i].bytes;
    const std::string first = letters[0].bytes;
    letters.erase(letters.begin(), letters.begin() + static_cast<std::ptrdiff_t>(end));
    return "\\dropcap{" + first + "}{" + rest + "}" + latex_from(letters);
  }
  return latex_from(letters);
}

std::string block_latex(const Block& block, std::int64_t units) {
  if (block.kind == Block::Kind::scene_break) return "\\scenebreak";
  std::vector<Letter> letters = letters_of(block.runs);
  if (block.kind == Block::Kind::title) return "\\chapter{" + latex_from(letters) + "}";
  std::vector<Letter> typed;
  for (const Letter& letter : letters) {
    if (units <= 0) break;
    units -= letter.bytes.size() == 4 ? 2 : 1;
    typed.push_back(letter);
  }
  return paragraph_latex(block, std::move(typed));
}

// The longest beginning of LaTeX code that is complete: no half command and
// every brace closed.
std::string complete_beginning(std::string code) {
  const std::size_t space = code.find_last_of(" \n");
  code = space == std::string::npos ? "" : code.substr(0, space);
  std::vector<std::size_t> open;
  for (std::size_t i = 0; i < code.size(); ++i) {
    if (code[i] == '\\') ++i;
    else if (code[i] == '{') open.push_back(i);
    else if (code[i] == '}' && !open.empty()) open.pop_back();
  }
  if (open.empty()) return without_trailing_space(code);
  const std::size_t command = code.rfind('\\', open.front());
  return without_trailing_space(code.substr(0, command == std::string::npos ? open.front() : command));
}

}  // namespace

std::string escape_latex(const std::string& text) { return latex_from(letters_of({{text, false, false}})); }

std::string text_of(const Block& block, Style style) {
  if (style == Style::latex) return block_latex(block, INT64_MAX);
  if (block.kind == Block::Kind::scene_break) return kSceneBreak;
  std::string text;
  for (const Run& run : block.runs) text += run.text;
  return with_plain_spaces(text);
}

std::string with_plain_spaces(std::string text) {
  for (std::size_t at; (at = text.find(kAddedSpace)) != std::string::npos;) text.replace(at, 3, " ");
  return text;
}

namespace {
// Without the spaces that were added.
std::int64_t length_in_pdf(const Block& block) {
  std::int64_t length = utf16_length(text_of(block, Style::words));
  for (const Run& run : block.runs)
    for (std::size_t at = run.text.find(kAddedSpace); at != std::string::npos; at = run.text.find(kAddedSpace, at + 3)) --length;
  return length;
}
}  // namespace

Book Book::from_json(const json& value) {
  Book book;
  book.title = value.at("title").get<std::string>();
  book.author = value.at("author").get<std::string>();
  std::size_t chapter_entry = 0;
  for (const json& item : value.at("chapters")) {
    Chapter chapter;
    chapter.entry = chapter_entry++;
    chapter.title = item.at("title").get<std::string>();
    if (!blank(chapter.title)) chapter.blocks.push_back({Block::Kind::title, {{chapter.title, false, false}}, false});
    bool opening = true;
    long block_entry = 0;
    for (const json& entry : item.at("paragraphs")) {
      Block block;
      block.entry = block_entry++;
      if (entry.value("break", false)) {
        block.kind = Block::Kind::scene_break;
      } else {
        for (const json& run : entry.at("runs"))
          block.runs.push_back({run.at("text").get<std::string>(), run.value("italic", false), run.value("bold", false)});
        if (blank(text_of(block, Style::words))) continue;
        block.opening = std::exchange(opening, false);
      }
      chapter.blocks.push_back(std::move(block));
    }
    if (chapter.blocks.size() > (blank(chapter.title) ? 0u : 1u)) book.chapters.push_back(std::move(chapter));
  }
  if (book.chapters.empty()) throw std::runtime_error("No text was found in this PDF");
  return book;
}

std::vector<PagePart> cut_chapter(const Chapter& chapter, Style style) {
  std::vector<PagePart> parts;
  PagePart part;
  const auto finish = [&] {
    if (part.blocks.empty()) return;
    for (const Block& block : part.blocks) part.text += (part.text.empty() ? "" : "\n\n") + text_of(block, style);
    parts.push_back(std::move(part));
    part = PagePart{};
  };
  std::int64_t length = 0;
  for (const Block& block : chapter.blocks) {
    part.blocks.push_back(block);
    length += length_in_pdf(block);
    if (length >= kPartLength) {
      finish();
      length = 0;
    }
  }
  finish();
  return parts;
}

std::string latex_of(const PagePart& part, Style style, std::int64_t units) {
  if (style == Style::latex) {
    const std::string typed = beginning(part.text, units);
    return typed.size() == part.text.size() ? typed : complete_beginning(typed);
  }
  std::string latex;
  for (const Block& block : part.blocks) {
    if (units <= 0) break;
    const std::string typed = block_latex(block, units);
    units -= utf16_length(text_of(block, Style::words)) + 2;
    if (!typed.empty()) latex += (latex.empty() ? "" : "\n\n") + typed;
  }
  return without_trailing_space(latex);
}

std::string document_start(const Book& book, bool contents) {
  std::string start = R"(% !TEX program = xelatex
% Written with Ghost Novel. Compile with XeLaTeX or LuaLaTeX, twice.
\documentclass[12pt,twoside,openany]{book}

% A comfortable book page, A5.
\usepackage[paperwidth=148mm,paperheight=210mm,
            inner=20mm,outer=17mm,top=23mm,bottom=22mm,headsep=7mm]{geometry}

% EB Garamond, from the fonts folder beside this file.
\usepackage{fontspec}
\setmainfont{EBGaramond}[
  Path=fonts/, Extension=.ttf,
  UprightFont=*-Regular, ItalicFont=*-Italic,
  BoldFont=*-Bold, BoldItalicFont=*-BoldItalic,
  Ligatures={TeX,Common}, Numbers=OldStyle]

% Even spacing, and punctuation that hangs slightly into the margin.
\usepackage{microtype}
\frenchspacing
\linespread{1.08}
\setlength{\parindent}{1.4em}
\setlength{\parskip}{0pt}
\clubpenalty=10000
\widowpenalty=10000
\emergencystretch=2em

% Chapter titles stand alone, without "Chapter 1" in front.
\usepackage{titlesec}
\setcounter{secnumdepth}{-1}
\titleformat{\chapter}[display]{\centering\normalfont\LARGE}{}{0pt}{}
\titlespacing*{\chapter}{0pt}{26mm}{14mm}

% A light table of contents.
\makeatletter
\renewcommand*{\l@chapter}[2]{\addvspace{0.35em}%
  {\parindent=0pt \rightskip=2.5em \parfillskip=-2.5em \leavevmode #1\nobreak\hfill\hbox to 2.5em{\hfil #2}\par}}
\makeatother

% The book's title on left pages, the chapter on right pages.
\usepackage{fancyhdr}
\usepackage{emptypage}
\setlength{\headheight}{15pt}
\pagestyle{fancy}
\fancyhf{}
\fancyhead[CE]{\small\itshape \booktitle}
\fancyhead[CO]{\small\itshape \leftmark}
\fancyfoot[C]{\small\thepage}
\renewcommand{\headrulewidth}{0pt}
\renewcommand{\chaptermark}[1]{\markboth{#1}{}}
\fancypagestyle{plain}{\fancyhf{}\fancyfoot[C]{\small\thepage}}

% A large first letter for the opening of a chapter.
\usepackage{lettrine}
\newcommand{\dropcap}[2]{\lettrine[lines=2,loversize=0.42,lraise=-0.02,findent=0.1em,nindent=0pt]{#1}{#2}}

% Space and three stars between scenes.
\newcommand{\scenebreak}{\par\bigskip\noindent\hfil*\quad*\quad*\hfil\par\bigskip\noindent\ignorespaces}

\usepackage[hidelinks]{hyperref}
)";
  start += "\n\\newcommand{\\booktitle}{" + escape_latex(book.title) + "}\n";
  start += "\\newcommand{\\bookauthor}{" + escape_latex(book.author) + "}\n";
  start += R"(\hypersetup{pdftitle={\booktitle},pdfauthor={\bookauthor}}

\begin{document}
\frontmatter
\begin{titlepage}
  \centering
  \vspace*{40mm}
  {\Huge\booktitle\par}
  \vspace{12mm}
  {\Large\itshape\bookauthor\par}
\end{titlepage}
)";
  if (contents) start += "\\tableofcontents\n";
  start += "\\mainmatter\n";
  return start;
}

std::string document_end() { return "\n\\end{document}\n"; }
