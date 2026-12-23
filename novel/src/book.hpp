#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// The text of a novel as it was found in the PDF.
struct Run {
  std::string text;
  bool italic = false;
  bool bold = false;
};

struct Block {
  enum class Kind { title, paragraph, scene_break };
  Kind kind = Kind::paragraph;
  std::vector<Run> runs;
  bool opening = false;  // the first paragraph of a chapter
};

struct Chapter {
  std::string title;  // may be empty
  std::vector<Block> blocks;
};

struct Book {
  std::string title;
  std::string author;
  std::vector<Chapter> chapters;

  static Book from_json(const nlohmann::json& value);
};

// What the person types: the words, or the LaTeX code itself.
enum class Style { words, latex };

std::string text_of(const Block& block, Style style);

// About a page of blocks. `text` is what is typed.
struct PagePart {
  std::vector<Block> blocks;
  std::string text;
};
std::vector<PagePart> cut_chapter(const Chapter& chapter, Style style);

// LaTeX for the first `units` UTF-16 units typed of a part.
std::string latex_of(const PagePart& part, Style style, std::int64_t units);

std::string escape_latex(const std::string& text);
std::string document_start(const Book& book, bool contents);
std::string document_end();
