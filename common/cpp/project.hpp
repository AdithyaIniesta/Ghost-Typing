#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

struct Totals {
  std::int64_t keys = 0;
  std::int64_t errors = 0;
  std::int64_t characters = 0;
  std::int64_t milliseconds = 0;

  void add(const Totals& more);
  nlohmann::json to_json() const;
  static Totals from_json(const nlohmann::json& value);
};

enum class Status { pending, typed, skipped };
const char* name_of(Status status);
Status status_from(const std::string& name);

// What each program knows about the thing being typed: a notebook, a folder of
// code or a novel. App (app.hpp) turns this into the window and its buttons.
class Project {
 public:
  virtual ~Project() = default;

  virtual std::filesystem::path input() const = 0;

  // False until the person has created or picked the place to save in.
  virtual bool ready() const = 0;
  // A screen that has to come first, as {"screen": name, name: {...}}, or null.
  virtual nlohmann::json screen_before_typing() const { return nullptr; }

  virtual bool can_resume() const = 0;
  virtual nlohmann::json resume_offer() const = 0;  // outputName, outputFolder, text
  virtual void resume() = 0;
  virtual std::filesystem::path suggested_output() const = 0;
  virtual void create_output(const std::filesystem::path& output, bool replace) = 0;
  // An output named on the command line: continued or created if possible.
  virtual void request_output(const std::filesystem::path& output) = 0;
  // Continues earlier work the person pointed at, wherever it is now.
  virtual void continue_from(const std::filesystem::path&) {}

  virtual nlohmann::json describe() const = 0;
  // Bigger projects are typed one group (a file, a chapter) at a time.
  virtual std::string group() const { return ""; }
  virtual void open_group(const std::string&) {}
  virtual void restart_group(const std::string&) {}  // empties it, to type it again
  virtual void settings_changed() {}

  virtual void complete(std::size_t cell, const std::string& typed, const Totals& added) = 0;
  virtual void skip(std::size_t cell) = 0;
  virtual void set_position(std::size_t cell, std::int64_t position) = 0;
  virtual void add(const Totals& added) = 0;
  virtual void save() = 0;
  // True if the file has to wait for another program. Save again in a moment.
  virtual bool waiting() const { return false; }
  // The person came back from another window, where they may have changed the file.
  virtual void came_back() {}
  // Another program may have written the file. Puts back what is missing in it.
  virtual void look_after() {}
  virtual void finish() {}  // the program ends: write what still waits

  virtual std::filesystem::path file_to_show() const = 0;
};
