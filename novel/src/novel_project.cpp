#include "novel_project.hpp"

#include <algorithm>
#include <ctime>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "platform.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

const char* const kReadingVersion = "1";  // raise when the PDF reader improves
const char* const kFonts[] = {"EBGaramond-Regular.ttf", "EBGaramond-Italic.ttf", "EBGaramond-Bold.ttf",
                              "EBGaramond-BoldItalic.ttf", "LICENSE-EBGaramond.txt"};

// Progress travels inside the book's folder, so the folder alone is enough to
// continue, on any PC and in any place.
const char* const kProgressFolder = "ghost_novel_progress";

json read_json(const fs::path& path) {
  try {
    json value = json::parse(read_file(path));
    if (value.is_object()) return value;
  } catch (const std::exception&) {
    // Missing or damaged.
  }
  return json::object();
}

fs::path latex_folder() { return platform::program_folder() / "latex"; }

#ifdef _WIN32
const char* const kEngine = "tectonic.exe";
#else
const char* const kEngine = "tectonic";
#endif

// The few lines of a LaTeX log that say what went wrong.
std::string problem_in(const std::string& log) {
  std::string found;
  int lines = 0;
  for (const std::string& line : split_lines(log))
    if (line.rfind("error:", 0) == 0 || line.rfind("!", 0) == 0 || line.rfind("l.", 0) == 0) {
      found += line;
      if (++lines == 6) break;
    }
  if (found.empty()) found = log.size() > 600 ? log.substr(log.size() - 600) : log;
  return without_trailing_space(found);
}

}  // namespace

NovelProject::NovelProject(const fs::path& input, Store& store) : GroupedProject(input, store) {
  std::error_code error;
  if (!fs::exists(input_, error)) throw std::runtime_error("There is no file at " + input_.u8string());
  if (fs::is_directory(input_, error)) throw std::runtime_error(input_.u8string() + " is a folder. Choose a PDF");
  const std::string bytes = read_file(input_);
  if (bytes.substr(0, 1024).find("%PDF-") == std::string::npos) throw std::runtime_error("This file isn't a PDF");
  pdf_hash_ = fingerprint(bytes);
  style_ = chosen_style();
  const std::string name = "books/" + pdf_hash_ + "-" + kReadingVersion + ".json";
  if (!can_resume()) look_around();
  if (store_.read(name).contains("chapters")) use_book(name);
}

// The PDF, the book's folder or both may have been moved since.
void NovelProject::look_around() {
  std::error_code error;
  std::int64_t newest = -1;
  fs::path found;
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path output = fs::u8path(item.key());
    if (!item.value().is_object() || !fs::is_directory(output, error)) continue;
    const std::int64_t saved_at = item.value().value("saved_at", std::int64_t{0});
    if (saved_at <= newest) continue;
    if (store_.read(storage_name_of(output) + ".json").value("book", "").rfind("books/" + pdf_hash_ + "-", 0) != 0) continue;
    newest = saved_at;
    found = output;
  }
  for (fs::directory_iterator it(input_.parent_path(), fs::directory_options::skip_permission_denied, error), end;
       !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_directory(ignored)) continue;
    const json note = read_json(it->path() / kProgressFolder / "progress.json");
    if (note.value("pdf_hash", "") != pdf_hash_) continue;
    const std::int64_t saved_at = note.value("saved_at", std::int64_t{0});
    if (saved_at <= newest) continue;
    newest = saved_at;
    found = it->path();
  }
  if (!found.empty() && adopt(found)) offer(found);
}

// Takes over the progress kept in a book's folder. False if there is none.
bool NovelProject::adopt(const fs::path& output) {
  const fs::path kept = output / kProgressFolder;
  const json note = read_json(kept / "progress.json");
  const std::string stored = storage_name_of(output) + ".json";
  if (note.contains("progress") && note["progress"].is_object()) {
    const std::string book = note["progress"].value("book", "");
    // The name comes from a file, so it may only point into the books folder.
    const std::string file = book.rfind("books/", 0) == 0 ? book.substr(6) : "";
    if (!valid_file_name(file)) return false;
    if (!store_.read(book).contains("chapters")) {
      const json text = read_json(kept / "book.json");
      if (!text.contains("chapters")) return false;
      Book::from_json(text);
      store_.write(book, text);
    }
    store_.write(stored, note["progress"]);
    return true;
  }
  if (store_.read(stored).contains("groups")) return true;
  // Folders from before version 2.1 that were moved: their record has the old place.
  std::error_code error;
  const json records = store_.sessions();
  for (const auto& item : records.items()) {
    const fs::path before = fs::u8path(item.key());
    if (before.filename() != output.filename() || fs::exists(before, error)) continue;
    const json progress = store_.read(storage_name_of(before) + ".json");
    if (!progress.contains("groups")) continue;
    store_.write(stored, progress);
    return true;
  }
  return false;
}

void NovelProject::continue_from(const fs::path& output) {
  std::error_code error;
  if (!fs::is_directory(output, error)) throw std::runtime_error(output.u8string() + " isn't a folder");
  const json note = read_json(output / kProgressFolder / "progress.json");
  if (note.contains("pdf_hash") && note["pdf_hash"] != pdf_hash_ && note.value("name", "") != input_.filename().u8string())
    throw std::runtime_error("This book was typed from " + note.value("name", "another PDF") + ". Choose that PDF");
  if (!adopt(output)) throw std::runtime_error("There is no progress in " + output.filename().u8string() + ". Choose the folder that holds your .tex file");
  const std::string book = store_.read(storage_name_of(output) + ".json").value("book", "");
  if (!note.contains("pdf_hash") && book.rfind("books/" + pdf_hash_ + "-", 0) != 0)
    throw std::runtime_error("That folder was typed from a different PDF. Choose the one it belongs to");
  if (store_.read(book).contains("chapters")) use_book(book);
  if (!book_) throw std::runtime_error("The text of this book is missing. Open the PDF first, then continue");
  offer(output);
  resume();
}

fs::path NovelProject::original_of(const fs::path& typed, Store& store) {
  const json note = read_json(typed / kProgressFolder / "progress.json");
  std::string from = note.value("pdf", "");
  if (from.empty()) from = store.session(typed).value("input", "");
  std::error_code error;
  const json records = store.sessions();
  if (from.empty())  // moved, from before version 2.1
    for (const auto& item : records.items())
      if (fs::u8path(item.key()).filename() == typed.filename() && !fs::exists(fs::u8path(item.key()), error)) from = item.value().value("input", "");
  if (from.empty()) return {};
  const fs::path pdf = fs::u8path(from);
  for (const fs::path& place : {pdf, typed.parent_path() / pdf.filename(), typed / pdf.filename()})
    if (fs::is_regular_file(place, error)) return place;
  return {};
}

void NovelProject::progress_saved() {
  if (!book_) return;
  try {
    const fs::path kept = output_ / kProgressFolder;
    std::error_code error;
    fs::create_directories(kept, error);
    if (!fs::exists(kept / "book.json", error)) write_file_atomically(kept / "book.json", store_.read(book_name_).dump());
    write_file_atomically(kept / "progress.json", json{{"about", "Ghost Novel continues your book from this file. Keep it with the .tex file."},
                                                       {"pdf", input_.u8string()},
                                                       {"name", input_.filename().u8string()},
                                                       {"pdf_hash", pdf_hash_},
                                                       {"saved_at", static_cast<std::int64_t>(std::time(nullptr))},
                                                       {"progress", progress()}}.dump(1));
  } catch (const std::exception&) {
    // The program's own copy is saved already.
  }
}

json NovelProject::original_text() const {
  json chapters = json::array();
  if (!book_) return json{{"chapters", chapters}};
  const json& groups = progress().at("groups");
  for (std::size_t i = 0; i < book_->chapters.size(); ++i) {
    const std::vector<PagePart> words = cut_chapter(book_->chapters[i], Style::words);
    const std::vector<PagePart> typed = style_ == Style::words ? words : cut_chapter(book_->chapters[i], style_);
    const json saved = groups.value(std::to_string(i), json::object());
    const json cells = saved.value("cells", json::object()), positions = saved.value("positions", json::object());
    json parts = json::array();
    for (std::size_t part = 0; part < words.size(); ++part) {
      const std::string key = std::to_string(part);
      parts.push_back({{"text", words[part].text},
                       {"done", cells.value(key, "") == "typed"},
                       {"started", beginning(typed.at(part).text, positions.value(key, std::int64_t{0}))}});
    }
    chapters.push_back(parts);
  }
  return json{{"chapters", chapters}};
}

json NovelProject::screen_before_typing() const {
  if (book_) return nullptr;
  return json{{"screen", "reading"}, {"reading", {{"name", input_.filename().u8string()}, {"stem", input_.stem().u8string()}}}};
}

void NovelProject::set_book(const json& value) {
  Book::from_json(value);  // throws if it can't be used
  const std::string name = "books/" + pdf_hash_ + "-" + kReadingVersion + ".json";
  store_.write(name, value);
  use_book(name);
  if (!wanted_first_.empty()) GroupedProject::request_output(std::exchange(wanted_first_, {}));
}

void NovelProject::use_book(const std::string& name) {
  book_ = std::make_unique<Book>(Book::from_json(store_.read(name)));
  book_name_ = name;
  name_groups();
}

void NovelProject::name_groups() {
  groups_.clear();
  for (std::size_t i = 0; i < book_->chapters.size(); ++i) {
    const std::string title = with_plain_spaces(book_->chapters[i].title);
    groups_.push_back({std::to_string(i), blank(title) ? (book_->chapters.size() == 1 ? "Text" : "Opening pages") : title, true, ""});
  }
}

Style NovelProject::chosen_style() const { return store_.setting("style", "words") == "latex" ? Style::latex : Style::words; }

// Positions count letters of what is typed, so they mean nothing in the other
// style. Finished parts stay finished.
void NovelProject::settings_changed() {
  const Style style = chosen_style();
  if (style == style_) return;
  style_ = style;
  for (auto& item : progress()["groups"].items()) item.value()["positions"] = json::object();
  progress()["style"] = style_ == Style::latex ? "latex" : "words";
  reload_group();
}

void NovelProject::make_output() {
  progress()["book"] = book_name_;
  progress()["style"] = style_ == Style::latex ? "latex" : "words";
  copy_fonts();
}

void NovelProject::resume() {
  GroupedProject::resume();
  write_document();
}

void NovelProject::request_output(const fs::path& output) {
  if (book_) GroupedProject::request_output(output);
  else wanted_first_ = output;
}

void NovelProject::continue_output() {
  const std::string book = progress().value("book", "");
  if (!book.empty() && book != book_name_ && store_.read(book).contains("chapters")) use_book(book);
  // A book goes on in the way it was typed, so half-typed parts keep their place.
  const std::string saved = progress().value("style", "words");
  if ((saved == "latex") != (style_ == Style::latex)) {
    json settings = store_.settings();
    settings["style"] = saved == "latex" ? "latex" : "words";
    store_.save_settings(settings);
    style_ = chosen_style();
  }
  copy_fonts();
}

void NovelProject::copy_fonts() const {
  std::error_code error;
  fs::create_directories(output_ / "fonts", error);
  for (const char* font : kFonts) {
    const fs::path from = latex_folder() / "fonts" / font;
    if (fs::exists(from, error) && !fs::exists(output_ / "fonts" / font, error))
      fs::copy_file(from, output_ / "fonts" / font, error);
  }
}

std::vector<std::string> NovelProject::texts_of(const Group& group) {
  std::vector<PagePart> parts = cut_chapter(book_->chapters.at(std::stoul(group.id)), style_);
  std::vector<std::string> texts;
  for (const PagePart& part : parts) texts.push_back(part.text);
  open_parts_ = std::move(parts);
  return texts;
}

fs::path NovelProject::document() const {
  fs::path name = input_.stem();
  name += ".tex";
  return output_ / name;
}

fs::path NovelProject::file_to_show() const {
  const fs::path pdf = document().replace_extension(".pdf");
  std::error_code error;
  return fs::exists(pdf, error) ? pdf : document();
}

std::string NovelProject::chapter_latex(std::size_t index, const Parts& parts) const {
  const Chapter& chapter = book_->chapters[index];
  const std::vector<PagePart> pages = cut_chapter(chapter, style_);
  std::string latex;
  for (std::size_t i = 0; i < parts.size() && i < pages.size(); ++i) {
    const std::int64_t units = parts[i].status == Status::typed ? utf16_length(pages[i].text) : parts[i].position;
    const std::string typed = latex_of(pages[i], style_, units);
    if (!typed.empty()) latex += (latex.empty() ? "" : "\n\n") + typed;
  }
  // The title comes along as soon as anything in the chapter is typed.
  if (!latex.empty() && !blank(chapter.title) && latex.rfind("\\chapter{", 0) != 0)
    latex = text_of(chapter.blocks.front(), Style::latex) + "\n\n" + latex;
  return latex;
}

void NovelProject::write_output(const Group& group, const Parts& parts) {
  progress()["latex"][group.id] = chapter_latex(std::stoul(group.id), parts);
  write_document();
}

void NovelProject::write_document() const {
  std::string body;
  std::size_t titled = 0;
  const json latex = progress().value("latex", json::object());
  for (std::size_t i = 0; i < book_->chapters.size(); ++i) {
    const std::string chapter = latex.value(std::to_string(i), "");
    if (chapter.empty()) continue;
    if (!blank(book_->chapters[i].title)) ++titled;
    body += "\n" + chapter + "\n";
  }
  // LaTeX makes no page for an empty document, so say so on one.
  if (body.empty()) body = "\n\\thispagestyle{empty}\\null\n";
  write_file_atomically(document(), document_start(*book_, titled > 1) + body + document_end());
}

std::string NovelProject::latex_preview(std::size_t part, std::int64_t position) {
  if (part >= open_parts_.size()) return "";
  return latex_of(open_parts_[part], style_, position);
}

json NovelProject::added_spaces(std::size_t part) const {
  json places = json::array();
  std::int64_t place = 0;
  for (const Block& block : open_parts_.at(part).blocks) {
    std::int64_t start = place;
    for (const Run& run : block.runs) {
      for (std::size_t at = run.text.find(kAddedSpace); at != std::string::npos; at = run.text.find(kAddedSpace, at + 3))
        places.push_back(start + utf16_length(run.text.substr(0, at)));
      start += utf16_length(run.text);
    }
    place += utf16_length(text_of(block, Style::words)) + 2;
  }
  return places;
}

json NovelProject::change_space(std::size_t part, std::int64_t position, bool add) {
  if (!book_ || style_ != Style::words || part >= open_parts_.size()) throw std::runtime_error("A space can't be added here");
  const Chapter& chapter = book_->chapters.at(std::stoul(group()));
  json book = store_.read(book_name_);
  json& entry = book.at("chapters").at(chapter.entry);
  std::int64_t place = 0;
  bool changed = false;
  for (const Block& block : open_parts_[part].blocks) {
    const std::int64_t length = utf16_length(text_of(block, Style::words));
    if (position >= place && position < place + length && block.kind != Block::Kind::scene_break) {
      std::int64_t start = place;
      for (std::size_t r = 0; r < block.runs.size() && !changed; ++r) {
        std::string text = block.runs[r].text;
        const std::int64_t size = utf16_length(text);
        if (position < start || position >= start + size) {
          start += size;
          continue;
        }
        const std::size_t at = beginning(text, position - start).size();
        if (add) text.insert(at, kAddedSpace);
        else if (text.compare(at, 3, kAddedSpace) == 0) text.erase(at, 3);
        else break;  // a space of the original stays
        if (block.entry < 0) entry["title"] = text;
        else entry["paragraphs"].at(static_cast<std::size_t>(block.entry))["runs"].at(r)["text"] = text;
        changed = true;
      }
      break;
    }
    place += length + 2;
  }
  if (!changed) throw std::runtime_error("A space can't be changed here");
  auto next = std::make_unique<Book>(Book::from_json(book));
  store_.write(book_name_, book);
  try {
    write_file_atomically(output_ / kProgressFolder / "book.json", book.dump());
  } catch (const std::exception&) {
    // The program's own copy is what counts; this one is for another PC.
  }
  book_ = std::move(next);
  name_groups();
  change_part(part, position + (add ? 1 : 0));
  return json{{"source", open_parts_.at(part).text}, {"added", added_spaces(part)}};
}

json NovelProject::describe() const {
  json result = GroupedProject::describe();
  result["style"] = style_ == Style::latex ? "latex" : "words";
  // Italics are shown while typing, and written as \emph.
  if (style_ == Style::words)
    for (std::size_t i = 0; i < open_parts_.size() && i < result["cells"].size(); ++i) {
      result["cells"][i]["added"] = added_spaces(i);
      json ranges = json::array();
      std::int64_t place = 0;
      for (const Block& block : open_parts_[i].blocks) {
        std::int64_t start = place;
        for (const Run& run : block.runs) {
          const std::int64_t end = start + utf16_length(run.text);
          if (run.italic) ranges.push_back({start, end});
          start = end;
        }
        place += utf16_length(text_of(block, Style::words)) + 2;
      }
      result["cells"][i]["italic"] = ranges;
    }
  result["document"] = document().filename().u8string();
  return result;
}

json NovelProject::render() {
  write_document();
  const fs::path source = document();
  const fs::path pdf = fs::path(source).replace_extension(".pdf");
  std::error_code error;
  std::string log;
  int result = -1;

  const fs::path engine = latex_folder() / kEngine;
  if (fs::exists(engine, error)) {
    // The LaTeX files are named without a folder: "C:\..." would be taken for
    // a web address.
    result = platform::run_hidden(engine, {"-X", "compile", "--bundle", "latex-files.zip", "--outdir", output_.u8string(), source.u8string()},
                                  latex_folder(), 300, log);
  } else {
    const fs::path installed = platform::find_program("xelatex");
    if (installed.empty())
      return json{{"ok", false}, {"problem", "The LaTeX engine is missing. Run install.bat again to add it"}};
    const fs::path work = fs::temp_directory_path() / ("ghost_novel_" + fingerprint(source.u8string()));
    fs::create_directories(work, error);
    for (int pass = 0; pass < 2; ++pass) {
      log.clear();
      result = platform::run_hidden(installed, {"-interaction=nonstopmode", "-halt-on-error", "-output-directory=" + work.u8string(), source.filename().u8string()},
                                    output_, 300, log);
      if (result != 0) break;
    }
    if (result == 0) {
      fs::copy_file(work / pdf.filename(), pdf, fs::copy_options::overwrite_existing, error);
      if (error) return json{{"ok", false}, {"problem", "Couldn't replace " + pdf.filename().u8string() + ". Close it in other programs, then try again"}};
    }
    fs::remove_all(work, error);
  }
  if (result != 0) {
    const bool locked = log.find("os error 32") != std::string::npos || log.find("os error 5") != std::string::npos;
    return json{{"ok", false},
                {"problem", locked ? "Couldn't replace " + pdf.filename().u8string() + ". Close it in other programs, then try again"
                                   : "LaTeX couldn't make the document.\n" + problem_in(log)}};
  }
  return json{{"ok", true}, {"file", pdf.filename().u8string()}};
}

std::string NovelProject::rendered_pdf() const { return read_file(document().replace_extension(".pdf")); }
