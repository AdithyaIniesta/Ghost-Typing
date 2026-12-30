#include "ai_window.hpp"

#include <chrono>
#include <fstream>
#include <stdexcept>
#include <thread>

#include "assets.hpp"
#include "page_connection.hpp"
#include "platform.hpp"

#include <httplib.h>

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

const char* const kNotOpen = "AI Mode isn't open. Press Ask AI Mode first, or switch on \"Take whatever I copy\".";

json pages(int port) {
  httplib::Client client("127.0.0.1", port);
  client.set_connection_timeout(1);
  client.set_read_timeout(3);
  const auto answer = client.Get("/json/list");
  if (!answer || answer->status != 200) return nullptr;
  return json::parse(answer->body, nullptr, false);
}

std::string script(const std::string& name) {
  for (const Asset& asset : embedded_assets())
    if (name == asset.path) return std::string(reinterpret_cast<const char*>(asset.data), asset.size);
  throw std::runtime_error("The program is incomplete: " + name);
}

json evaluate(PageConnection& connection, const std::string& expression) {
  const json result = connection.call("Runtime.evaluate", {{"expression", expression}, {"returnByValue", true}});
  if (result.contains("exceptionDetails")) throw std::runtime_error("The page couldn't be read. Try again when the answer is finished");
  return result.value("result", json::object()).value("value", json());
}

}  // namespace

int AiWindow::port() const {
  // The browser writes its port here. The file can be left over from last time.
  std::ifstream file(profile_ / "DevToolsActivePort");
  int number = 0;
  if (!(file >> number) || number <= 0 || number > 65535) return 0;
  return pages(number).is_array() ? number : 0;
}

void AiWindow::open(const std::string& address) {
  if (address.rfind("https://www.google.com/", 0) != 0) throw std::runtime_error("Only Google's AI Mode can be opened");
  std::error_code error;
  fs::create_directories(profile_, error);
  const bool already = port() != 0;
  if (!already) fs::remove(profile_ / "DevToolsActivePort", error);
  // With the window already open, the browser adds a tab to it.
  if (!platform::start_browser({"--user-data-dir=" + profile_.u8string(), "--remote-debugging-port=0", "--no-first-run",
                                "--no-default-browser-check", address}))
    throw std::runtime_error("Neither Edge nor Chrome was found");
  for (int i = 0; !already && i < 60; ++i) {
    if (port() != 0) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  if (!already)
    throw std::runtime_error("The browser doesn't let Ghost Grab read its page; your office may block that. Use \"Take whatever I copy\" instead");
}

std::string AiWindow::page() const {
  const int number = port();
  if (number == 0) throw std::runtime_error(kNotOpen);
  std::string best;
  int best_score = 0;
  for (const json& entry : pages(number)) {
    const std::string url = entry.value("url", "");
    if (entry.value("type", "") != "page" || url.rfind("http", 0) != 0) continue;
    // The list starts with the tab used last.
    const bool google = url.find("://www.google.") != std::string::npos;
    const int score = google && url.find("udm=50") != std::string::npos ? 3 : google ? 2 : 1;
    if (score > best_score) {
      best = entry.value("webSocketDebuggerUrl", "");
      best_score = score;
    }
  }
  if (best.empty()) throw std::runtime_error(kNotOpen);
  return best;
}

json AiWindow::read() {
  PageConnection connection(page());
  const std::string text = evaluate(connection, "(() => {" + script("/segments.js") +
                                                    "\nreturn JSON.stringify({title: document.title, "
                                                    "segments: pageSegments(document.body, true)}); })()")
                               .get<std::string>();
  return json::parse(text);
}

void AiWindow::write(const std::string& text) {
  PageConnection connection(page());
  const json found = evaluate(connection, R"js((() => {
    const boxes = [...document.querySelectorAll('textarea, [contenteditable]:not([contenteditable="false"])')].filter((box) => {
      const place = box.getBoundingClientRect(), style = getComputedStyle(box);
      return place.width > 60 && place.height > 8 && style.visibility !== "hidden" && !box.disabled && !box.readOnly;
    });
    if (!boxes.length) return false;
    const active = boxes.find((box) => box === document.activeElement);
    // The box for the next question is the lowest one.
    const box = active || boxes.sort((a, b) => b.getBoundingClientRect().top - a.getBoundingClientRect().top)[0];
    box.focus();
    if (box.select) box.select(); else getSelection().selectAllChildren(box);
    return true;
  })())js");
  if (found != json(true)) throw std::runtime_error("The question box wasn't found. Click into it in AI Mode, then try again");
  connection.call("Input.insertText", {{"text", text}});
  connection.call("Page.bringToFront", json::object());
}
