#pragma once
#include <string>
#include <vector>

#include "files.hpp"
#include "project.hpp"

// A project too big for one screen: many files or chapters ("groups"), each cut
// into parts of about a page. Ghost Code and Ghost Novel are built on this.
class GroupedProject : public Project {
 public:
  GroupedProject(std::filesystem::path input, Store& store);

  std::filesystem::path input() const override { return input_; }
  bool ready() const override { return !output_.empty(); }

  bool can_resume() const override { return !resumable_output_.empty(); }
  nlohmann::json resume_offer() const override;
  void resume() override;
  std::filesystem::path suggested_output() const override;
  void create_output(const std::filesystem::path& output, bool replace) override;
  void request_output(const std::filesystem::path& output) override;

  nlohmann::json describe() const override;
  std::string group() const override { return group_; }
  void open_group(const std::string& id) override;
  void restart_group(const std::string& id) override;

  void complete(std::size_t part, const std::string& typed, const Totals& added) override;
  void skip(std::size_t part) override;
  void set_position(std::size_t part, std::int64_t position) override;
  void add(const Totals& added) override { totals_.add(added); }
  void save() override;

 protected:
  struct Group {
    std::string id;
    std::string name;
    bool typable = true;
    std::string note;  // why it can't be typed, or its size
  };
  struct Part {
    std::string text;
    Status status = Status::pending;
    std::int64_t position = 0;
  };
  using Parts = std::vector<Part>;

  // What the two programs do differently.
  virtual std::string output_ending() const = 0;                     // "_typed"
  virtual std::string unit_name() const = 0;                         // "file" or "chapter"
  virtual void check_output(const std::filesystem::path&) const {}   // throws if it can't be used
  virtual void make_output() = 0;                                    // fills the new, empty output folder
  virtual void continue_output() {}
  virtual std::vector<std::string> texts_of(const Group& group) = 0;
  virtual void forget(const Group&) {}                               // before a group starts again
  virtual void write_output(const Group& group, const Parts& parts) = 0;
  virtual void progress_saved() {}                                   // to keep a copy with the output

  const nlohmann::json& progress() const { return progress_; }
  nlohmann::json& progress() { return progress_; }
  const Group& find_group(const std::string& id) const;
  std::string storage_name() const;  // for files that belong to this output
  static std::string storage_name_of(const std::filesystem::path& output);
  void offer(const std::filesystem::path& output) { resumable_output_ = output; }
  std::string state_of(const Group& group) const;
  Parts parts_with_progress(const Group& group);
  void reload_group();
  // The texts of the open group changed slightly. Keeps the progress and saves.
  void change_part(std::size_t part, std::int64_t position);

  std::filesystem::path input_;
  std::filesystem::path output_;
  Store& store_;
  std::vector<Group> groups_;

 private:
  void open_first_group();
  void load_group(const Group& group);
  void remember(const Group& group, const Parts& parts);
  void save_progress();
  bool belongs_here(const std::filesystem::path& output, const nlohmann::json& record) const;
  std::filesystem::path checked_output(const std::filesystem::path& output) const;
  Part& part(std::size_t index);

  std::string group_;
  Parts parts_;
  Totals totals_;
  nlohmann::json progress_ = nlohmann::json::object();
  std::filesystem::path resumable_output_;
  std::filesystem::path wanted_output_;
};
