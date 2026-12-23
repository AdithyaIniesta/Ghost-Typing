#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "notebook.hpp"

// Small settings and progress files kept outside the notebooks.
class Store {
 public:
  explicit Store(std::filesystem::path folder);

  nlohmann::json settings() const;
  void save_settings(const nlohmann::json& settings);

  std::vector<std::string> recent() const;
  void add_recent(const std::filesystem::path& input);

  nlohmann::json session(const std::filesystem::path& output) const;
  void save_session(const std::filesystem::path& output, const nlohmann::json& record);

 private:
  nlohmann::json read(const char* name) const;
  void write(const char* name, const nlohmann::json& value) const;
  std::filesystem::path folder_;
};

struct Totals {
  std::int64_t keys = 0;
  std::int64_t errors = 0;
  std::int64_t characters = 0;
  std::int64_t milliseconds = 0;
};

// One run through one notebook. The output is rebuilt from the original plus
// the list of typed cells, so it always matches the recorded progress.
class Session {
 public:
  enum class Status { pending, typed, skipped };

  Session(std::filesystem::path input, std::filesystem::path output, Store& store);

  static std::filesystem::path default_output(const std::filesystem::path& input);

  bool output_exists() const;
  // True when earlier progress belongs to this exact input file and isn't finished.
  bool can_resume() const { return resumable_; }
  std::size_t resumable_done() const { return resumable_done_; }
  void resume();
  void start_over();

  void complete(std::size_t cell, const std::string& typed, const Totals& added);
  void skip(std::size_t cell);
  // Remembers how far into an unfinished cell the typing got.
  void set_position(std::size_t cell, std::int64_t position, const Totals& added);
  void save();

  const std::filesystem::path& input() const { return input_; }
  const std::filesystem::path& output() const { return output_; }
  std::size_t code_cells() const { return status_.size(); }
  nlohmann::json describe() const;

 private:
  void require_code_cell(std::size_t cell) const;
  void add(const Totals& added);
  void save_progress();

  std::filesystem::path input_;
  std::filesystem::path output_;
  Store& store_;
  Notebook original_;
  Notebook working_;
  std::string input_hash_;
  std::map<std::size_t, Status> status_;
  std::map<std::size_t, std::int64_t> positions_;
  Totals totals_;
  bool resumable_ = false;
  std::size_t resumable_done_ = 0;
};
