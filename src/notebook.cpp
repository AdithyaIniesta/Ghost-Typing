#include "notebook.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;

std::string read_file(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("Can't open " + path.u8string());
  return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void write_file_atomically(const fs::path& path, const std::string& content) {
  fs::path temporary = path;
  temporary += ".ghost-tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("Can't write in " + path.parent_path().u8string());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.flush();
    if (!file) {
      file.close();
      std::error_code ignored;
      fs::remove(temporary, ignored);
      throw std::runtime_error("Couldn't finish writing " + path.u8string() + ". Is the disk full?");
    }
  }
  std::error_code error;
  fs::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    fs::remove(temporary, ignored);
    throw std::runtime_error("Couldn't replace " + path.u8string() +
                             ". Close it in other programs, then try again.");
  }
}

Notebook Notebook::load(const fs::path& path) {
  std::error_code error;
  if (!fs::exists(path, error)) throw std::runtime_error("There is no file at " + path.u8string());
  if (fs::is_directory(path, error)) throw std::runtime_error(path.u8string() + " is a folder, not a notebook");
  return parse(read_file(path));
}

Notebook Notebook::parse(const std::string& text) {
  Notebook notebook;
  try {
    notebook.document_ = Json::parse(text);
  } catch (const Json::parse_error&) {
    throw std::runtime_error("This file isn't a valid notebook: its JSON can't be read");
  }
  const Json& document = notebook.document_;
  if (!document.is_object()) throw std::runtime_error("This file isn't a Jupyter notebook");
  if (document.contains("worksheets"))
    throw std::runtime_error("This notebook uses the old version 3 format. Open and save it in Jupyter once, then try again");
  if (!document.contains("cells") || !document["cells"].is_array())
    throw std::runtime_error("This file isn't a Jupyter notebook: it has no cells");

  for (const Json& cell : document["cells"]) {
    if (!cell.is_object() || !cell.contains("cell_type") || !cell["cell_type"].is_string())
      throw std::runtime_error("This notebook has a damaged cell without a type");
    if (!cell.contains("source")) continue;
    const Json& source = cell["source"];
    bool valid = source.is_string() || source.is_array();
    if (source.is_array())
      for (const Json& line : source) valid = valid && line.is_string();
    if (!valid) throw std::runtime_error("This notebook has a cell whose source isn't text");
  }
  return notebook;
}

std::size_t Notebook::cell_count() const { return document_["cells"].size(); }

std::string Notebook::cell_type(std::size_t index) const {
  return document_["cells"].at(index)["cell_type"].get<std::string>();
}

std::string Notebook::source(std::size_t index) const {
  const Json& cell = document_["cells"].at(index);
  if (!cell.contains("source")) return "";
  std::string raw;
  if (cell["source"].is_string()) {
    raw = cell["source"].get<std::string>();
  } else {
    for (const Json& line : cell["source"]) raw += line.get<std::string>();
  }
  std::string normalised;
  normalised.reserve(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] == '\r') {
      if (i + 1 < raw.size() && raw[i + 1] == '\n') continue;
      normalised += '\n';
    } else {
      normalised += raw[i];
    }
  }
  return normalised;
}

std::vector<std::string> Notebook::split_lines(const std::string& code) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start < code.size()) {
    const std::size_t newline = code.find('\n', start);
    if (newline == std::string::npos) {
      lines.push_back(code.substr(start));
      break;
    }
    lines.push_back(code.substr(start, newline - start + 1));
    start = newline + 1;
  }
  return lines;
}

void Notebook::set_typed_source(std::size_t index, const std::string& code) {
  Json& cell = document_["cells"].at(index);
  cell["source"] = split_lines(code);
  if (cell_type(index) != "code") return;  // other cells must not have these fields
  cell["outputs"] = Json::array();
  cell["execution_count"] = nullptr;
}

void Notebook::keep_only(const std::set<std::size_t>& cells) {
  Json kept = Json::array();
  for (std::size_t index : cells) kept.push_back(document_["cells"].at(index));
  document_["cells"] = std::move(kept);
}

std::string Notebook::to_text() const {
  // Same layout Jupyter writes: one-space indent, UTF-8 text, final newline.
  return document_.dump(1) + "\n";
}

void Notebook::save(const fs::path& path) const { write_file_atomically(path, to_text()); }

std::string Notebook::language() const {
  const auto text_at = [this](const char* group, const char* key) -> std::string {
    if (!document_.contains("metadata") || !document_["metadata"].is_object()) return "";
    const Json& metadata = document_["metadata"];
    if (!metadata.contains(group) || !metadata[group].is_object()) return "";
    const Json& section = metadata[group];
    return section.contains(key) && section[key].is_string() ? section[key].get<std::string>() : "";
  };
  std::string name = text_at("language_info", "name");
  if (name.empty()) name = text_at("kernelspec", "language");
  return name.empty() ? "python" : name;
}
