#pragma once
#include <string>
#include <vector>

// A text file taken apart for typing: UTF-8 with \n line ends, plus what is
// needed to write it back the way it was.
struct SourceFile {
  std::string text;
  bool byte_order_mark = false;
  bool windows_lines = false;  // \r\n
  bool latin1 = false;         // an older 8-bit file

  static SourceFile decode(const std::string& bytes);
  std::string encode(const std::string& text) const;
};

bool looks_like_text(const std::string& bytes);

// Cuts code into parts of about a screen, between functions where possible.
// Joined together, the parts are the text again.
std::vector<std::string> cut_into_parts(const std::string& text);
