#include "changes.hpp"

#include <algorithm>

#include "files.hpp"
#include "line_diff.hpp"

Changes find_changes(const std::vector<CellState>& before, const std::vector<CellState>& after) {
  Changes changes;
  std::vector<bool> used_before(before.size()), used_after(after.size());
  std::vector<std::pair<std::size_t, std::size_t>> pairs;
  const auto pair_up = [&](std::size_t b, std::size_t a) {
    used_before[b] = used_after[a] = true;
    pairs.emplace_back(b, a);
    (before[b].text == after[a].text ? changes.same : changes.edited).emplace_back(b, a);
  };

  // 1. Cells that are exactly the same, in the same order.
  std::vector<std::string> before_keys, after_keys;
  for (const CellState& cell : before) before_keys.push_back(cell.type + "\n" + cell.text);
  for (const CellState& cell : after) after_keys.push_back(cell.type + "\n" + cell.text);
  for (const auto& match : unchanged_items(before_keys, after_keys)) pair_up(match.first, match.second);

  // 2. The same cell somewhere else: it was moved.
  for (std::size_t b = 0; b < before.size(); ++b)
    for (std::size_t a = 0; a < after.size() && !used_before[b]; ++a)
      if (!used_after[a] && before_keys[b] == after_keys[a]) pair_up(b, a);

  // 3. Jupyter's own cell id survives edits.
  for (std::size_t b = 0; b < before.size(); ++b)
    for (std::size_t a = 0; a < after.size() && !used_before[b]; ++a)
      if (!used_after[a] && !before[b].id.empty() && before[b].id == after[a].id && before[b].type == after[a].type)
        pair_up(b, a);

  // A half-typed cell that is the beginning of a longer one.
  for (std::size_t b = 0; b < before.size(); ++b)
    for (std::size_t a = 0; a < after.size() && !used_before[b]; ++a)
      if (!used_after[a] && before[b].text.size() > 2 && before[b].type == after[a].type &&
          after[a].text.rfind(before[b].text, 0) == 0)
        pair_up(b, a);

  // 4. Older notebooks have no ids: pair the most similar cells first.
  struct Candidate { double score; std::size_t b, a; };
  std::vector<Candidate> candidates;
  for (std::size_t b = 0; b < before.size(); ++b)
    for (std::size_t a = 0; a < after.size(); ++a) {
      if (used_before[b] || used_after[a] || before[b].type != after[a].type) continue;
      const double score = similarity(before[b].text, after[a].text);
      if (score >= 0.5) candidates.push_back({score, b, a});
    }
  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const Candidate& x, const Candidate& y) { return x.score > y.score; });
  for (const Candidate& candidate : candidates)
    if (!used_before[candidate.b] && !used_after[candidate.a]) pair_up(candidate.b, candidate.a);

  for (std::size_t b = 0; b < before.size(); ++b)
    if (!used_before[b]) changes.deleted.push_back(b);
  for (std::size_t a = 0; a < after.size(); ++a)
    if (!used_after[a]) changes.added.push_back(a);

  // Moved = pairs outside the longest run that kept its order.
  std::sort(pairs.begin(), pairs.end());
  std::vector<std::size_t> longest;
  for (const auto& pair : pairs) {
    const auto place = std::lower_bound(longest.begin(), longest.end(), pair.second);
    if (place == longest.end()) longest.push_back(pair.second);
    else *place = pair.second;
  }
  changes.moved = pairs.size() - longest.size();
  return changes;
}

void carry_over(const CellState& before, CellState& after, bool whole) {
  after.status = before.status;
  after.position = 0;
  after.given.clear();
  if (before.text == after.text) {
    after.position = before.position;
    after.given = before.given;
    return;
  }
  if (!before.started()) return;
  after.status = Status::pending;
  if (whole && before.status == Status::typed) return;

  const auto was_typed = [&before](std::int64_t start, std::int64_t end) {
    if (before.status == Status::typed || end <= before.position) return true;
    return std::any_of(before.given.begin(), before.given.end(),
                       [&](const Range& range) { return range.first <= start && end <= range.second; });
  };
  // A last line without a line break is still the same line.
  const auto lines_of = [](const std::string& text) {
    std::vector<std::string> lines = split_lines(text);
    for (std::string& line : lines) line = without_trailing_space(line);
    return lines;
  };
  const auto starts_of = [](const std::string& text) {
    std::vector<std::int64_t> starts{0};
    for (const std::string& line : split_lines(text)) starts.push_back(starts.back() + utf16_length(line));
    return starts;
  };
  const std::vector<std::int64_t> old_starts = starts_of(before.text), new_starts = starts_of(after.text);
  const std::vector<std::string> new_lines = lines_of(after.text);
  std::vector<bool> given(new_lines.size());
  for (const auto& match : unchanged_items(lines_of(before.text), new_lines))
    given[match.second] = was_typed(old_starts[match.first], old_starts[match.first + 1]);

  bool anything_left = false;
  for (std::size_t line = 0; line < new_lines.size(); ++line) {
    if (!given[line]) {
      anything_left = anything_left || !blank(new_lines[line]);
      continue;
    }
    if (!after.given.empty() && after.given.back().second == new_starts[line]) after.given.back().second = new_starts[line + 1];
    else after.given.emplace_back(new_starts[line], new_starts[line + 1]);
  }
  // Only lines were removed: there is nothing new to type.
  if (!anything_left) {
    after.status = Status::typed;
    after.given.clear();
  }
}

std::string typed_text(const CellState& cell) {
  if (cell.status == Status::typed) return cell.text;
  std::string text = beginning(cell.text, cell.position);
  std::size_t done = text.size();
  for (const Range& range : cell.given) {
    const std::size_t start = std::max(done, beginning(cell.text, range.first).size());
    const std::size_t end = beginning(cell.text, range.second).size();
    if (end <= start) continue;
    if (!text.empty() && text.back() != '\n' && start > done) text += '\n';
    text += cell.text.substr(start, end - start);
    done = end;
  }
  return without_trailing_space(text);
}
