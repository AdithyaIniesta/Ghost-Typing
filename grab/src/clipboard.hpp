#pragma once
#include <cstdint>
#include <string>

struct Copied {
  std::int64_t number = 0;  // goes up with every copy
  std::string html;         // the formatted version browsers add
  std::string text;
};

// Reads the contents only if something was copied after `after`.
// With after = -1 it returns only the number.
Copied read_clipboard(std::int64_t after);
void write_clipboard(const std::string& text);
