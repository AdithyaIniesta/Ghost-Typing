#include "notebook.hpp"

#include <stdexcept>
#include <system_error>

#include "files.hpp"

namespace fs = std::filesystem;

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

std::string Notebook::cell_id(std::size_t index) const {
  const Json& cell = document_["cells"].at(index);
  return cell.contains("id") && cell["id"].is_string() ? cell["id"].get<std::string>() : "";
}

Notebook::Json Notebook::typed_cell(std::size_t index, const std::string& text) const {
  Json cell = document_["cells"].at(index);
  cell["source"] = split_lines(text);
  if (cell_type(index) == "code") {  // other cells must not have these fields
    cell["outputs"] = Json::array();
    cell["execution_count"] = nullptr;
  }
  return cell;
}

Notebook::Json Notebook::new_cell(const std::string& type, const std::string& text, const std::string& id) const {
  Json cell{{"cell_type", type}};
  const bool has_ids = document_.value("nbformat_minor", 0) >= 5;
  if (has_ids && !id.empty()) cell["id"] = id;
  cell["metadata"] = Json::object();
  if (type == "code") {
    cell["execution_count"] = nullptr;
    cell["outputs"] = Json::array();
  }
  cell["source"] = split_lines(text);
  return cell;
}

Notebook Notebook::with_cells(std::vector<Json> cells) const {
  Notebook copy = *this;
  copy.document_["cells"] = std::move(cells);
  return copy;
}

nlohmann::json Notebook::note(const char* key) const {
  if (!document_.contains("metadata") || !document_["metadata"].is_object() || !document_["metadata"].contains(key)) return nullptr;
  return nlohmann::json::parse(document_["metadata"][key].dump());
}

void Notebook::set_note(const char* key, const nlohmann::json& value) {
  if (!document_.contains("metadata") || !document_["metadata"].is_object()) document_["metadata"] = Json::object();
  document_["metadata"][key] = Json::parse(value.dump());
}

const Notebook::Json& Notebook::cell(std::size_t index) const { return document_["cells"].at(index); }

bool Notebook::same_cells(const Notebook& other) const {
  if (cell_count() != other.cell_count()) return false;
  for (std::size_t i = 0; i < cell_count(); ++i)
    if (cell_type(i) != other.cell_type(i) || source(i) != other.source(i)) return false;
  return true;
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
