#pragma once
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

// The browser window with AI Mode. It is the ordinary Edge or Chrome, started
// with its own profile folder and a local debugging connection, which lets
// this program read the page. It acts only when a button is pressed.
class AiWindow {
 public:
  explicit AiWindow(std::filesystem::path profile) : profile_(std::move(profile)) {}

  void open(const std::string& address);
  // {"title": ..., "segments": [{"code": true, "text": ...}]}
  nlohmann::json read();
  // Puts text into the question box. The person sends it.
  void write(const std::string& text);

 private:
  int port() const;  // 0 if the window isn't open
  std::string page() const;

  std::filesystem::path profile_;
};
