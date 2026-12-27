#include "dictionary.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "platform.hpp"

using nlohmann::json;

namespace {

// The lines of the file are sorted, so a word is found by halving.
class Words {
 public:
  Words() : file_(platform::program_folder() / "dictionary" / "words.txt", std::ios::binary) {
    if (!file_) throw std::runtime_error("The dictionary is missing. Run install.bat again");
    file_.seekg(0, std::ios::end);
    size_ = static_cast<long long>(file_.tellg());
  }

  json find(const std::string& word) {
    long long low = 0, high = size_;  // the line starts in [low, high)
    std::string line;
    while (low < high) {
      const long long middle = low + (high - low) / 2;
      long long start = middle;
      file_.clear();
      file_.seekg(middle == 0 ? 0 : middle - 1);
      if (middle > 0) {  // go to the beginning of the next line
        std::getline(file_, line);
        start = static_cast<long long>(file_.tellg());
      }
      if (start < 0 || start >= high || !std::getline(file_, line)) {
        high = middle;
        continue;
      }
      const std::string found = line.substr(0, line.find('\t'));
      if (found == word) return json::parse(line.substr(line.find('\t') + 1));
      if (found < word) low = start + static_cast<long long>(line.size()) + 1;
      else high = middle;
    }
    return nullptr;
  }

 private:
  std::ifstream file_;
  long long size_ = 0;
};

bool ends(const std::string& word, const std::string& ending) {
  return word.size() > ending.size() + 1 && word.compare(word.size() - ending.size(), ending.size(), ending) == 0;
}

// What a form may come from: plurals, -ed, -ing, -er and -est, most likely first.
std::vector<std::string> bases_of(const std::string& word) {
  std::vector<std::string> bases;
  const auto cut = [&](const std::string& ending, const std::string& instead) {
    if (ends(word, ending)) bases.push_back(word.substr(0, word.size() - ending.size()) + instead);
  };
  cut("'s", "");
  cut("s'", "s");
  cut("'", "");
  cut("ies", "y");
  cut("ied", "y");
  cut("ier", "y");
  cut("iest", "y");
  cut("ily", "y");
  for (const char* ending : {"ed", "ing", "er", "est"}) {
    const std::string tail = ending;
    if (!ends(word, tail)) continue;
    const std::string stem = word.substr(0, word.size() - tail.size());
    if (stem.size() > 2 && stem[stem.size() - 1] == stem[stem.size() - 2]) bases.push_back(stem.substr(0, stem.size() - 1));
    bases.push_back(stem + "e");
    bases.push_back(stem);
  }
  cut("s", "");
  cut("es", "");
  cut("men", "man");
  cut("ly", "");
  cut("ness", "");
  return bases;
}

// Short forms whose parts are looked up instead.
std::vector<std::string> parts_of(const std::string& word) {
  if (word == "won't") return {"will", "not"};
  if (word == "shan't") return {"shall", "not"};
  if (word == "can't") return {"can", "not"};
  if (ends(word, "n't")) return {word.substr(0, word.size() - 3), "not"};
  if (ends(word, "'ll")) return {word.substr(0, word.size() - 3), "will"};
  if (ends(word, "'ve")) return {word.substr(0, word.size() - 3), "have"};
  if (ends(word, "'re")) return {word.substr(0, word.size() - 3), "be"};
  if (ends(word, "'d")) return {word.substr(0, word.size() - 2), "would"};
  if (word == "i'm") return {"i", "be"};
  return {};
}

// Lower case, straight apostrophes, no signs around it.
std::string plain(std::string word) {
  for (const char* sign : {"\xE2\x80\x99", "\xE2\x80\x98"})
    for (std::size_t at; (at = word.find(sign)) != std::string::npos;) word.replace(at, 3, "'");
  std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : char(c); });
  const auto sign = [](char c) { return c == '\'' || c == '-'; };
  while (!word.empty() && sign(word.back())) word.pop_back();
  while (!word.empty() && sign(word.front())) word.erase(word.begin());
  return word;
}

}  // namespace

json meaning_of(const std::string& text) {
  const std::string word = plain(text.substr(0, 80));
  json entries = json::array();
  if (word.empty()) return json{{"word", text}, {"entries", entries}};
  Words words;
  // Adds a word with its meanings. False if it isn't there.
  const auto add = [&](const std::string& name) {
    const json found = words.find(name);
    if (found.is_null()) return false;
    for (const json& entry : entries)
      if (entry["word"] == name) return true;
    if (found.contains("m")) entries.push_back({{"word", name}, {"kinds", found["m"]}, {"old", found.contains("old")}});
    if (found.contains("b"))
      for (const json& base : found["b"]) {
        const std::string other = base.get<std::string>();
        const json from = words.find(other);
        if (from.is_object() && from.contains("m")) entries.push_back({{"word", other}, {"kinds", from["m"]}, {"old", from.contains("old")}});
      }
    return true;
  };
  // "aides" is the plural of "aide", not the Greek god Aides; "persuaded" is
  // "persuade" before it is an entry of 1913.
  const bool capital = !text.empty() && text[0] >= 'A' && text[0] <= 'Z';
  const json exact = words.find(word);
  const bool doubtful = exact.is_object() && !exact.contains("b") && ((exact.contains("name") && !capital) || exact.contains("old"));
  bool found = false;
  if (doubtful)
    for (const std::string& base : bases_of(word)) {
      const json from = words.find(base);
      if (from.is_object() && from.contains("m") && !from.contains("old") && !from.contains("name")) { found = add(base); break; }
    }
  if (!found) found = add(word);
  if (!found)
    for (const std::string& part : parts_of(word)) found = add(part) || found;
  if (!found)
    for (const std::string& base : bases_of(word))
      if (add(base)) { found = true; break; }
  // money-lending: both halves
  if (!found && word.find('-') != std::string::npos) {
    std::size_t start = 0;
    while (start <= word.size()) {
      const std::size_t dash = std::min(word.find('-', start), word.size());
      const std::string part = word.substr(start, dash - start);
      if (part.size() > 1 && !add(part))
        for (const std::string& base : bases_of(part))
          if (add(base)) break;
      start = dash + 1;
    }
  }
  return json{{"word", word}, {"entries", entries}};
}
