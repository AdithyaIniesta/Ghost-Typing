#include <httplib.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "ai_window.hpp"
#include "assets.hpp"
#include "clipboard.hpp"
#include "files.hpp"
#include "platform.hpp"

namespace fs = std::filesystem;
using nlohmann::json;
using Clock = std::chrono::steady_clock;

namespace {

const char* const kUsage =
    "Gets code out of Google's AI Mode with its indentation, and saves it as a clean file.\n\n"
    "  ghost_grab                 open the window\n"
    "  ghost_grab <new file>      save into this file\n\n"
    "Options:\n"
    "  --no-browser    print the address instead of opening a window\n"
    "  --port <n>      use this port instead of a free one\n"
    "  --help          show this text\n"
    "  --version       show the version\n";

const char* content_type(const fs::path& path) {
  const std::string ending = path.extension().u8string();
  if (ending == ".html") return "text/html; charset=utf-8";
  if (ending == ".css") return "text/css; charset=utf-8";
  if (ending == ".js") return "text/javascript; charset=utf-8";
  return "font/woff2";
}

// What Python says about the file, or nothing. The file is read, not run.
json check_with_python(const fs::path& file) {
  static const fs::path python = platform::find_program("python");
  if (python.empty()) return json::object();
  std::string output;
  const int code = platform::run_hidden(
      python, {"-I", "-c", "import ast,sys;ast.parse(open(sys.argv[1],encoding='utf-8').read())", file.u8string()},
      file.parent_path(), 10, output);
  if (code == 0) return {{"checked", true}};
  // Anything else is about Python itself, not about this file.
  if (output.find("SyntaxError") == std::string::npos && output.find("IndentationError") == std::string::npos &&
      output.find("TabError") == std::string::npos)
    return json::object();
  std::string where, last;
  for (std::string line : split_lines(output)) {
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    const std::size_t found = line.rfind(", line ");
    if (found != std::string::npos) where = line.substr(found + 2);
    if (!blank(line)) last = line;
  }
  return {{"checked", true}, {"check", where + ": " + last}};
}

class Grab {
 public:
  explicit Grab(fs::path file) : file_(std::move(file)), window_(platform::data_folder("grab-browser")) {}

  int run(int wanted_port, bool open_browser) {
    add_routes();
    const char* host = "127.0.0.1";
    const int port =
        wanted_port == 0 ? server_.bind_to_any_port(host) : (server_.bind_to_port(host, wanted_port) ? wanted_port : -1);
    if (port <= 0) throw std::runtime_error("Couldn't start on this computer: the port is already in use");
    host_ = std::string(host) + ":" + std::to_string(port);
    const std::string url = "http://" + host_ + "/?t=" + token_;
    std::cout << "Ghost Grab is running. It stops when you close its window.\n" << url << std::endl;
    touch();
    std::thread watcher([this] { watch(); });
    if (open_browser) {
      platform::open_window(url);
      platform::release_own_console();
    }
    server_.listen_after_bind();
    finished_ = true;
    watcher.join();
    return EXIT_SUCCESS;
  }

 private:
  void touch() {
    last_contact_ = Clock::now().time_since_epoch().count();
    closing_ = false;
  }

  // Ends the program a moment after its window closes; a reload comes back in time.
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

  json save(const json& body) {
    fs::path target = file_;
    if (target.empty() || body.value("choose", false)) {
      const std::string suggested = target.empty() ? body.value("suggested", "code.txt") : target.u8string();
      const std::string ending = fs::u8path(suggested).extension().u8string();
      const std::string chosen = platform::choose_new_file("Save the clean code", {"Code", "*" + ending}, suggested);
      if (chosen.empty()) return {{"path", ""}};
      target = fs::u8path(chosen);
    }
    write_file_atomically(target, body.at("text").get<std::string>());
    file_ = target;
    json result{{"path", target.u8string()}};
    if (body.value("python", false)) result.update(check_with_python(target));
    return result;
  }

  void on_post(const std::string& path, std::function<json(const json&)> action) {
    server_.Post(path, [this, action = std::move(action)](const httplib::Request& request, httplib::Response& response) {
      json result;
      try {
        const std::lock_guard<std::mutex> lock(mutex_);
        result = action(request.body.empty() ? json::object() : json::parse(request.body));
      } catch (const std::exception& error) {
        response.status = 422;
        result = {{"error", error.what()}};
      }
      response.set_content(result.dump(-1, ' ', false, json::error_handler_t::replace), "application/json");
    });
  }

  void add_routes() {
    server_.set_payload_max_length(64u * 1024u * 1024u);
    // Only this window may talk to the program: local address and secret token.
    server_.set_pre_routing_handler([this](const httplib::Request& request, httplib::Response& response) {
      response.set_header("Cache-Control", "no-store");
      response.set_header("X-Content-Type-Options", "nosniff");
      response.set_header("Referrer-Policy", "no-referrer");
      response.set_header("Content-Security-Policy",
                          "default-src 'self'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
      const std::string token =
          request.has_header("X-Token") ? request.get_header_value("X-Token") : request.get_param_value("t");
      if (request.get_header_value("Host") != host_ || (request.path.rfind("/api/", 0) == 0 && token != token_)) {
        response.status = 403;
        response.set_content("Forbidden", "text/plain");
        return httplib::Server::HandlerResponse::Handled;
      }
      if (request.path != "/api/bye") touch();
      return httplib::Server::HandlerResponse::Unhandled;
    });
    for (const Asset& asset : embedded_assets()) {
      const std::string path = asset.path;
      if (path == "/index.html" || path == "/typing.js") continue;  // the typing programs' window
      server_.Get(path == "/grab.html" ? "/" : path, [asset](const httplib::Request&, httplib::Response& response) {
        response.set_content(reinterpret_cast<const char*>(asset.data), asset.size, content_type(asset.path));
      });
    }
    server_.Post("/api/ping", [](const httplib::Request&, httplib::Response& response) { response.set_content("{}", "application/json"); });
    server_.Post("/api/bye", [this](const httplib::Request&, httplib::Response& response) {
      last_contact_ = Clock::now().time_since_epoch().count();
      closing_ = true;
      response.set_content("{}", "application/json");
    });
    on_post("/api/open", [this](const json& body) {
      window_.open(body.at("address").get<std::string>());
      return json::object();
    });
    on_post("/api/read", [this](const json&) { return window_.read(); });
    on_post("/api/write", [this](const json& body) {
      window_.write(body.at("text").get<std::string>());
      return json::object();
    });
    on_post("/api/clipboard", [this](const json& body) {
      const Copied copied = read_clipboard(body.value("after", std::int64_t{-1}));
      // What this program copied itself is not an answer.
      const bool own = copied.number != 0 && copied.number == own_copy_;
      return json{{"number", copied.number}, {"html", own ? "" : copied.html}, {"text", own ? "" : copied.text}};
    });
    on_post("/api/copy", [this](const json& body) {
      write_clipboard(body.at("text").get<std::string>());
      own_copy_ = read_clipboard(-1).number;
      return json::object();
    });
    on_post("/api/save", [this](const json& body) { return save(body); });
    on_post("/api/forget-file", [this](const json&) {
      file_.clear();
      return json::object();
    });
  }

  fs::path file_;  // where Save writes; empty until chosen
  AiWindow window_;
  std::int64_t own_copy_ = 0;
  std::mutex mutex_;
  httplib::Server server_;
  std::string host_;
  const std::string token_ = platform::random_token();
  std::atomic<Clock::rep> last_contact_{0};
  std::atomic<bool> closing_{false};
  std::atomic<bool> finished_{false};
};

}  // namespace

int main(int argc, char** argv) {
  platform::prepare_console();
  try {
    int port = 0;
    bool open_browser = true;
    fs::path file;
    const std::vector<std::string> arguments = platform::arguments(argc, argv);
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      const std::string& argument = arguments[i];
      if (argument == "--help" || argument == "-h") {
        std::cout << "Ghost Grab " GHOST_TYPE_VERSION "\n\n" << kUsage;
        return EXIT_SUCCESS;
      }
      if (argument == "--version") {
        std::cout << GHOST_TYPE_VERSION << "\n";
        return EXIT_SUCCESS;
      }
      if (argument == "--no-browser") {
        open_browser = false;
      } else if (argument == "--port") {
        port = i + 1 < arguments.size() ? std::atoi(arguments[++i].c_str()) : 0;
        if (port < 1 || port > 65535) throw std::runtime_error("--port needs a number from 1 to 65535");
      } else if (argument.rfind("--", 0) == 0) {
        throw std::runtime_error("Unknown option " + argument + ". Run ghost_grab --help");
      } else if (file.empty()) {
        file = fs::absolute(fs::u8path(argument));
      } else {
        throw std::runtime_error("Give one file. Put quotes around paths with spaces");
      }
    }
    if (!file.empty() && fs::exists(file))
      throw std::runtime_error("This file already exists, so it was left alone: " + file.u8string());
    return Grab(file).run(port, open_browser);
  } catch (const std::exception& error) {
    platform::show_error("Ghost Grab", error.what());
    return EXIT_FAILURE;
  }
}
