#include "session.hpp"

#include <algorithm>
#include <ctime>
#include <set>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

// FNV-1a: only used to notice that a notebook changed between sessions.
std::string fingerprint(const std::string& text) {
  std::uint64_t hash = 14695981039346656037ull;
  for (unsigned char byte : text) {
    hash ^= byte;
    hash *= 1099511628211ull;
  }
  return std::to_string(hash) + "-" + std::to_string(text.size());
}

bool blank(const std::string& text) {
  return text.find_first_not_of(" \t\n\r") == std::string::npos;
}

// The beginning of `text` that is `units` UTF-16 units long.
std::string beginning(const std::string& text, std::int64_t units) {
  std::size_t end = 0;
  while (end < text.size() && units > 0) {
    const unsigned char lead = static_cast<unsigned char>(text[end]);
    const std::size_t bytes = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    units -= bytes == 4 ? 2 : 1;
    end += bytes;
  }
  return text.substr(0, end);
}

const char* name_of(Session::Status status) {
  switch (status) {
    case Session::Status::typed: return "typed";
    case Session::Status::skipped: return "skipped";
    default: return "pending";
  }
}

}  // namespace

Store::Store(fs::path folder) : folder_(std::move(folder)) {}

json Store::read(const char* name) const {
  try {
    json value = json::parse(read_file(folder_ / name));
    if (value.is_object()) return value;
  } catch (const std::exception&) {
    // Missing or damaged: start with nothing. Notebooks are never stored here.
  }
  return json::object();
}

void Store::write(const char* name, const json& value) const {
  std::error_code ignored;
  fs::create_directories(folder_, ignored);
  write_file_atomically(folder_ / name, value.dump(1));
}

json Store::settings() const { return read("settings.json"); }
void Store::save_settings(const json& settings) { write("settings.json", settings); }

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
  json all = read("sessions.json");
  all[output.u8string()] = record;
  write("sessions.json", all);
}

Session::Session(fs::path input, Store& store)
    : input_(fs::absolute(input).lexically_normal()),
      store_(store),
      original_(Notebook::load(input_)),
      working_(original_) {
  input_hash_ = fingerprint(read_file(input_));
  for (std::size_t i = 0; i < original_.cell_count(); ++i) {
    const std::string type = original_.cell_type(i);
    if ((type == "code" || type == "markdown") && !blank(original_.source(i))) status_[i] = Status::pending;
  }
  if (status_.empty()) throw std::runtime_error("This notebook has no cells to type");

  read_scope();

  // Offer the most recently saved unfinished file.
  std::int64_t newest = -1;
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path output = fs::u8path(item.key());
    const int done = unfinished_work(output, item.value());
    if (done < 0) continue;
    const std::int64_t saved_at = item.value().value("saved_at", std::int64_t{0});
    if (saved_at <= newest) continue;
    newest = saved_at;
    resumable_output_ = output;
    resumable_done_ = static_cast<std::size_t>(done);
  }
}

int Session::unfinished_work(const fs::path& output, const json& record) const {
  std::error_code error;
  if (!record.is_object() || !fs::exists(output, error)) return -1;
  if (record.value("input_hash", "") != input_hash_) return -1;
  // Records from version 1.1 don't name their input; those files sat beside it.
  const std::string from = record.value("input", "");
  if (from.empty() ? output.parent_path() != input_.parent_path() : from != input_.u8string()) return -1;
  if (!record.contains("cells") || !record["cells"].is_object()) return -1;
  int done = 0;
  for (const auto& entry : status_)
    if (in_scope(entry.first) && record["cells"].value(std::to_string(entry.first), "") == "typed") ++done;
  return static_cast<std::size_t>(done) < cells_in_scope() ? done : -1;
}

fs::path Session::checked_output(const fs::path& output) const {
  fs::path checked = fs::absolute(output).lexically_normal();
  if (checked.extension() != ".ipynb") checked += ".ipynb";
  std::error_code error;
  if (checked == input_ || fs::equivalent(checked, input_, error))
    throw std::runtime_error("That is the notebook you're typing from. Choose a different file name");
  if (fs::is_directory(checked, error))
    throw std::runtime_error(checked.u8string() + " is a folder. Choose a different file name");
  if (!fs::is_directory(checked.parent_path(), error))
    throw std::runtime_error("There is no folder at " + checked.parent_path().u8string());
  return checked;
}

fs::path Session::suggested_output() const {
  const fs::path wanted = wanted_output_.empty() ? input_.parent_path() / (input_.stem() += "_typed.ipynb") : wanted_output_;
  fs::path candidate = wanted;
  std::error_code error;
  for (int number = 2; fs::exists(candidate, error); ++number) {
    fs::path name = wanted.stem();
    name += "_" + std::to_string(number) + ".ipynb";
    candidate = wanted.parent_path() / name;
  }
  return candidate;
}

void Session::create_output(const fs::path& output, bool replace) {
  const fs::path checked = checked_output(output);
  std::error_code error;
  if (!replace && fs::exists(checked, error))
    throw std::runtime_error(checked.filename().u8string() + " already exists in that folder. Choose a different file name");
  const fs::path previous = output_;
  clear_progress();
  output_ = checked;
  try {
    save();
  } catch (...) {
    output_ = previous;
    throw;
  }
}

void Session::request_output(const fs::path& output) {
  const fs::path checked = checked_output(output);
  resumable_output_.clear();
  std::error_code error;
  if (!fs::exists(checked, error)) {
    create_output(checked, false);
    return;
  }
  const int done = unfinished_work(checked, store_.session(checked));
  if (done >= 0) {
    resumable_output_ = checked;
    resumable_done_ = static_cast<std::size_t>(done);
  }
  wanted_output_ = checked;
}

void Session::read_scope() {
  const json settings = store_.settings();
  scope_ = settings.contains("scope") && settings["scope"].is_string() ? settings["scope"].get<std::string>() : "all";
  bool any = false;
  for (const auto& entry : status_) any = any || in_scope(entry.first);
  if (!any) scope_ = "all";
}

bool Session::in_scope(std::size_t cell) const {
  return scope_ == "all" || original_.cell_type(cell) == scope_;
}

std::size_t Session::cells_in_scope() const {
  std::size_t count = 0;
  for (const auto& entry : status_)
    if (in_scope(entry.first)) ++count;
  return count;
}

void Session::clear_progress() {
  working_ = original_;
  for (auto& entry : status_) entry.second = Status::pending;
  positions_.clear();
  totals_ = Totals{};
}

void Session::resume() {
  if (!can_resume()) throw std::runtime_error("There is no earlier file to continue");
  clear_progress();
  output_ = resumable_output_;
  const json record = store_.session(output_);
  if (record.contains("cells") && record["cells"].is_object()) {
    for (const auto& item : record["cells"].items()) {
      const std::size_t cell = std::stoul(item.key());
      if (!status_.count(cell)) continue;
      if (item.value() == "typed") {
        status_[cell] = Status::typed;
        working_.set_typed_source(cell, original_.source(cell));
      } else {
        status_[cell] = Status::skipped;
      }
    }
  }
  if (record.contains("positions") && record["positions"].is_object())
    for (const auto& item : record["positions"].items())
      if (item.value().is_number_integer() && status_.count(std::stoul(item.key())))
        set_position(std::stoul(item.key()), item.value().get<std::int64_t>());
  if (record.contains("totals") && record["totals"].is_object()) {
    const json& totals = record["totals"];
    totals_.keys = totals.value("keys", std::int64_t{0});
    totals_.errors = totals.value("errors", std::int64_t{0});
    totals_.characters = totals.value("characters", std::int64_t{0});
    totals_.milliseconds = totals.value("milliseconds", std::int64_t{0});
  }
}

void Session::require_typable(std::size_t cell) const {
  if (!status_.count(cell)) throw std::runtime_error("That cell can't be typed");
}

void Session::add(const Totals& added) {
  totals_.keys += std::max<std::int64_t>(0, added.keys);
  totals_.errors += std::max<std::int64_t>(0, added.errors);
  totals_.characters += std::max<std::int64_t>(0, added.characters);
  totals_.milliseconds += std::max<std::int64_t>(0, added.milliseconds);
}

// The file holds finished cells and the typed part of unfinished ones. Skipped
// cells and cells not started are left out.
void Session::write_output(const Notebook& finished, const std::map<std::size_t, std::int64_t>& positions,
                           std::size_t just_finished) const {
  Notebook result = finished;
  std::set<std::size_t> cells;
  for (const auto& entry : status_)
    if (entry.second == Status::typed || entry.first == just_finished) cells.insert(entry.first);
  for (const auto& entry : positions) {
    std::string part = beginning(original_.source(entry.first), entry.second);
    // Line breaks and indentation filled in ahead of the typing aren't typed yet.
    part.erase(part.find_last_not_of(" \t\n") + 1);
    if (part.empty()) continue;
    result.set_typed_source(entry.first, part);
    cells.insert(entry.first);
  }
  result.keep_only(cells);
  result.save(output_);
}

void Session::complete(std::size_t cell, const std::string& typed, const Totals& added) {
  require_typable(cell);
  if (typed != original_.source(cell))
    throw std::runtime_error("The typed code doesn't match this cell yet");
  // Save before recording the cell as done, so a failed save can be retried.
  Notebook next = working_;
  next.set_typed_source(cell, typed);
  std::map<std::size_t, std::int64_t> positions = positions_;
  positions.erase(cell);
  write_output(next, positions, cell);
  working_ = std::move(next);
  positions_ = std::move(positions);
  status_[cell] = Status::typed;
  add(added);
  save_progress();
}

void Session::skip(std::size_t cell) {
  require_typable(cell);
  std::map<std::size_t, std::int64_t> positions = positions_;
  positions.erase(cell);
  write_output(working_, positions);
  positions_ = std::move(positions);
  if (status_[cell] != Status::typed) status_[cell] = Status::skipped;
  save_progress();
}

void Session::set_position(std::size_t cell, std::int64_t position) {
  require_typable(cell);
  if (status_[cell] == Status::typed) return;
  if (position > 0) {
    positions_[cell] = position;
    status_[cell] = Status::pending;  // a skipped cell that was taken up again
  } else {
    positions_.erase(cell);
  }
}

void Session::save() {
  write_output(working_, positions_);
  save_progress();
}

void Session::save_progress() {
  json cells = json::object();
  for (const auto& entry : status_)
    if (entry.second != Status::pending) cells[std::to_string(entry.first)] = name_of(entry.second);
  json positions = json::object();
  for (const auto& entry : positions_) positions[std::to_string(entry.first)] = entry.second;
  store_.save_session(output_, json{{"input", input_.u8string()},
                                    {"input_hash", input_hash_},
                                    {"saved_at", static_cast<std::int64_t>(std::time(nullptr))},
                                    {"cells", cells},
                                    {"positions", positions},
                                    {"totals",
                                     {{"keys", totals_.keys},
                                      {"errors", totals_.errors},
                                      {"characters", totals_.characters},
                                      {"milliseconds", totals_.milliseconds}}}});
}

json Session::describe() const {
  json cells = json::array();
  for (std::size_t i = 0; i < original_.cell_count(); ++i) {
    json cell{{"index", i}, {"type", original_.cell_type(i)}, {"source", original_.source(i)}};
    const auto status = status_.find(i);
    if (status != status_.end()) {
      cell["status"] = name_of(status->second);
      const auto position = positions_.find(i);
      cell["position"] = position == positions_.end() ? 0 : position->second;
    }
    cells.push_back(cell);
  }
  return json{{"input", input_.u8string()},
              {"output", output_.u8string()},
              {"name", input_.filename().u8string()},
              {"outputName", output_.filename().u8string()},
              {"outputFolder", output_.parent_path().u8string()},
              {"scope", scope_},
              {"language", original_.language()},
              {"cells", cells},
              {"totals",
               {{"keys", totals_.keys},
                {"errors", totals_.errors},
                {"characters", totals_.characters},
                {"milliseconds", totals_.milliseconds}}}};
}
