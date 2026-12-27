#include "grouped_project.hpp"

#include <algorithm>
#include <ctime>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;
using nlohmann::json;

GroupedProject::GroupedProject(fs::path input, Store& store)
    : input_(fs::absolute(input).lexically_normal()), store_(store) {
  // "C:\code\" and "C:\code" are the same folder.
  if (!input_.has_filename()) input_ = input_.parent_path();
  std::int64_t newest = -1;
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path output = fs::u8path(item.key());
    if (!belongs_here(output, item.value())) continue;
    const std::int64_t saved_at = item.value().value("saved_at", std::int64_t{0});
    if (saved_at <= newest) continue;
    newest = saved_at;
    resumable_output_ = output;
  }
}

bool GroupedProject::belongs_here(const fs::path& output, const json& record) const {
  std::error_code error;
  return record.is_object() && record.value("input", "") == input_.u8string() && fs::is_directory(output, error);
}

std::string GroupedProject::storage_name_of(const fs::path& output) { return "projects/" + fingerprint(output.u8string()); }
std::string GroupedProject::storage_name() const { return storage_name_of(output_); }

json GroupedProject::resume_offer() const {
  const json saved = store_.read(storage_name_of(resumable_output_) + ".json");
  std::size_t done = 0;
  if (saved.contains("groups"))
    for (const auto& item : saved["groups"].items())
      if (item.value().value("state", "") == "done") ++done;
  const std::string unit = unit_name();
  return json{{"text", "You've finished " + std::to_string(done) + " " + unit + (done == 1 ? "" : "s") +
                           ". Continue in the same folder, or create a new one."},
              {"outputName", resumable_output_.filename().u8string()},
              {"outputFolder", resumable_output_.parent_path().u8string()}};
}

void GroupedProject::resume() {
  if (!can_resume()) throw std::runtime_error("There is no earlier folder to continue");
  output_ = resumable_output_;
  try {
    progress_ = store_.read(storage_name() + ".json");
    if (!progress_.contains("groups")) progress_["groups"] = json::object();
    totals_ = Totals::from_json(progress_.value("totals", json::object()));
    continue_output();
    open_first_group();
    save_progress();
  } catch (...) {
    output_.clear();
    throw;
  }
}

fs::path GroupedProject::suggested_output() const {
  if (!wanted_output_.empty()) return free_name(wanted_output_);
  fs::path name = fs::is_directory(input_) ? input_.filename() : input_.stem();
  name += output_ending();
  return free_name(input_.parent_path() / name);
}

fs::path GroupedProject::checked_output(const fs::path& output) const {
  fs::path checked = fs::absolute(output).lexically_normal();
  if (!checked.has_filename()) checked = checked.parent_path();
  std::error_code error;
  if (fs::exists(checked, error) && !fs::is_directory(checked, error))
    throw std::runtime_error(checked.u8string() + " is a file. Choose a different folder name");
  if (!fs::is_directory(checked.parent_path(), error))
    throw std::runtime_error("There is no folder at " + checked.parent_path().u8string());
  check_output(checked);
  return checked;
}

void GroupedProject::create_output(const fs::path& output, bool) {
  const fs::path checked = checked_output(output);
  std::error_code error;
  // Never write into a folder that already has something in it.
  if (fs::exists(checked, error) && !fs::is_empty(checked, error))
    throw std::runtime_error(checked.filename().u8string() + " already has files in it. Choose a different folder name");
  fs::create_directory(checked, error);
  if (!fs::is_directory(checked, error)) throw std::runtime_error("Can't create a folder at " + checked.u8string());
  output_ = checked;
  try {
    progress_ = json{{"groups", json::object()}};
    totals_ = Totals{};
    make_output();
    open_first_group();
    save();
  } catch (...) {
    output_.clear();
    throw;
  }
}

void GroupedProject::request_output(const fs::path& output) {
  const fs::path checked = checked_output(output);
  resumable_output_.clear();
  wanted_output_ = checked;
  std::error_code error;
  if (belongs_here(checked, store_.session(checked))) resumable_output_ = checked;
  else if (!fs::exists(checked, error) || fs::is_empty(checked, error)) create_output(checked, false);
}

// ---------------------------------------------------------------------------
// Groups and their parts
// ---------------------------------------------------------------------------

const GroupedProject::Group& GroupedProject::find_group(const std::string& id) const {
  for (const Group& group : groups_)
    if (group.id == id) return group;
  throw std::runtime_error("That " + unit_name() + " isn't there any more");
}

std::string GroupedProject::state_of(const Group& group) const {
  return progress_.contains("groups") && progress_["groups"].contains(group.id)
             ? progress_["groups"][group.id].value("state", "new")
             : "new";
}

GroupedProject::Parts GroupedProject::parts_with_progress(const Group& group) {
  Parts parts;
  for (std::string& text : texts_of(group)) parts.push_back({std::move(text), Status::pending, 0});
  if (!progress_["groups"].contains(group.id)) return parts;
  const json& saved = progress_["groups"][group.id];
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::string key = std::to_string(i);
    if (saved.contains("cells")) parts[i].status = status_from(saved["cells"].value(key, ""));
    if (saved.contains("positions") && parts[i].status != Status::typed)
      parts[i].position = saved["positions"].value(key, std::int64_t{0});
  }
  return parts;
}

void GroupedProject::load_group(const Group& group) {
  Parts parts = parts_with_progress(group);
  if (parts.empty()) throw std::runtime_error("There is nothing to type in " + group.name);
  parts_ = std::move(parts);
  group_ = group.id;
  progress_["current"] = group_;
}

void GroupedProject::change_part(std::size_t part, std::int64_t position) {
  std::vector<std::string> texts = texts_of(find_group(group_));
  for (std::size_t i = 0; i < parts_.size() && i < texts.size(); ++i) parts_[i].text = std::move(texts[i]);
  parts_.at(part).position = position;
  save();
}

void GroupedProject::reload_group() {
  if (!group_.empty()) load_group(find_group(group_));
}

void GroupedProject::open_group(const std::string& id) {
  const Group& group = find_group(id);
  if (!group.typable) throw std::runtime_error(group.name + " can't be typed");
  load_group(group);
  save_progress();
}

void GroupedProject::open_first_group() {
  const std::string last = progress_.value("current", "");
  const Group* first = nullptr;
  for (const Group& group : groups_) {
    if (!group.typable) continue;
    if (group.id == last && state_of(group) != "done") {
      first = &group;
      break;
    }
    if (!first && state_of(group) != "done") first = &group;
  }
  if (!first)
    for (const Group& group : groups_)
      if (group.typable && !first) first = &group;
  if (!first) throw std::runtime_error("There is nothing to type here");
  load_group(*first);
}

void GroupedProject::restart_group(const std::string& id) {
  const Group& group = find_group(id);
  progress_["groups"].erase(id);
  forget(group);
  load_group(group);
  save();
}

GroupedProject::Part& GroupedProject::part(std::size_t index) {
  if (index >= parts_.size()) throw std::runtime_error("That part doesn't exist");
  return parts_[index];
}

void GroupedProject::complete(std::size_t index, const std::string& typed, const Totals& added) {
  if (typed != part(index).text) throw std::runtime_error("The typed text doesn't match this part yet");
  // Save before recording the part as done, so a failed save can be retried.
  Parts next = parts_;
  next[index].status = Status::typed;
  next[index].position = 0;
  write_output(find_group(group_), next);
  parts_ = std::move(next);
  totals_.add(added);
  save_progress();
}

void GroupedProject::skip(std::size_t index) {
  if (part(index).status == Status::typed) return;
  Parts next = parts_;
  next[index].status = Status::skipped;
  next[index].position = 0;
  write_output(find_group(group_), next);
  parts_ = std::move(next);
  save_progress();
}

void GroupedProject::set_position(std::size_t index, std::int64_t position) {
  Part& target = part(index);
  if (target.status == Status::typed) return;
  target.position = std::max<std::int64_t>(0, position);
  if (position > 0) target.status = Status::pending;  // a skipped part that was taken up again
}

void GroupedProject::save() {
  if (!group_.empty()) write_output(find_group(group_), parts_);
  save_progress();
}

void GroupedProject::remember(const Group& group, const Parts& parts) {
  json cells = json::object(), positions = json::object();
  bool done = true, started = false;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::string key = std::to_string(i);
    if (parts[i].status != Status::pending) cells[key] = name_of(parts[i].status);
    if (parts[i].position > 0) positions[key] = parts[i].position;
    done = done && parts[i].status != Status::pending;
    started = started || parts[i].status != Status::pending || parts[i].position > 0;
  }
  json& saved = progress_["groups"][group.id];
  if (!saved.is_object()) saved = json::object();
  saved["cells"] = cells;
  saved["positions"] = positions;
  saved["state"] = done ? "done" : started ? "started" : "new";
}

void GroupedProject::save_progress() {
  if (!group_.empty()) remember(find_group(group_), parts_);
  progress_["totals"] = totals_.to_json();
  store_.write(storage_name() + ".json", progress_);
  store_.save_session(output_, json{{"input", input_.u8string()}, {"saved_at", static_cast<std::int64_t>(std::time(nullptr))}});
  progress_saved();
}

json GroupedProject::describe() const {
  json groups = json::array(), cells = json::array();
  for (const Group& group : groups_)
    groups.push_back({{"id", group.id}, {"name", group.name}, {"typable", group.typable}, {"note", group.note}, {"state", state_of(group)}});
  for (std::size_t i = 0; i < parts_.size(); ++i)
    cells.push_back({{"index", i}, {"source", parts_[i].text}, {"status", name_of(parts_[i].status)}, {"position", parts_[i].position}});
  return json{{"input", input_.u8string()},
              {"name", input_.filename().u8string()},
              {"outputName", output_.filename().u8string()},
              {"outputFolder", output_.parent_path().u8string()},
              {"groups", groups},
              {"group", group_},
              {"cells", cells},
              {"totals", totals_.to_json()}};
}
