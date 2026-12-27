#include "session.hpp"

#include "jupyter.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

const char* const kPlaceholder = "ghost_type_placeholder";
// Progress travels inside the typed notebook, so the file alone is enough to
// continue, on any PC and in any folder.
const char* const kProgress = "ghost_type_progress";
// Older notebooks have no cell ids. There, a cell carries its place in the original.
const char* const kPlace = "ghost_type_cell";
constexpr std::uintmax_t kLargestNotebook = 64 * 1024 * 1024;

long place_of(const Notebook::Json& cell) {
  if (!cell.contains("metadata") || !cell["metadata"].contains(kPlace) || !cell["metadata"][kPlace].is_number_integer()) return -1;
  return cell["metadata"][kPlace].get<long>();
}

std::string first_line(const std::string& text) {
  for (const std::string& line : split_lines(text))
    if (!blank(line)) {
      const std::string shown = without_trailing_space(line).substr(line.find_first_not_of(" \t"));
      return utf16_length(shown) > 70 ? beginning(shown, 70) + "..." : shown;
    }
  return "";
}

fs::path backup_name(const fs::path& path) {
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d", std::localtime(&now));
  fs::path name = path.stem();
  name += std::string("_backup_") + stamp + ".ipynb";
  return free_name(path.parent_path() / name);
}

}  // namespace

Session::Cells Session::cells_of(const Notebook& notebook) {
  Cells cells;
  for (std::size_t i = 0; i < notebook.cell_count(); ++i) {
    CellState cell;
    cell.index = i;
    cell.type = notebook.cell_type(i);
    cell.id = notebook.cell_id(i);
    cell.text = notebook.source(i);
    if ((cell.type == "code" || cell.type == "markdown") && !blank(cell.text)) cells[i] = cell;
  }
  return cells;
}

Session::Session(fs::path input, Store& store)
    : input_(fs::absolute(input).lexically_normal()), store_(store), original_(Notebook::load(input_)) {
  input_hash_ = fingerprint(read_file(input_));
  cells_ = cells_of(original_);
  if (cells_.empty()) throw std::runtime_error("This notebook has no cells to type");
  read_settings();

  // Offer the most recently saved file that still has something to do.
  std::int64_t newest = -1;
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path output = fs::u8path(item.key());
    if (!belongs_here(output, item.value()) || !worth_resuming(item.value())) continue;
    const std::int64_t saved_at = item.value().value("saved_at", std::int64_t{0});
    if (saved_at <= newest) continue;
    newest = saved_at;
    resumable_output_ = output;
  }
  if (!can_resume()) look_around();
}

// The files may have been moved since: the original, the typed file or both.
void Session::look_around() {
  std::error_code error;
  std::int64_t newest = -1;
  const auto consider = [&](const fs::path& output, const json& record) {
    if (!record.contains("cells") || !same_original(record) || !worth_resuming(record)) return;
    const std::int64_t saved_at = record.value("saved_at", std::int64_t{0});
    if (saved_at <= newest) return;
    newest = saved_at;
    resumable_output_ = output;
  };
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path output = fs::u8path(item.key());
    const std::string from = item.value().is_object() ? item.value().value("input", "") : "";
    if (from.empty() || !fs::exists(output, error) || fs::exists(fs::u8path(from), error)) continue;
    consider(output, item.value());
  }
  const std::string typed_name = input_.stem().u8string() + "_typed";
  fs::path by_name;
  for (fs::directory_iterator it(input_.parent_path(), fs::directory_options::skip_permission_denied, error), end;
       !error && it != end; it.increment(error)) {
    std::error_code ignored;
    const fs::path file = it->path();
    if (file == input_ || file.extension() != ".ipynb" || !it->is_regular_file(ignored) || it->file_size(ignored) > kLargestNotebook) continue;
    try {
      const std::string content = read_file(file);
      if (content.find(kProgress) != std::string::npos) consider(file, Notebook::parse(content).note(kProgress));
      else if (by_name.empty() && file.stem().u8string().rfind(typed_name, 0) == 0 && typed_from_here(Notebook::parse(content))) by_name = file;
    } catch (const std::exception&) {
      // Not a notebook, or not one that can be read: nothing to continue.
    }
  }
  if (!can_resume()) resumable_output_ = by_name;
}

bool Session::same_original(const json& record) const {
  return record.value("input_hash", "") == input_hash_ ||
         fs::u8path(record.value("input", "")).filename() == input_.filename();
}

json Session::record_of(const fs::path& output, const Store& store) {
  const json stored = store.session(output);
  try {
    const json inside = Notebook::load(output).note(kProgress);
    if (inside.is_object() && inside.contains("cells") && inside["cells"].is_object() &&
        inside.value("saved_at", std::int64_t{0}) >= stored.value("saved_at", std::int64_t{0}))
      return inside;  // otherwise Jupyter put back an older copy
  } catch (const std::exception&) {
    // Unreadable: the copy in the store may still help.
  }
  return stored;
}

fs::path Session::original_of(const fs::path& typed, Store& store) {
  const Notebook notebook = Notebook::load(typed);
  const std::string from = record_of(typed, store).value("input", "");
  std::vector<fs::path> places;
  fs::path name;
  if (!from.empty()) {
    places.push_back(fs::u8path(from));
    name = places[0].filename();
  } else {
    const std::string stem = typed.stem().u8string();
    const std::size_t ending = stem.rfind("_typed");
    if (ending != std::string::npos && ending > 0) name = fs::u8path(stem.substr(0, ending) + ".ipynb");
  }
  if (!name.empty()) {
    places.push_back(typed.parent_path() / name);
    places.push_back(typed.parent_path().parent_path() / name);
  }
  std::error_code error;
  for (const fs::path& place : places)
    if (fs::is_regular_file(place, error) && !fs::equivalent(place, typed, error)) return place;
  return {};
}

void Session::continue_from(const fs::path& output) {
  const fs::path checked = checked_output(output);
  const Notebook typed = Notebook::load(checked);
  // Continuing rewrites the file, so never do that with an unrelated notebook.
  if (record_of(checked, store_).value("input_hash", "") != input_hash_ && !typed_from_here(typed))
    throw std::runtime_error(checked.filename().u8string() + " wasn't typed from " + input_.filename().u8string() +
                             ". Choose the original it belongs to");
  resumable_output_ = checked;
  resume();
}

void Session::read_settings() {
  scope_ = store_.setting("scope", "all");
  whole_cells_ = store_.setting("edited", "lines") == "whole";
  placeholders_ = store_.setting("placeholders", "off") == "on";
  if (count(false) == 0) scope_ = "all";
}

bool Session::in_scope(const CellState& cell) const { return scope_ == "all" || cell.type == scope_; }

std::size_t Session::count(bool typed_only) const {
  return static_cast<std::size_t>(std::count_if(cells_.begin(), cells_.end(), [&](const auto& entry) {
    return in_scope(entry.second) && (!typed_only || entry.second.status == Status::typed);
  }));
}

CellState& Session::cell(std::size_t index) {
  const auto found = cells_.find(index);
  if (found == cells_.end()) throw std::runtime_error("That cell can't be typed");
  return found->second;
}

// ---------------------------------------------------------------------------
// Finding and continuing earlier work
// ---------------------------------------------------------------------------

bool Session::belongs_here(const fs::path& output, const json& record) const {
  std::error_code error;
  if (!record.is_object() || !record.contains("cells") || !record["cells"].is_object()) return false;
  if (!fs::exists(output, error)) return false;
  const std::string from = record.value("input", "");
  if (!from.empty()) return from == input_.u8string();
  // Records from version 1.1 don't name their input; those files sat beside it.
  return output.parent_path() == input_.parent_path() &&
         (record.value("input_hash", "") == input_hash_ ||
          output.stem().u8string().rfind(input_.stem().u8string() + "_typed", 0) == 0);
}

bool Session::worth_resuming(const json& record) const {
  if (record.value("input_hash", "") != input_hash_) return true;  // edited: maybe something new to type
  std::size_t typed = 0;
  for (const auto& entry : cells_)
    if (in_scope(entry.second) && record["cells"].value(std::to_string(entry.first), "") == "typed") ++typed;
  return typed < count(false);
}

json Session::resume_offer() const {
  const json record = record_of(resumable_output_, store_);
  if (!record.contains("cells"))
    return json{{"text", "This looks like what you typed from this notebook. Continue in the same file, or create a new one."},
                {"outputName", resumable_output_.filename().u8string()},
                {"outputFolder", resumable_output_.parent_path().u8string()}};
  std::size_t typed = 0;
  for (const auto& item : record["cells"].items())
    if (item.value() == "typed") ++typed;
  const bool edited = record.value("input_hash", "") != input_hash_;
  std::string text = edited ? "You've finished " + std::to_string(typed) + (typed == 1 ? " cell" : " cells") +
                                  ", and the original has changed since then. Continue to see the changes, or create a new file."
                            : "You've finished " + std::to_string(typed) + " of " + std::to_string(cells_.size()) +
                                  " cells. Continue in the same file, or create a new one.";
  return json{{"text", text},
              {"outputName", resumable_output_.filename().u8string()},
              {"outputFolder", resumable_output_.parent_path().u8string()}};
}

void Session::load_record(const json& record) {
  for (auto& entry : cells_) {
    CellState& state = entry.second;
    const std::string key = std::to_string(entry.first);
    state.status = status_from(record["cells"].value(key, ""));
    if (record.contains("positions") && record["positions"].contains(key) && state.status != Status::typed)
      state.position = record["positions"][key].get<std::int64_t>();
    if (record.contains("given") && record["given"].contains(key) && state.status != Status::typed)
      state.given = record["given"][key].get<std::vector<Range>>();
  }
}

// The cells as they were when they were typed, for comparing with an edited
// notebook. Newer versions keep a copy; for older files the typed notebook
// itself shows what was typed.
std::vector<CellState> Session::cells_from_record(const fs::path& output, const json& record) const {
  std::vector<CellState> cells;
  const auto fill = [&record](CellState& state, const std::string& key) {
    state.status = status_from(record["cells"].value(key, ""));
    if (record.contains("positions") && record["positions"].contains(key) && state.status != Status::typed)
      state.position = record["positions"][key].get<std::int64_t>();
    if (record.contains("given") && record["given"].contains(key) && state.status != Status::typed)
      state.given = record["given"][key].get<std::vector<Range>>();
  };
  const json snapshot = store_.read(snapshot_name(output));
  if (snapshot.contains("cells") && snapshot.value("input_hash", "") == record.value("input_hash", "")) {
    for (const json& saved : snapshot["cells"]) {
      CellState state;
      state.index = saved.at("index").get<std::size_t>();
      state.type = saved.at("type").get<std::string>();
      state.id = saved.at("id").get<std::string>();
      state.text = saved.at("text").get<std::string>();
      fill(state, std::to_string(state.index));
      cells.push_back(state);
    }
    return cells;
  }

  const Notebook typed = Notebook::load(output);
  std::vector<std::size_t> order;  // original index of each cell in the typed file
  for (const auto& item : record["cells"].items())
    if (item.value() == "typed") order.push_back(std::stoul(item.key()));
  if (record.contains("positions"))
    for (const auto& item : record["positions"].items()) order.push_back(std::stoul(item.key()));
  std::sort(order.begin(), order.end());
  order.erase(std::unique(order.begin(), order.end()), order.end());
  const bool whole_notebook = !record.contains("saved_at");  // version 1.1 kept every cell
  for (std::size_t place = 0; place < typed.cell_count(); ++place) {
    const std::size_t index = whole_notebook ? place : place < order.size() ? order[place] : place;
    CellState state;
    state.index = index;
    state.type = typed.cell_type(place);
    state.id = typed.cell_id(place);
    state.text = typed.source(place);
    fill(state, std::to_string(index));
    if (state.position > 0) state.position = utf16_length(state.text);
    if (state.started()) cells.push_back(state);
  }
  return cells;
}

// Two notebooks of one course share a cell or two, so half of what was typed
// has to be found here.
bool Session::typed_from_here(const Notebook& typed) const {
  std::vector<CellState> written, wanted;
  for (const auto& entry : cells_of(original_)) wanted.push_back(entry.second);
  for (const auto& entry : cells_of(typed)) written.push_back(entry.second);
  const Changes changes = find_changes(written, wanted);
  return (changes.same.size() + changes.edited.size()) * 2 >= written.size();
}

// Works out progress from the typed text alone, for files that carry no record.
// Cells with the full text are finished, a cell with its beginning is half
// typed, and cells of the person's own are kept.
std::vector<CellState> Session::cells_from_text(const Notebook& typed) {
  std::vector<CellState> written, wanted, before;
  for (const auto& entry : cells_of(original_)) wanted.push_back(entry.second);
  for (const auto& entry : cells_of(typed)) {
    const Notebook::Json& cell = typed.cell(entry.first);
    if (!cell.contains("metadata") || !cell["metadata"].contains(kPlaceholder)) written.push_back(entry.second);
  }
  const Changes changes = find_changes(written, wanted);
  if (changes.same.empty() && changes.edited.empty()) return {};

  std::map<std::size_t, long> original_place;  // place in the typed file -> original cell
  for (const auto& pair : changes.same) {
    before.push_back(wanted[pair.second]);
    before.back().status = Status::typed;
    original_place[written[pair.first].index] = static_cast<long>(wanted[pair.second].index);
  }
  for (const auto& pair : changes.edited) {
    const CellState& had = written[pair.first];
    CellState state = wanted[pair.second];
    original_place[had.index] = static_cast<long>(state.index);
    const std::string text = without_trailing_space(had.text);
    if (state.text.rfind(text, 0) == 0) {
      state.position = utf16_length(text);
    } else {
      state.text = had.text;
      state.status = Status::typed;
    }
    before.push_back(state);
  }
  for (std::size_t a : changes.added) before.push_back(wanted[a]);
  std::sort(before.begin(), before.end(), [](const CellState& x, const CellState& y) { return x.index < y.index; });

  kept_.clear();
  for (std::size_t b : changes.deleted) {
    long after = -1;
    for (const auto& place : original_place)
      if (place.first < written[b].index) after = place.second;
    kept_.push_back({after, typed.cell(written[b].index)});
  }
  return before;
}

void Session::resume() {
  if (!can_resume()) throw std::runtime_error("There is no earlier file to continue");
  const json record = record_of(resumable_output_, store_);
  Cells fresh = cells_of(original_);
  totals_ = Totals::from_json(record.value("totals", json::object()));
  kept_.clear();
  if (record.contains("kept"))
    for (const json& kept : record["kept"])
      kept_.push_back({kept.at("after").get<long>(), Notebook::Json::parse(kept.at("cell").get<std::string>())});

  if (record.contains("cells") && record.value("input_hash", "") == input_hash_) {
    cells_ = std::move(fresh);
    load_record(record);
    output_ = resumable_output_;
    // Files from before version 2.1 get their progress note now. Nothing else in them changes.
    Notebook file = Notebook::load(output_);
    if (file.note(kProgress).is_null()) {
      file.set_note(kProgress, this->record(cells_, totals_));
      file.save(output_);
    }
    // The last words may still be missing if the program ended while Jupyter was busy.
    const json inside = file.note(kProgress);
    if (inside.is_object() && inside.value("saved_at", std::int64_t{0}) < record.value("saved_at", std::int64_t{0})) save();
    save_progress();
    save_snapshot();
    return;
  }
  // The copy of the original as it was typed, or an early version's record.
  const json snapshot = store_.read(snapshot_name(resumable_output_));
  const bool known = record.contains("cells") &&
                     (!record.contains("saved_at") ||
                      (snapshot.contains("cells") && snapshot.value("input_hash", "") == record.value("input_hash", "")));
  std::vector<CellState> before = known ? cells_from_record(resumable_output_, record) : cells_from_text(Notebook::load(resumable_output_));
  if (before.empty() && !known) {
    if (!cells_of(Notebook::load(resumable_output_)).empty())
      throw std::runtime_error("Nothing in " + resumable_output_.filename().u8string() + " was typed from " + input_.filename().u8string() +
                               ". Choose the original it belongs to");
    for (const auto& entry : fresh) before.push_back(entry.second);  // started, but nothing typed yet
  }
  plan(original_, input_hash_, std::move(before), false);
}

// ---------------------------------------------------------------------------
// Changes in the original
// ---------------------------------------------------------------------------

// Returns true if there is something to show. Otherwise the new version of the
// notebook is taken over right away.
bool Session::plan(Notebook notebook, std::string hash, std::vector<CellState> before, bool while_typing) {
  auto next = std::make_unique<Pending>();
  for (const auto& entry : cells_of(notebook)) next->after.push_back(entry.second);
  if (next->after.empty()) throw std::runtime_error("The original has no cells to type any more");
  next->changes = find_changes(before, next->after);
  next->notebook = std::move(notebook);
  next->hash = std::move(hash);
  next->before = std::move(before);
  next->while_typing = while_typing;
  // Cells that were never started leave nothing behind when they change.
  Changes& changes = next->changes;
  const auto not_started = [&](std::size_t place) { return !next->before[place].started(); };
  changes.deleted.erase(std::remove_if(changes.deleted.begin(), changes.deleted.end(), not_started), changes.deleted.end());

  const bool matters = !changes.added.empty() ||
                       std::any_of(changes.edited.begin(), changes.edited.end(), [&](const auto& pair) { return !not_started(pair.first); }) || !changes.deleted.empty() || changes.moved > 0;
  pending_ = std::move(next);
  if (matters) return true;
  apply_changes(false);
  return false;
}

void Session::check_for_changes() {
  const std::string content = read_file(input_);
  const std::string hash = fingerprint(content);
  notice_ = "No changes in the original";
  if (hash == input_hash_) return;
  std::vector<CellState> before;
  for (const auto& entry : cells_) before.push_back(entry.second);
  if (plan(Notebook::parse(content), hash, std::move(before), true)) notice_.clear();
}

json Session::screen_before_typing() const {
  if (!pending_) return nullptr;
  const Changes& changes = pending_->changes;
  const auto row = [](const CellState& state, std::size_t lines) {
    return json{{"type", state.type}, {"line", first_line(state.text)}, {"lines", lines}};
  };
  const auto lines_left = [this](std::size_t b, std::size_t a) {
    CellState carried = pending_->after[a];
    carry_over(pending_->before[b], carried, whole_cells_);
    if (carried.status == Status::typed) return std::size_t{0};
    std::size_t given = 0, all = 0;
    for (const std::string& line : split_lines(carried.text)) all += !blank(line);
    for (const Range& range : carried.given) {
      const std::string head = beginning(carried.text, range.first);
      for (const std::string& line : split_lines(beginning(carried.text, range.second).substr(head.size())))
        given += !blank(line);
    }
    return all - given;
  };
  json added = json::array(), edited = json::array(), deleted = json::array();
  for (std::size_t a : changes.added) {
    if (!in_scope(pending_->after[a])) continue;
    std::size_t lines = 0;
    for (const std::string& line : split_lines(pending_->after[a].text)) lines += !blank(line);
    added.push_back(row(pending_->after[a], lines));
  }
  for (const auto& pair : changes.edited)
    if (pending_->before[pair.first].started())
      edited.push_back(row(pending_->after[pair.second], lines_left(pair.first, pair.second)));
  for (std::size_t b : changes.deleted) deleted.push_back(row(pending_->before[b], 0));
  return json{{"screen", "changes"},
              {"changes",
               {{"name", input_.filename().u8string()},
                {"added", added},
                {"edited", edited},
                {"deleted", deleted},
                {"moved", changes.moved},
                {"unchanged", changes.same.size()},
                {"whole", whole_cells_}}}};
}

void Session::apply_changes(bool remove_deleted) {
  if (!pending_) throw std::runtime_error("There are no changes to apply");
  const fs::path output = output_.empty() ? resumable_output_ : output_;
  const Pending& pending = *pending_;

  Cells cells;
  std::map<std::size_t, std::size_t> new_place;  // old cell index -> new cell index
  for (const CellState& state : pending.after) cells[state.index] = state;
  const auto take_over = [&](const std::pair<std::size_t, std::size_t>& pair) {
    const CellState& before = pending.before[pair.first];
    CellState& after = cells[pending.after[pair.second].index];
    carry_over(before, after, whole_cells_);
    new_place[before.index] = after.index;
  };
  for (const auto& pair : pending.changes.same) take_over(pair);
  for (const auto& pair : pending.changes.edited) take_over(pair);

  const auto remapped = [&new_place](long after) {
    for (long place = after; place >= 0; --place) {
      const auto found = new_place.find(static_cast<std::size_t>(place));
      if (found != new_place.end()) return static_cast<long>(found->second);
    }
    return -1L;
  };
  std::vector<KeptCell> kept = kept_;
  for (KeptCell& entry : kept) entry.after = remapped(entry.after);
  if (!remove_deleted)
    for (std::size_t b : pending.changes.deleted) {
      const CellState& state = pending.before[b];
      kept.push_back({remapped(static_cast<long>(state.index)),
                      pending.notebook.new_cell(state.type, typed_text(state), state.id.empty() ? "kept-" + std::to_string(state.index) : state.id)});
    }

  std::error_code error;
  // Cells added in Jupyter since the last save.
  if (fs::exists(output, error)) {
    const Notebook there_now = Notebook::load(output);
    std::vector<KeptCell> own;
    if (can_tell_cells(there_now, pending.before)) own = own_cells(there_now, pending.before, true);
    for (KeptCell& entry : own) {
      const bool there = std::any_of(kept.begin(), kept.end(), [&](const KeptCell& other) {
        return other.cell.value("id", "") == entry.cell.value("id", "") && other.cell["source"] == entry.cell["source"];
      });
      if (!there) kept.push_back({remapped(entry.after), entry.cell});
    }
  }
  if (remove_deleted && !pending.changes.deleted.empty() && fs::exists(output, error)) {
    const fs::path backup = backup_name(output);
    fs::copy_file(output, backup, error);
    if (error) throw std::runtime_error("Couldn't save a backup in " + output.parent_path().u8string() + ". Nothing was changed");
    notice_ = "Backup saved as " + backup.filename().u8string();
  }
  original_ = pending.notebook;
  input_hash_ = pending.hash;
  cells_ = std::move(cells);
  kept_ = std::move(kept);
  output_ = output;
  pending_.reset();
  read_settings();
  save();
  save_snapshot();
}

void Session::drop_changes() {
  if (!pending_) return;
  const bool while_typing = pending_->while_typing;
  pending_.reset();
  if (!while_typing) output_.clear();
}

// ---------------------------------------------------------------------------
// The output file
// ---------------------------------------------------------------------------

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
  if (!wanted_output_.empty()) return free_name(wanted_output_);
  fs::path name = input_.stem();
  name += "_typed.ipynb";
  return free_name(input_.parent_path() / name);
}

void Session::create_output(const fs::path& output, bool replace) {
  const fs::path checked = checked_output(output);
  std::error_code error;
  if (!replace && fs::exists(checked, error))
    throw std::runtime_error(checked.filename().u8string() + " already exists in that folder. Choose a different file name");
  cells_ = cells_of(original_);
  kept_.clear();
  totals_ = Totals{};
  output_ = checked;
  start_over_ = true;
  try {
    save();
    save_snapshot();
  } catch (...) {
    start_over_ = false;
    output_.clear();
    throw;
  }
  start_over_ = false;
}

void Session::request_output(const fs::path& output) {
  const fs::path checked = checked_output(output);
  resumable_output_.clear();
  std::error_code error;
  if (!fs::exists(checked, error)) {
    create_output(checked, false);
    return;
  }
  const json record = record_of(checked, store_);
  if ((belongs_here(checked, record) || (record.contains("cells") && same_original(record))) && worth_resuming(record))
    resumable_output_ = checked;
  wanted_output_ = checked;
}

// Finished cells and the typed part of unfinished ones, in the order of the
// original. Skipped cells and cells not started are left out or, if the person
// wants that, shown as a short note.
//
// The file may be open in Jupyter meanwhile. What was done there stays: results
// of cells that were run, changes to finished cells, and cells that were added.
void Session::write_output(const Cells& cells, const Totals& totals) {
  // The progress is in the store at once; only the file waits.
  waiting_ = !start_over_ && !finishing_ && others_at_work();
  if (waiting_) return;
  std::unique_ptr<Notebook> disk;
  std::error_code error;
  for (int attempt = 0; attempt < 5 && !disk && !start_over_ && fs::exists(output_, error); ++attempt) {
    try {
      disk = std::make_unique<Notebook>(Notebook::load(output_));
    } catch (const std::exception&) {
      std::this_thread::sleep_for(std::chrono::milliseconds(60));  // Jupyter may be writing it
    }
  }
  json written = disk ? disk->note(kProgress) : json();
  if (!written.is_object()) written = json::object();
  const bool same_layout = written.value("input_hash", "") == input_hash_;
  const json finished = same_layout ? written.value("cells", json::object()) : json::object();
  if (same_layout) {
    std::vector<CellState> known;
    for (std::size_t i = 0; i < original_.cell_count(); ++i) {
      CellState state;
      state.index = i;
      state.type = original_.cell_type(i);
      state.id = original_.cell_id(i);
      state.text = original_.source(i);
      known.push_back(state);
    }
    if (can_tell_cells(*disk, known)) kept_ = own_cells(*disk, known, false);
  }
  std::vector<bool> used(disk ? disk->cell_count() : 0, false);
  // The cell as it goes into the file.
  const auto merged = [&](std::size_t index, const CellState& state, const std::string& text) {
    Notebook::Json cell = original_.typed_cell(index, text);
    if (state.id.empty()) cell["metadata"][kPlace] = index;
    for (std::size_t k = 0; k < used.size(); ++k) {
      const Notebook::Json& there = disk->cell(k);
      if (used[k] || disk->cell_type(k) != state.type) continue;
      if (there.contains("metadata") && there["metadata"].contains(kPlaceholder)) continue;
      const std::string source = disk->source(k);
      const bool same_cell = !state.id.empty()                       ? disk->cell_id(k) == state.id
                             : same_layout && place_of(there) >= 0 ? place_of(there) == static_cast<long>(index)
                                                                   : source == text;
      if (!same_cell) continue;
      used[k] = true;
      const bool was_finished = finished.value(std::to_string(index), "") == "typed" && state.status == Status::typed;
      const bool older = source.size() < text.size() && text.rfind(source, 0) == 0;
      if (was_finished && !older) return there;
      if (state.type == "code" && (same_layout || source == text)) {
        if (there.contains("outputs")) cell["outputs"] = there["outputs"];
        if (there.contains("execution_count")) cell["execution_count"] = there["execution_count"];
      }
      break;
    }
    return cell;
  };

  std::vector<Notebook::Json> result;
  const auto add_kept = [&](long after) {
    for (const KeptCell& kept : kept_)
      if (kept.after == after) result.push_back(kept.cell);
  };
  add_kept(-1);
  std::size_t number = 0;
  for (std::size_t i = 0; i < original_.cell_count(); ++i) {
    const auto found = cells.find(i);
    if (found != cells.end()) {
      const CellState& state = found->second;
      if (in_scope(state)) ++number;
      const std::string text = typed_text(state);
      if (!text.empty()) {
        result.push_back(merged(i, state, text));
      } else if (placeholders_ && in_scope(state)) {
        Notebook::Json note = original_.new_cell("markdown", "*Cell " + std::to_string(number) + ": not typed yet*", state.id);
        note["metadata"][kPlaceholder] = true;
        result.push_back(note);
      }
    }
    add_kept(static_cast<long>(i));
  }
  Notebook file = original_.with_cells(std::move(result));
  const bool complete = only_repair_ && disk && same_layout && file.same_cells(*disk);
  if (!complete) {
    file.set_note(kProgress, record(cells, totals));
    file.save(output_);
  }
  written_at_ = fs::last_write_time(output_, error);
  written_size_ = fs::file_size(output_, error);
}

bool Session::is_known(const Notebook::Json& cell, const std::string& source, const CellState& known, bool by_text) {
  const std::string id = cell.value("id", "");
  if (known.id.empty() && place_of(cell) >= 0) return place_of(cell) == static_cast<long>(known.index);
  if (!id.empty() && id == known.id) return true;
  if (!id.empty() && !known.id.empty() && !by_text) return false;
  if (known.id.empty()) return blank(source);  // it has no mark, so it is the person's
  return cell.value("cell_type", "") == known.type && known.text.rfind(source, 0) == 0;
}

// Files from before version 2.2 have no marks where ids are missing.
bool Session::can_tell_cells(const Notebook& file, const std::vector<CellState>& known) {
  if (std::none_of(known.begin(), known.end(), [](const CellState& state) { return state.id.empty(); })) return true;
  for (std::size_t k = 0; k < file.cell_count(); ++k)
    if (place_of(file.cell(k)) >= 0) return true;
  return false;
}

// Cells of a typed file that come from the person, not from the original.
std::vector<Session::KeptCell> Session::own_cells(const Notebook& file, const std::vector<CellState>& known, bool by_text) {
  std::vector<KeptCell> own;
  long after = -1;
  for (std::size_t k = 0; k < file.cell_count(); ++k) {
    const Notebook::Json& cell = file.cell(k);
    const std::string source = file.source(k);
    const auto match = std::find_if(known.begin(), known.end(),
                                    [&](const CellState& state) { return is_known(cell, source, state, by_text); });
    if (match != known.end()) {
      after = std::max(after, static_cast<long>(match->index));
      continue;
    }
    if (cell.contains("metadata") && cell["metadata"].contains(kPlaceholder)) continue;
    if (after < 0 && blank(source)) continue;  // Jupyter puts an empty cell into a notebook without cells
    own.push_back({after, cell});
    if (own.back().cell.contains("metadata")) own.back().cell["metadata"].erase(kPlace);
  }
  return own;
}

void Session::complete(std::size_t index, const std::string& typed, const Totals& added) {
  if (typed != cell(index).text) throw std::runtime_error("The typed text doesn't match this cell yet");
  // Save before recording the cell as done, so a failed save can be retried.
  Cells next = cells_;
  next[index].status = Status::typed;
  next[index].position = 0;
  next[index].given.clear();
  Totals totals = totals_;
  totals.add(added);
  write_output(next, totals);
  cells_ = std::move(next);
  totals_ = totals;
  save_progress();
}

void Session::skip(std::size_t index) {
  if (cell(index).status == Status::typed) return;
  Cells next = cells_;
  next[index].status = Status::skipped;
  next[index].position = 0;
  write_output(next, totals_);
  cells_ = std::move(next);
  save_progress();
}

void Session::set_position(std::size_t index, std::int64_t position) {
  CellState& state = cell(index);
  if (state.status == Status::typed) return;
  state.position = std::max<std::int64_t>(0, position);
  if (position > 0) state.status = Status::pending;  // a skipped cell that was taken up again
}

void Session::save() {
  write_output(cells_, totals_);
  save_progress();
}

bool Session::changed_elsewhere() const {
  std::error_code error;
  const auto at = fs::last_write_time(output_, error);
  if (error || written_size_ == 0) return false;
  return at != written_at_ || fs::file_size(output_, error) != written_size_;
}

// An editor such as VS Code or Jupyter that has the file open stores results a
// moment after a cell has run. A change before that would cost the results, or
// make VS Code stop following the file.
bool Session::others_at_work() const {
  if (Clock::now() < hold_until_) return true;
  if (changed_elsewhere()) {
    std::error_code error;
    const auto age = fs::file_time_type::clock::now() - fs::last_write_time(output_, error);
    if (!error && age >= age.zero() && age < std::chrono::milliseconds(2000)) return true;
  }
  return jupyter_is_working_on(output_);
}

void Session::look_after() {
  if (waiting_ || !changed_elsewhere()) return;
  only_repair_ = true;
  try {
    write_output(cells_, totals_);
  } catch (const std::exception&) {
    // The next save will say what is wrong.
  }
  only_repair_ = false;
}

void Session::finish() {
  finishing_ = true;
  save();
}

void Session::save_progress() const { store_.save_session(output_, record(cells_, totals_)); }

json Session::record(const Cells& typed, const Totals& totals) const {
  json cells = json::object(), positions = json::object(), given = json::object(), kept = json::array();
  for (const auto& entry : typed) {
    const std::string key = std::to_string(entry.first);
    if (entry.second.status != Status::pending) cells[key] = name_of(entry.second.status);
    if (entry.second.position > 0) positions[key] = entry.second.position;
    if (!entry.second.given.empty()) given[key] = entry.second.given;
  }
  for (const KeptCell& entry : kept_) kept.push_back({{"after", entry.after}, {"cell", entry.cell.dump()}});
  return json{{"input", input_.u8string()},
              {"input_hash", input_hash_},
              {"saved_at", static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now().time_since_epoch()).count())},
              {"cells", cells},
              {"positions", positions},
              {"given", given},
              {"kept", kept},
              {"totals", totals.to_json()}};
}

std::string Session::snapshot_name(const fs::path& output) const {
  return "originals/" + fingerprint(output.u8string()) + ".json";
}

void Session::save_snapshot() const {
  json cells = json::array();
  for (const auto& entry : cells_)
    cells.push_back({{"index", entry.first}, {"type", entry.second.type}, {"id", entry.second.id}, {"text", entry.second.text}});
  store_.write(snapshot_name(output_), json{{"input_hash", input_hash_}, {"cells", cells}});
}

json Session::describe() const {
  json cells = json::array();
  for (std::size_t i = 0; i < original_.cell_count(); ++i) {
    json row{{"index", i}, {"type", original_.cell_type(i)}, {"source", original_.source(i)}};
    const auto found = cells_.find(i);
    if (found != cells_.end()) {
      row["status"] = name_of(found->second.status);
      row["position"] = found->second.position;
      row["given"] = found->second.given;
    }
    cells.push_back(row);
  }
  const std::string notice = std::exchange(notice_, "");
  return json{{"input", input_.u8string()},
              {"name", input_.filename().u8string()},
              {"outputName", output_.filename().u8string()},
              {"outputFolder", output_.parent_path().u8string()},
              {"scope", scope_},
              {"language", original_.language()},
              {"notice", notice},
              {"cells", cells},
              {"totals", totals_.to_json()}};
}
