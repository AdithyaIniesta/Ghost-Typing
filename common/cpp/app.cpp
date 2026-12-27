#include "app.hpp"

#include <httplib.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "assets.hpp"
#include "platform.hpp"

namespace fs = std::filesystem;
using nlohmann::json;
using Clock = std::chrono::steady_clock;

namespace {

const char* content_type(const std::string& path) {
  const auto ends_with = [&path](const std::string& ending) {
    return path.size() >= ending.size() && path.compare(path.size() - ending.size(), ending.size(), ending) == 0;
  };
  if (ends_with(".html")) return "text/html; charset=utf-8";
  if (ends_with(".css")) return "text/css; charset=utf-8";
  if (ends_with(".js") || ends_with(".mjs")) return "text/javascript; charset=utf-8";
  return "font/woff2";
}

struct Options {
  int port = 0;  // 0 picks a free port
  bool open_browser = true;
};

class App {
 public:
  App(const Program& program, Store& store, std::unique_ptr<Project> project)
      : program_(program), store_(store), project_(std::move(project)) {
    if (project_) store_.add_recent(project_->input());
  }

  int run(const Options& options) {
    add_routes();
    const char* host = "127.0.0.1";
    const int port = options.port == 0 ? server_.bind_to_any_port(host)
                                       : (server_.bind_to_port(host, options.port) ? options.port : -1);
    if (port <= 0) throw std::runtime_error("Couldn't start on this computer: the port is already in use");
    host_ = std::string(host) + ":" + std::to_string(port);

    const std::string url = "http://" + host_ + "/?t=" + token_;
    std::cout << program_.title << " is running. It stops when you close its window.\n" << url << std::endl;

    touch();
    std::thread watcher([this] { watch(); });
    if (options.open_browser) {
      platform::open_window(url);
      platform::release_own_console();
    }
    server_.listen_after_bind();
    finished_ = true;
    watcher.join();
    return 0;
  }

 private:
  void touch() {
    last_contact_ = Clock::now().time_since_epoch().count();
    closing_ = false;
  }

  // Ends the program a moment after its window closes. A reload also reports a
  // close, but makes a new request within the grace period.
  void watch() {
    while (!finished_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      const auto silent = Clock::now().time_since_epoch() - Clock::duration(last_contact_.load());
      if ((closing_ && silent > std::chrono::seconds(3)) || silent > std::chrono::hours(12)) {
        server_.stop();
        return;
      }
    }
  }

  Project& opened() const {
    if (!project_) throw std::runtime_error("Nothing is open");
    return *project_;
  }

  // The project, if it is the part of it the window is showing.
  Project& typing(const json& body) const {
    if (!project_ || !project_->ready()) throw std::runtime_error("Nothing is open to type");
    if (body.contains("group") && body["group"].is_string() && project_->group() != body["group"].get<std::string>())
      throw std::runtime_error("Another file is open now. Reload the window");
    return *project_;
  }

  json state() const {
    json result{{"settings", store_.settings()}, {"recent", store_.recent()}, {"screen", "home"}};
    if (!program_.sample.empty()) {
      const fs::path sample = platform::program_folder() / fs::u8path(program_.sample);
      std::error_code error;
      if (fs::exists(sample, error)) result["sample"] = sample.u8string();
    }
    if (!project_ && !looking_for_original_.empty()) {
      result["screen"] = "locate";
      result["locate"] = {{"outputName", looking_for_original_.filename().u8string()},
                          {"outputFolder", looking_for_original_.parent_path().u8string()}};
    }
    if (!project_) return result;
    const json first = project_->screen_before_typing();
    if (!first.is_null()) {
      result.update(first);
    } else if (project_->ready()) {
      result["screen"] = "typing";
      result["session"] = project_->describe();
    } else if (project_->can_resume() && !wants_new_file_) {
      result["screen"] = "choice";
      result["choice"] = project_->resume_offer();
      result["choice"]["name"] = project_->input().filename().u8string();
    } else {
      const fs::path suggested = project_->suggested_output();
      result["screen"] = "create";
      result["create"] = {{"name", project_->input().filename().u8string()},
                          {"outputName", suggested.filename().u8string()},
                          {"outputFolder", suggested.parent_path().u8string()}};
    }
    return result;
  }

  // Takes over how far each unfinished cell got, then writes the output.
  void save_progress(Project& project, const json& body) {
    if (body.contains("positions") && body["positions"].is_object())
      for (const auto& item : body["positions"].items())
        project.set_position(std::stoul(item.key()), item.value().get<std::int64_t>());
    project.add(Totals::from_json(body.value("added", json::object())));
    project.save();
  }

  using Action = std::function<json(const json&)>;

  // Every change goes through here: checked, one at a time, errors as JSON.
  void on_post(const std::string& path, Action action, bool locked = true) {
    server_.Post(path, [this, action, locked](const httplib::Request& request, httplib::Response& response) {
      try {
        const json body = request.body.empty() ? json::object() : json::parse(request.body);
        std::unique_lock<std::mutex> lock(mutex_, std::defer_lock);
        if (locked) lock.lock();
        response.set_content(action(body).dump(), "application/json");
      } catch (const json::exception&) {
        response.status = 400;
        response.set_content(json{{"error", "The request couldn't be read"}}.dump(), "application/json");
      } catch (const std::exception& error) {
        response.status = 422;
        response.set_content(json{{"error", error.what()}}.dump(-1, ' ', false, json::error_handler_t::replace),
                             "application/json");
      }
    });
  }

  void add_routes() {
    server_.set_payload_max_length(256u * 1024u * 1024u);

    // Only this window may talk to the program: the address must be the local
    // one and every /api call must carry the token from the start link.
    server_.set_pre_routing_handler([this](const httplib::Request& request, httplib::Response& response) {
      response.set_header("Cache-Control", "no-store");
      response.set_header("X-Content-Type-Options", "nosniff");
      response.set_header("Referrer-Policy", "no-referrer");
      response.set_header("Content-Security-Policy",
                          "default-src 'self'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
      const bool is_api = request.path.rfind("/api/", 0) == 0;
      const std::string token =
          request.has_header("X-Token") ? request.get_header_value("X-Token") : request.get_param_value("t");
      if (request.get_header_value("Host") != host_ || (is_api && token != token_)) {
        response.status = 403;
        response.set_content("Forbidden", "text/plain");
        return httplib::Server::HandlerResponse::Handled;
      }
      if (request.path != "/api/bye") touch();
      return httplib::Server::HandlerResponse::Unhandled;
    });

    for (const Asset& asset : embedded_assets()) {
      const auto serve = [asset](const httplib::Request&, httplib::Response& response) {
        response.set_content(reinterpret_cast<const char*>(asset.data), asset.size, content_type(asset.path));
      };
      server_.Get(asset.path, serve);
      if (std::string(asset.path) == "/index.html") server_.Get("/", serve);
    }

    on_post("/api/state", [this](const json&) { return state(); });
    on_post("/api/ping", [](const json&) { return json::object(); }, false);

    // Not locked: a dialog can stay open for minutes.
    on_post("/api/browse", [this](const json&) { return json{{"path", program_.choose_input()}}; }, false);
    on_post("/api/choose-file", [this](const json& body) {
      const fs::path suggested = fs::u8path(body.value("folder", "")) / fs::u8path(body.value("name", ""));
      return json{{"path", program_.choose_output(suggested.u8string())}};
    }, false);

    on_post("/api/open", [this](const json& body) {
      const std::string text = cleaned_path(body.at("input").get<std::string>());
      if (text.empty()) throw std::runtime_error("Enter a location");
      auto opened = program_.open(fs::u8path(text), store_);
      store_.add_recent(opened->input());
      project_ = std::move(opened);
      wants_new_file_ = false;
      looking_for_original_.clear();
      return state();
    });

    // Earlier work from anywhere. "input" names the original, "here" means the
    // one that is open; otherwise the typed file itself says what it came from.
    if (program_.choose_typed) {
      on_post("/api/browse-typed", [this](const json&) { return json{{"path", program_.choose_typed()}}; }, false);
      on_post("/api/continue", [this](const json& body) {
        const std::string text = cleaned_path(body.at("output").get<std::string>());
        if (text.empty()) throw std::runtime_error("Enter a location");
        const fs::path output = fs::absolute(fs::u8path(text)).lexically_normal();
        std::error_code error;
        if (!fs::exists(output, error)) throw std::runtime_error("There is nothing at " + output.u8string());
        fs::path original;
        if (body.contains("input")) original = fs::u8path(cleaned_path(body["input"].get<std::string>()));
        else if (body.value("here", false)) original = opened().input();
        else original = program_.original_of(output, store_);
        if (original.empty()) {
          project_.reset();
          looking_for_original_ = output;
          return state();
        }
        auto opened = program_.open(original, store_);
        opened->continue_from(output);
        store_.add_recent(opened->input());
        project_ = std::move(opened);
        wants_new_file_ = false;
        looking_for_original_.clear();
        return state();
      });
    }

    on_post("/api/choose", [this](const json& body) {
      if (body.at("resume").get<bool>()) opened().resume();
      else wants_new_file_ = true;
      return state();
    });

    // Creates the place the typing is saved in. "path" comes from the Windows
    // dialog, which has already asked about replacing an existing file.
    on_post("/api/create", [this](const json& body) {
      Project& project = opened();
      if (project.ready()) throw std::runtime_error("The file for your typing is already there");
      if (body.contains("path")) {
        project.create_output(fs::u8path(body["path"].get<std::string>()), true);
        return state();
      }
      const std::string name = body.at("name").get<std::string>();
      const std::string folder = cleaned_path(body.at("folder").get<std::string>());
      if (name.empty()) throw std::runtime_error("Enter a name");
      if (folder.empty()) throw std::runtime_error("Enter a folder");
      if (!valid_file_name(name)) throw std::runtime_error("A name can't contain any of these: < > : \" / \\ | ? *");
      project.create_output(fs::u8path(folder) / fs::u8path(name), false);
      return state();
    });

    on_post("/api/complete", [this](const json& body) {
      typing(body).complete(body.at("cell").get<std::size_t>(), body.at("text").get<std::string>(),
                            Totals::from_json(body.value("added", json::object())));
      return json{{"saved", true}, {"waiting", project_->waiting()}};
    });

    on_post("/api/skip", [this](const json& body) {
      typing(body).skip(body.at("cell").get<std::size_t>());
      return json{{"saved", true}};
    });

    // Saves what has been typed so far; "quit" also ends the program.
    on_post("/api/save", [this](const json& body) {
      if (project_ && project_->ready()) save_progress(typing(body), body);
      const bool waiting = project_ && project_->ready() && project_->waiting();
      if (body.value("quit", false)) {
        if (waiting) project_->finish();
        std::thread([this] {
          std::this_thread::sleep_for(std::chrono::milliseconds(600));
          server_.stop();
        }).detach();
      }
      return json{{"saved", true}, {"waiting", waiting}};
    });

    // Asked every few seconds, and when the window gets the focus again.
    on_post("/api/look", [this](const json& body) {
      if (!project_ || !project_->ready()) return json{{"waiting", false}};
      if (body.value("back", false)) project_->came_back();
      else project_->look_after();
      return json{{"waiting", project_->waiting()}};
    });

    // Saves this file or chapter, then opens another.
    on_post("/api/group", [this](const json& body) {
      Project& project = typing(body);
      save_progress(project, body);
      project.open_group(body.at("open").get<std::string>());
      return state();
    });

    on_post("/api/restart", [this](const json& body) {
      Project& project = typing(body);
      save_progress(project, body);
      project.restart_group(body.at("open").get<std::string>());
      return state();
    });

    on_post("/api/rescope", [this](const json&) {
      if (project_ && project_->ready()) {
        project_->settings_changed();
        project_->save();
      }
      return state();
    });

    on_post("/api/home", [this](const json&) {
      project_.reset();
      wants_new_file_ = false;
      looking_for_original_.clear();
      return state();
    });

    on_post("/api/reveal", [this](const json&) {
      platform::show_in_folder(opened().file_to_show());
      return json::object();
    });

    on_post("/api/settings", [this](const json& body) {
      store_.save_settings(body);
      return json::object();
    });

    // Sent while the window closes, with anything typed since the last save.
    on_post("/api/bye", [this](const json& body) {
      closing_ = true;
      last_contact_ = Clock::now().time_since_epoch().count();
      if (project_ && project_->ready() && body.contains("positions")) save_progress(typing(body), body);
      if (project_ && project_->ready() && project_->waiting()) project_->finish();
      return json::object();
    });

    for (const auto& action : program_.actions)
      on_post("/api/" + action.first, [this, run = action.second](const json& body) {
        if (body.contains("positions")) save_progress(typing(body), body);
        run(opened(), body);
        return state();
      });
    for (const auto& question : program_.questions)
      on_post("/api/" + question.first,
              [this, run = question.second](const json& body) { return run(opened(), body); });
    for (const auto& download : program_.downloads)
      server_.Post("/api/" + download.first, [this, run = download.second](const httplib::Request&, httplib::Response& response) {
        try {
          const std::lock_guard<std::mutex> lock(mutex_);
          response.set_content(run(opened()), "application/octet-stream");
        } catch (const std::exception& error) {
          response.status = 422;
          response.set_content(json{{"error", error.what()}}.dump(-1, ' ', false, json::error_handler_t::replace),
                               "application/json");
        }
      });
  }

  const Program& program_;
  Store& store_;
  std::unique_ptr<Project> project_;
  bool wants_new_file_ = false;  // chose a new file over continuing
  fs::path looking_for_original_;  // typed work whose original has to be pointed out
  std::mutex mutex_;
  httplib::Server server_;
  std::string host_;
  const std::string token_ = platform::random_token();
  std::atomic<Clock::rep> last_contact_{0};
  std::atomic<bool> closing_{false};
  std::atomic<bool> finished_{false};
};

int parse_port(const std::string& text) {
  try {
    std::size_t used = 0;
    const int port = std::stoi(text, &used);
    if (used == text.size() && port > 0 && port < 65536) return port;
  } catch (const std::exception&) {
  }
  throw std::runtime_error("--port needs a number from 1 to 65535");
}

const char* const kOptions =
    "\nOptions:\n"
    "  --no-browser    print the address instead of opening a window\n"
    "  --port <n>      use this port instead of a free one\n"
    "  --help          show this text\n"
    "  --version       show the version\n";

}  // namespace

int run_program(const Program& program, int argc, char** argv) {
  platform::prepare_console();
  try {
    Options options;
    std::vector<std::string> paths;
    const std::vector<std::string> arguments = platform::arguments(argc, argv);
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      const std::string& argument = arguments[i];
      if (argument == "--help" || argument == "-h") {
        std::cout << program.title << " " GHOST_TYPE_VERSION "\n\n" << program.usage << kOptions;
        return EXIT_SUCCESS;
      }
      if (argument == "--version") {
        std::cout << GHOST_TYPE_VERSION << "\n";
        return EXIT_SUCCESS;
      }
      if (argument == "--no-browser") {
        options.open_browser = false;
      } else if (argument == "--port") {
        if (++i == arguments.size()) throw std::runtime_error("--port needs a number from 1 to 65535");
        options.port = parse_port(arguments[i]);
      } else if (argument.rfind("--", 0) == 0) {
        throw std::runtime_error("Unknown option " + argument + ". Run " + program.command + " --help");
      } else {
        paths.push_back(argument);
      }
    }
    if (paths.size() > 2)
      throw std::runtime_error("Give one input and at most one output. Put quotes around paths with spaces");

    Store store(platform::data_folder(program.data_folder));
    std::unique_ptr<Project> project;
    if (!paths.empty()) {
      project = program.open(fs::u8path(paths[0]), store);
      if (paths.size() == 2) project->request_output(fs::u8path(paths[1]));
    }
    return App(program, store, std::move(project)).run(options);
  } catch (const std::exception& error) {
    platform::show_error(program.title, error.what());
    return EXIT_FAILURE;
  }
}
