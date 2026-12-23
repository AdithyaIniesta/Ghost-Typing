#include "server.hpp"

#include <httplib.h>

#include <atomic>
#include <chrono>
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
  if (ends_with(".js")) return "text/javascript; charset=utf-8";
  return "font/woff2";
}

Totals totals_from(const json& body) {
  Totals totals;
  if (!body.contains("added") || !body["added"].is_object()) return totals;
  const json& added = body["added"];
  totals.keys = added.value("keys", std::int64_t{0});
  totals.errors = added.value("errors", std::int64_t{0});
  totals.characters = added.value("characters", std::int64_t{0});
  totals.milliseconds = added.value("milliseconds", std::int64_t{0});
  return totals;
}

class App {
 public:
  App(Store& store, std::unique_ptr<Session> session) : store_(store), session_(std::move(session)) {
    if (session_) store_.add_recent(session_->input());
  }

  int run(const ServerOptions& options) {
    add_routes();
    const char* host = "127.0.0.1";
    const int port = options.port == 0 ? server_.bind_to_any_port(host)
                                       : (server_.bind_to_port(host, options.port) ? options.port : -1);
    if (port <= 0) throw std::runtime_error("Couldn't start on this computer: the port is already in use");
    host_ = std::string(host) + ":" + std::to_string(port);

    const std::string url = "http://" + host_ + "/?t=" + token_;
    std::cout << "Ghost Type is running. It stops when you close its window.\n" << url << std::endl;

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

  void require_session() const {
    if (!session_ || !session_->ready()) throw std::runtime_error("No notebook is open");
  }

  json state() const {
    json result{{"settings", store_.settings()}, {"recent", store_.recent()}, {"screen", "home"}};
    const fs::path sample = platform::program_folder() / "sample.ipynb";
    std::error_code error;
    if (fs::exists(sample, error)) result["sample"] = sample.u8string();
    if (session_ && !session_->ready() && session_->can_resume() && !wants_new_file_) {
      const fs::path& output = session_->resumable_output();
      result["screen"] = "choice";
      result["choice"] = {{"name", session_->input().filename().u8string()},
                          {"outputName", output.filename().u8string()},
                          {"outputFolder", output.parent_path().u8string()},
                          {"done", session_->resumable_done()},
                          {"total", session_->cells_in_scope()}};
    } else if (session_ && !session_->ready()) {
      const fs::path suggested = session_->suggested_output();
      result["screen"] = "create";
      result["create"] = {{"name", session_->input().filename().u8string()},
                          {"outputName", suggested.filename().u8string()},
                          {"outputFolder", suggested.parent_path().u8string()}};
    } else if (session_) {
      result["screen"] = "typing";
      result["session"] = session_->describe();
    }
    return result;
  }

  // Takes over how far each unfinished cell got, then writes the output file.
  void save_progress(const json& body) {
    if (body.contains("positions") && body["positions"].is_object())
      for (const auto& item : body["positions"].items())
        session_->set_position(std::stoul(item.key()), item.value().get<std::int64_t>());
    session_->add(totals_from(body));
    session_->save();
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
    server_.set_payload_max_length(64u * 1024u * 1024u);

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

    // Not locked: the dialog can stay open for minutes.
    on_post("/api/browse", [](const json&) { return json{{"path", platform::choose_notebook()}}; }, false);

    on_post("/api/open", [this](const json& body) {
      std::string text = body.at("input").get<std::string>();
      // "Copy as path" in File Explorer adds quotes.
      if (text.size() > 1 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
      if (text.empty()) throw std::runtime_error("Enter the location of a notebook");
      auto opened = std::make_unique<Session>(fs::u8path(text), store_);
      store_.add_recent(opened->input());
      session_ = std::move(opened);
      wants_new_file_ = false;
      return state();
    });

    on_post("/api/choose", [this](const json& body) {
      if (!session_) throw std::runtime_error("No notebook is open");
      if (body.at("resume").get<bool>()) session_->resume();
      else wants_new_file_ = true;
      return state();
    });

    on_post("/api/choose-file", [](const json& body) {
      const fs::path suggested = fs::u8path(body.value("folder", "")) / fs::u8path(body.value("name", ""));
      return json{{"path", platform::choose_new_file(suggested.u8string())}};
    }, false);

    // Creates the file the typing is saved in. "path" comes from the Windows
    // dialog, which has already asked about replacing an existing file.
    on_post("/api/create", [this](const json& body) {
      if (!session_ || session_->ready()) throw std::runtime_error("No notebook is waiting for a file");
      if (body.contains("path")) {
        session_->create_output(fs::u8path(body["path"].get<std::string>()), true);
        return state();
      }
      const std::string name = body.at("name").get<std::string>();
      const std::string folder = body.at("folder").get<std::string>();
      if (name.empty()) throw std::runtime_error("Enter a file name");
      if (folder.empty()) throw std::runtime_error("Enter a folder");
      if (name.find_first_of("<>:\"/\\|?*") != std::string::npos)
        throw std::runtime_error("A file name can't contain any of these: < > : \" / \\ | ? *");
      session_->create_output(fs::u8path(folder) / fs::u8path(name), false);
      return state();
    });

    on_post("/api/complete", [this](const json& body) {
      require_session();
      session_->complete(body.at("cell").get<std::size_t>(), body.at("text").get<std::string>(), totals_from(body));
      return json{{"saved", true}};
    });

    on_post("/api/skip", [this](const json& body) {
      require_session();
      session_->skip(body.at("cell").get<std::size_t>());
      return json{{"saved", true}};
    });

    // Saves what has been typed so far; "quit" also ends the program.
    on_post("/api/save", [this](const json& body) {
      if (session_ && session_->ready()) save_progress(body);
      if (body.value("quit", false)) {
        std::thread([this] {
          std::this_thread::sleep_for(std::chrono::milliseconds(600));
          server_.stop();
        }).detach();
      }
      return json{{"saved", true}};
    });

    on_post("/api/rescope", [this](const json&) {
      if (session_) session_->read_scope();
      return state();
    });

    on_post("/api/home", [this](const json&) {
      session_.reset();
      wants_new_file_ = false;
      return state();
    });

    on_post("/api/reveal", [this](const json&) {
      require_session();
      platform::show_in_folder(session_->output());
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
      if (session_ && session_->ready() && body.contains("positions")) save_progress(body);
      return json::object();
    });
  }

  Store& store_;
  std::unique_ptr<Session> session_;
  bool wants_new_file_ = false;  // chose a new file over continuing
  std::mutex mutex_;
  httplib::Server server_;
  std::string host_;
  const std::string token_ = platform::random_token();
  std::atomic<Clock::rep> last_contact_{0};
  std::atomic<bool> closing_{false};
  std::atomic<bool> finished_{false};
};

}  // namespace

int run_server(Store& store, std::unique_ptr<Session> session, const ServerOptions& options) {
  return App(store, std::move(session)).run(options);
}
