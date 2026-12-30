#pragma once
#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

// A WebSocket connection to one browser tab on this computer, speaking the
// Chrome DevTools Protocol. One call at a time.
class PageConnection {
 public:
  explicit PageConnection(const std::string& address);  // ws://127.0.0.1:port/path
  ~PageConnection();
  PageConnection(const PageConnection&) = delete;
  PageConnection& operator=(const PageConnection&) = delete;

  nlohmann::json call(const std::string& method, const nlohmann::json& parameters);

 private:
  void send_all(const std::string& bytes);
  std::string receive(std::size_t count);
  void send_frame(int kind, const std::string& content);
  std::string receive_message();

  std::intptr_t socket_ = -1;
  int last_id_ = 0;
};
