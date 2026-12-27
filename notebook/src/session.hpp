#pragma once
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "changes.hpp"
#include "files.hpp"
#include "notebook.hpp"
#include "project.hpp"

// One run through one notebook. The output holds only what has been typed. It
// is rebuilt from the original plus the recorded progress at every save.
class Session : public Project {
 public:
  Session(std::filesystem::path input, Store& store);

  std::filesystem::path input() const override { return input_; }
  bool ready() const override { return !output_.empty() && !pending_; }
  nlohmann::json screen_before_typing() const override;

  bool can_resume() const override { return !resumable_output_.empty(); }
  nlohmann::json resume_offer() const override;
  void resume() override;
  std::filesystem::path suggested_output() const override;
  void create_output(const std::filesystem::path& output, bool replace) override;
  void request_output(const std::filesystem::path& output) override;
  void continue_from(const std::filesystem::path& output) override;

  // The notebook a typed file came from: where it was, or beside the file.
  static std::filesystem::path original_of(const std::filesystem::path& typed, Store& store);

  nlohmann::json describe() const override;
  void settings_changed() override { read_settings(); }

  void complete(std::size_t cell, const std::string& typed, const Totals& added) override;
  void skip(std::size_t cell) override;
  void set_position(std::size_t cell, std::int64_t position) override;
  void add(const Totals& added) override { totals_.add(added); }
  void save() override;
  bool waiting() const override { return waiting_; }
  void finish() override;
  void came_back() override { hold_until_ = Clock::now() + std::chrono::seconds(3); }
  void look_after() override;
  std::filesystem::path file_to_show() const override { return output_; }

  // Reads the original again. If something that matters changed, the changes
  // wait in screen_before_typing() until they are applied or dropped.
  void check_for_changes();
  void apply_changes(bool remove_deleted);
  void drop_changes();

 private:
  using Clock = std::chrono::steady_clock;
  using Cells = std::map<std::size_t, CellState>;  // cells that can be typed, by index

  // A deleted cell the person wanted to keep, placed after original cell `after`.
  struct KeptCell {
    long after;
    Notebook::Json cell;
  };

  // An edited original and how it differs, before the person has agreed.
  struct Pending {
    Notebook notebook;
    std::string hash;
    std::vector<CellState> before, after;
    Changes changes;
    bool while_typing;
  };

  static Cells cells_of(const Notebook& notebook);
  CellState& cell(std::size_t index);
  bool in_scope(const CellState& cell) const;
  std::size_t count(bool typed_only) const;
  void read_settings();
  void load_record(const nlohmann::json& record);
  std::vector<CellState> cells_from_record(const std::filesystem::path& output, const nlohmann::json& record) const;
  static nlohmann::json record_of(const std::filesystem::path& output, const Store& store);
  nlohmann::json record(const Cells& cells, const Totals& totals) const;
  std::vector<CellState> cells_from_text(const Notebook& typed);
  bool typed_from_here(const Notebook& typed) const;
  void look_around();
  bool same_original(const nlohmann::json& record) const;
  bool belongs_here(const std::filesystem::path& output, const nlohmann::json& record) const;
  bool worth_resuming(const nlohmann::json& record) const;
  std::filesystem::path checked_output(const std::filesystem::path& output) const;
  bool plan(Notebook notebook, std::string hash, std::vector<CellState> before, bool while_typing);
  void write_output(const Cells& cells, const Totals& totals);
  bool changed_elsewhere() const;
  bool others_at_work() const;
  static bool is_known(const Notebook::Json& cell, const std::string& source, const CellState& known, bool by_text);
  static bool can_tell_cells(const Notebook& file, const std::vector<CellState>& known);
  static std::vector<KeptCell> own_cells(const Notebook& file, const std::vector<CellState>& known, bool by_text);
  void save_progress() const;
  void save_snapshot() const;
  std::string snapshot_name(const std::filesystem::path& output) const;

  std::filesystem::path input_;
  std::filesystem::path output_;
  Store& store_;
  Notebook original_;
  std::string input_hash_;
  Cells cells_;
  std::vector<KeptCell> kept_;
  Totals totals_;
  std::string scope_ = "all";  // cell type to type
  bool whole_cells_ = false;   // retype edited cells completely
  bool placeholders_ = false;
  bool waiting_ = false;       // Jupyter is busy with the file, so it is written later
  bool finishing_ = false;     // no more waiting
  bool only_repair_ = false;   // write only if something is missing in the file
  Clock::time_point hold_until_{};
  std::filesystem::file_time_type written_at_{};  // when this program wrote the file
  std::uintmax_t written_size_ = 0;
  bool start_over_ = false;    // the file on disk is to be replaced, not merged
  std::unique_ptr<Pending> pending_;
  mutable std::string notice_;  // shown once when typing opens

  std::filesystem::path resumable_output_;
  std::filesystem::path wanted_output_;
};
