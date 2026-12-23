#include "files.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;
using nlohmann::json;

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

// FNV-1a
std::string fingerprint(const std::string& text) {
  std::uint64_t hash = 14695981039346656037ull;
  for (unsigned char byte : text) {
    hash ^= byte;
    hash *= 1099511628211ull;
  }
  return std::to_string(hash) + "-" + std::to_string(text.size());
}

bool blank(const std::string& text) { return text.find_first_not_of(" \t\n\r") == std::string::npos; }

namespace {
std::size_t sequence_length(unsigned char lead) { return lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4; }
}  // namespace

std::int64_t utf16_length(const std::string& text) {
  std::int64_t units = 0;
  for (std::size_t i = 0; i < text.size();) {
    const std::size_t bytes = sequence_length(static_cast<unsigned char>(text[i]));
    units += bytes == 4 ? 2 : 1;
    i += bytes;
  }
  return units;
}

std::string beginning(const std::string& text, std::int64_t units) {
  std::size_t end = 0;
  while (end < text.size() && units > 0) {
    const std::size_t bytes = sequence_length(static_cast<unsigned char>(text[end]));
    units -= bytes == 4 ? 2 : 1;
    end += bytes;
  }
  return text.substr(0, end);
}

std::string without_trailing_space(std::string text) {
  text.erase(text.find_last_not_of(" \t\n\r") + 1);
  return text;
}

std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t newline = text.find('\n', start);
    const std::size_t end = newline == std::string::npos ? text.size() : newline + 1;
    lines.push_back(text.substr(start, end - start));
    start = end;
  }
  return lines;
}

std::string cleaned_path(std::string text) {
  if (text.size() > 1 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
  return text;
}

bool valid_file_name(const std::string& name) {
  return !name.empty() && name != "." && name != ".." && name.find_first_of("<>:\"/\\|?*") == std::string::npos;
}

fs::path free_name(const fs::path& wanted) {
  fs::path candidate = wanted;
  std::error_code error;
  for (int number = 2; fs::exists(candidate, error); ++number) {
    fs::path name = wanted.stem();
    name += "_" + std::to_string(number);
    name += wanted.extension();
    candidate = wanted.parent_path() / name;
  }
  return candidate;
}

Store::Store(fs::path folder) : folder_(std::move(folder)) {}

json Store::read(const std::string& name) const {
  try {
    json value = json::parse(read_file(folder_ / fs::u8path(name)));
    if (value.is_object()) return value;
  } catch (const std::exception&) {
    // Missing or damaged: start with nothing. The person's work isn't stored here.
  }
  return json::object();
}

void Store::write(const std::string& name, const json& value) const {
  const fs::path path = folder_ / fs::u8path(name);
  std::error_code ignored;
  fs::create_directories(path.parent_path(), ignored);
  write_file_atomically(path, value.dump(1));
}

json Store::settings() const { return read("settings.json"); }
void Store::save_settings(const json& settings) { write("settings.json", settings); }

std::string Store::setting(const char* name, const char* fallback) const {
  const json all = settings();
  return all.contains(name) && all[name].is_string() ? all[name].get<std::string>() : fallback;
}

std::vector<std::string> Store::recent() const {
  std::vector<std::string> paths;
  const json file = read("recent.json");
  if (file.contains("notebooks") && file["notebooks"].is_array())
    for (const json& entry : file["notebooks"])
      if (entry.is_string()) paths.push_back(entry.get<std::string>());
  return paths;
}

void Store::add_recent(const fs::path& input) {
  const std::string added = input.u8string();
  std::vector<std::string> paths = recent();
  paths.erase(std::remove(paths.begin(), paths.end(), added), paths.end());
  paths.insert(paths.begin(), added);
  if (paths.size() > 6) paths.resize(6);
  write("recent.json", json{{"notebooks", paths}});
}

json Store::sessions() const { return read("sessions.json"); }

json Store::session(const fs::path& output) const {
  const json all = sessions();
  const std::string key = output.u8string();
  return all.contains(key) && all[key].is_object() ? all[key] : json::object();
}

void Store::save_session(const fs::path& output, const json& record) {
  json all = sessions();
  all[output.u8string()] = record;
  write("sessions.json", all);
}
