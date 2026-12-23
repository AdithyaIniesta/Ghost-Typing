#pragma once
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// A Jupyter notebook (nbformat 4). Keys keep their original order, and anything
// that is not explicitly changed is written back as it was read.
class Notebook {
 public:
  using Json = nlohmann::ordered_json;

  static Notebook load(const std::filesystem::path& path);
  static Notebook parse(const std::string& text);

  std::size_t cell_count() const;
  std::string cell_type(std::size_t index) const;

  // The cell's source as one string with \n line endings, whether the file
  // stores it as an array of strings or as a single string.
  std::string source(std::size_t index) const;

  // Stores typed text as an array of newline-terminated strings. Code cells
  // also get their outputs cleared and their execution count reset.
  void set_typed_source(std::size_t index, const std::string& code);

  // Removes every cell that isn't listed. The order stays the same.
  void keep_only(const std::set<std::size_t>& cells);

  std::string to_text() const;

  // Writes to a temporary file first, so a crash never leaves half a notebook.
  void save(const std::filesystem::path& path) const;

  // Language named by the notebook's metadata, or "python".
  std::string language() const;

  static std::vector<std::string> split_lines(const std::string& code);

 private:
  Json document_;
};

std::string read_file(const std::filesystem::path& path);
void write_file_atomically(const std::filesystem::path& path, const std::string& content);
