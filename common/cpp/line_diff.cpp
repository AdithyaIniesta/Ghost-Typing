#include "line_diff.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>

// Longest common subsequence. Equal beginnings and ends are cut off first, so
// the table stays small for ordinary edits.
std::vector<std::pair<std::size_t, std::size_t>> unchanged_items(const std::vector<std::string>& before,
                                                                 const std::vector<std::string>& after) {
  std::vector<std::pair<std::size_t, std::size_t>> pairs;
  std::size_t start = 0;
  while (start < before.size() && start < after.size() && before[start] == after[start]) {
    pairs.emplace_back(start, start);
    ++start;
  }
  std::size_t tail = 0;
  while (tail < before.size() - start && tail < after.size() - start &&
         before[before.size() - 1 - tail] == after[after.size() - 1 - tail])
    ++tail;

  const std::size_t rows = before.size() - start - tail;
  const std::size_t columns = after.size() - start - tail;
  if (rows > 0 && columns > 0 && rows * columns <= 25'000'000) {
    std::vector<std::uint32_t> length((rows + 1) * (columns + 1), 0);
    const auto at = [&](std::size_t row, std::size_t column) -> std::uint32_t& {
      return length[row * (columns + 1) + column];
    };
    for (std::size_t row = rows; row-- > 0;)
      for (std::size_t column = columns; column-- > 0;)
        at(row, column) = before[start + row] == after[start + column]
                              ? at(row + 1, column + 1) + 1
                              : std::max(at(row + 1, column), at(row, column + 1));
    for (std::size_t row = 0, column = 0; row < rows && column < columns;) {
      if (before[start + row] == after[start + column]) pairs.emplace_back(start + row++, start + column++);
      else if (at(row + 1, column) >= at(row, column + 1)) ++row;
      else ++column;
    }
  }
  for (std::size_t i = tail; i > 0; --i) pairs.emplace_back(before.size() - i, after.size() - i);
  return pairs;
}

// Dice coefficient over pairs of neighbouring characters, ignoring spaces.
double similarity(const std::string& first, const std::string& second) {
  const auto count = [](const std::string& text) {
    std::unordered_map<std::uint32_t, int> pairs;
    unsigned char previous = 0;
    for (unsigned char letter : text) {
      if (letter == ' ' || letter == '\t' || letter == '\n') continue;
      if (previous) ++pairs[static_cast<std::uint32_t>(previous) << 8 | letter];
      previous = letter;
    }
    return pairs;
  };
  const auto a = count(first), b = count(second);
  int total = 0, shared = 0;
  for (const auto& entry : a) total += entry.second;
  for (const auto& entry : b) {
    total += entry.second;
    const auto match = a.find(entry.first);
    if (match != a.end()) shared += std::min(entry.second, match->second);
  }
  return total == 0 ? (first == second ? 1.0 : 0.0) : 2.0 * shared / total;
}
