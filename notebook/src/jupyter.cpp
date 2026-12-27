#include "jupyter.hpp"

// First, because it brings the Windows socket headers in the right order.
#include <httplib.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "files.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr double kSettled = 2.5;  // seconds until Jupyter has surely saved

fs::path environment_folder(const char* name) {
#ifdef _WIN32
  const std::wstring wide(name, name + std::char_traits<char>::length(name));
  const DWORD size = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
  if (size == 0) return {};
  std::wstring value(size, L'\0');
  value.resize(GetEnvironmentVariableW(wide.c_str(), &value[0], size));
  return fs::path(value);
#else
  const char* value = std::getenv(name);
  return value ? fs::path(value) : fs::path();
#endif
}

// Where Jupyter leaves a note about each server that is running. It is the
// same place `jupyter server list` reads.
std::vector<fs::path> runtime_folders() {
  std::vector<fs::path> folders;
  const auto add = [&](const char* variable, const char* rest) {
    const fs::path folder = environment_folder(variable);
    if (!folder.empty()) folders.push_back(folder / rest);
  };
  add("JUPYTER_RUNTIME_DIR", "");
  add("JUPYTER_DATA_DIR", "runtime");
#ifdef _WIN32
  add("APPDATA", "jupyter/runtime");
  add("LOCALAPPDATA", "jupyter/runtime");
#else
  add("XDG_DATA_HOME", "jupyter/runtime");
  add("HOME", ".local/share/jupyter/runtime");
#endif
  return folders;
}

// Seconds since a time such as 2026-12-27T12:30:05.123456Z.
double seconds_since(const std::string& text) {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0;
  double second = 0;
  if (std::sscanf(text.c_str(), "%d-%d-%dT%d:%d:%lf", &year, &month, &day, &hour, &minute, &second) != 6) return 1e9;
  // Days since 1970, counted from March so that leap days come last.
  const int y = month <= 2 ? year - 1 : year;
  const int era = y / 400;
  const int of_era = y - era * 400;
  const int of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const long long days = era * 146097LL + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
  const double then = static_cast<double>(days) * 86400 + hour * 3600 + minute * 60 + second;
  const double now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
  return now - then;
}

}  // namespace

bool jupyter_is_working_on(const fs::path& notebook) {
  static std::set<std::string> silent;  // servers that didn't answer: they have ended
  const std::string name = notebook.filename().u8string();
  std::error_code error;
  for (const fs::path& folder : runtime_folders())
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      const std::string file = it->path().filename().u8string();
      if (file.rfind("jpserver-", 0) != 0 || it->path().extension() != ".json") continue;
      const std::string server = it->path().u8string();
      if (silent.count(server)) continue;
      try {
        const json info = json::parse(read_file(it->path()));
        const std::string url = info.value("url", "");
        const int port = info.value("port", 0);
        // Only a Jupyter on this very PC is asked.
        const bool local = url.rfind("http://localhost:", 0) == 0 || url.rfind("http://127.0.0.1:", 0) == 0;
        if (!local || port <= 0) continue;
        httplib::Client client("127.0.0.1", port);
        client.set_connection_timeout(0, 300000);
        client.set_read_timeout(0, 700000);
        const httplib::Headers headers{{"Authorization", "token " + info.value("token", "")}};
        const auto answer = client.Get(info.value("base_url", "/") + "api/sessions", headers);
        if (!answer) {
          if (answer.error() == httplib::Error::Connection || answer.error() == httplib::Error::ConnectionTimeout) silent.insert(server);
          continue;
        }
        if (answer->status != 200) continue;
        for (const json& session : json::parse(answer->body)) {
          const std::string path = session.value("path", "");
          if (path.substr(path.find_last_of("/:") + 1) != name || !session.contains("kernel") || !session["kernel"].is_object()) continue;
          const json& kernel = session["kernel"];
          if (kernel.value("execution_state", "") == "busy" || seconds_since(kernel.value("last_activity", "")) < kSettled) return true;
        }
      } catch (const std::exception&) {
        // A server that can't be understood isn't waited for.
      }
    }
  return false;
}
