#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Files and text helpers shared by the three programs.

std::string read_file(const std::filesystem::path& path);

// Writes to a temporary file first, so a crash never leaves half a file.
void write_file_atomically(const std::filesystem::path& path, const std::string& content);

// Only used to notice that a file changed between sessions.
std::string fingerprint(const std::string& text);

bool blank(const std::string& text);

// The interface counts text in UTF-16 units; the files are UTF-8.
std::int64_t utf16_length(const std::string& text);
std::string beginning(const std::string& text, std::int64_t units);

// Cuts line breaks and indentation at the end of a half-typed text: they were
// filled in ahead of the typing.
std::string without_trailing_space(std::string text);

std::vector<std::string> split_lines(const std::string& text);  // keeps each \n

std::string cleaned_path(std::string text);  // removes the quotes "Copy as path" adds
bool valid_file_name(const std::string& name);

// "name.ext", or "name_2.ext", "name_3.ext"... if that is taken.
std::filesystem::path free_name(const std::filesystem::path& wanted);

// Settings, recent files and progress, kept outside the person's own files.
class Store {
 public:
  explicit Store(std::filesystem::path folder);

  nlohmann::json read(const std::string& name) const;  // {} if missing or damaged
  void write(const std::string& name, const nlohmann::json& value) const;

  nlohmann::json settings() const;
  std::string setting(const char* name, const char* fallback) const;
  void save_settings(const nlohmann::json& settings);

  std::vector<std::string> recent() const;
  void add_recent(const std::filesystem::path& input);

  nlohmann::json sessions() const;  // progress records, by output path
  nlohmann::json session(const std::filesystem::path& output) const;
  void save_session(const std::filesystem::path& output, const nlohmann::json& record);

  const std::filesystem::path& folder() const { return folder_; }

 private:
  std::filesystem::path folder_;
};
