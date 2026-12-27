#pragma once
#include <filesystem>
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
  std::string cell_id(std::size_t index) const;  // empty in older notebooks
  const Json& cell(std::size_t index) const;

  // The cell's source as one string with \n line endings, whether the file
  // stores it as an array of strings or as a single string.
  std::string source(std::size_t index) const;

  // The cell with other text, stored as an array of newline-terminated strings.
  // Code cells also get their outputs cleared and execution count reset.
  Json typed_cell(std::size_t index, const std::string& text) const;
  Json new_cell(const std::string& type, const std::string& text, const std::string& id) const;

  // This notebook with other cells; metadata and format stay.
  Notebook with_cells(std::vector<Json> cells) const;

  // A program's own note in the notebook's metadata. Jupyter keeps it. Null if missing.
  nlohmann::json note(const char* key) const;
  void set_note(const char* key, const nlohmann::json& value);

  bool same_cells(const Notebook& other) const;  // same kinds and texts in the same order

  std::string to_text() const;
  void save(const std::filesystem::path& path) const;

  // Language named by the notebook's metadata, or "python".
  std::string language() const;

 private:
  Json document_;
};
