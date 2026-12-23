#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "project.hpp"

// A stretch of text, in UTF-16 units: [first, second)
using Range = std::pair<std::int64_t, std::int64_t>;

// One markdown or code cell, with how far it has been typed.
struct CellState {
  std::size_t index = 0;  // place in its notebook
  std::string type;
  std::string id;
  std::string text;
  Status status = Status::pending;
  std::int64_t position = 0;
  std::vector<Range> given;  // unchanged lines of an edited cell, already typed

  bool started() const { return status == Status::typed || position > 0 || !given.empty(); }
};

// How the original notebook changed since it was last typed.
struct Changes {
  std::vector<std::pair<std::size_t, std::size_t>> same;    // positions in before, after
  std::vector<std::pair<std::size_t, std::size_t>> edited;
  std::vector<std::size_t> added;
  std::vector<std::size_t> deleted;
  std::size_t moved = 0;
};

Changes find_changes(const std::vector<CellState>& before, const std::vector<CellState>& after);

// Carries typing over to the edited text: lines that were typed and didn't
// change are given. With `whole` a finished cell starts again from nothing.
void carry_over(const CellState& before, CellState& after, bool whole);

// The text that counts as typed: everything up to the position, and given lines.
std::string typed_text(const CellState& cell);
