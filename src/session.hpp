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

  nlohmann::json sessions() const;  // progress records, by output path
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

// One run through one notebook. The output holds only what has been typed. It
// is rebuilt from the original plus the recorded progress at every save.
class Session {
 public:
  enum class Status { pending, typed, skipped };

  Session(std::filesystem::path input, Store& store);

  // The file for typed work is chosen in one of two ways: continue an earlier
  // one, or create a new one. Nothing can be typed or saved before that.
  bool ready() const { return !output_.empty(); }

  // True when an earlier, unfinished file belongs to this exact input.
  bool can_resume() const { return !resumable_output_.empty(); }
  const std::filesystem::path& resumable_output() const { return resumable_output_; }
  std::size_t resumable_done() const { return resumable_done_; }
  std::size_t cells_in_scope() const;
  void read_scope();  // which cell types the settings ask for
  void resume();
  void create_output(const std::filesystem::path& output, bool replace);
  // An output named on the command line: continued or created if possible.
  void request_output(const std::filesystem::path& output);
  std::filesystem::path suggested_output() const;  // a name that isn't taken

  void complete(std::size_t cell, const std::string& typed, const Totals& added);
  void skip(std::size_t cell);
  // Remembers how far into an unfinished cell the typing got, counted in
  // UTF-16 units as the interface does.
  void set_position(std::size_t cell, std::int64_t position);
  void add(const Totals& added);
  void save();

  const std::filesystem::path& input() const { return input_; }
  const std::filesystem::path& output() const { return output_; }
  nlohmann::json describe() const;

 private:
  void require_typable(std::size_t cell) const;
  bool in_scope(std::size_t cell) const;
  void write_output(const Notebook& finished, const std::map<std::size_t, std::int64_t>& positions,
                    std::size_t just_finished = static_cast<std::size_t>(-1)) const;
  void save_progress();
  std::filesystem::path checked_output(const std::filesystem::path& output) const;
  // Finished cells in an unfinished record for this input, or -1.
  int unfinished_work(const std::filesystem::path& output, const nlohmann::json& record) const;
  void clear_progress();

  std::filesystem::path input_;
  std::filesystem::path output_;
  Store& store_;
  Notebook original_;
  Notebook working_;
  std::string input_hash_;
  std::string scope_;  // cell type to type, or "all"
  std::map<std::size_t, Status> status_;
  std::map<std::size_t, std::int64_t> positions_;
  Totals totals_;
  std::filesystem::path resumable_output_;
  std::filesystem::path wanted_output_;
  std::size_t resumable_done_ = 0;
};
