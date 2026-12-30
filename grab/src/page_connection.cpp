#include "page_connection.hpp"

#include <algorithm>
#include <stdexcept>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

using nlohmann::json;

namespace {

constexpr int kSeconds = 15;
constexpr std::uint64_t kLargest = 256u * 1024u * 1024u;

[[noreturn]] void lost() { throw std::runtime_error("The connection to the AI Mode window was lost. Try again"); }

void close_socket(std::intptr_t socket) {
#ifdef _WIN32
  closesocket(static_cast<SOCKET>(socket));
#else
  close(static_cast<int>(socket));
#endif
}

}  // namespace

PageConnection::PageConnection(const std::string& address) {
  const std::string scheme = "ws://";
  const std::size_t slash = address.find('/', scheme.size());
  const std::size_t colon = address.find(':', scheme.size());
  if (address.rfind(scheme, 0) != 0 || slash == std::string::npos || colon == std::string::npos || colon > slash) lost();
  const std::string host = address.substr(scheme.size(), slash - scheme.size());
  const int port = std::stoi(address.substr(colon + 1, slash - colon - 1));

#ifdef _WIN32
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
#endif
  const auto handle = ::socket(AF_INET, SOCK_STREAM, 0);
  socket_ = static_cast<std::intptr_t>(handle);
  if (socket_ < 0) lost();
#ifdef _WIN32
  const DWORD wait = kSeconds * 1000;
#else
  const timeval wait{kSeconds, 0};
#endif
  setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));
  setsockopt(handle, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));

  sockaddr_in target{};
  target.sin_family = AF_INET;
  target.sin_port = htons(static_cast<std::uint16_t>(port));
  target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // never another computer
  try {
    if (::connect(handle, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) != 0) lost();
    send_all("GET " + address.substr(slash) + " HTTP/1.1\r\nHost: " + host +
             "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
             "Sec-WebSocket-Key: Z2hvc3QtZ3JhYi1sb2NhbA==\r\n\r\n");
    std::string head;
    while (head.size() < 16384 && (head.size() < 4 || head.compare(head.size() - 4, 4, "\r\n\r\n") != 0)) head += receive(1);
    if (head.find(" 101 ") == std::string::npos) lost();
  } catch (...) {
    close_socket(socket_);
    throw;
  }
}

PageConnection::~PageConnection() { close_socket(socket_); }

void PageConnection::send_all(const std::string& bytes) {
#ifdef MSG_NOSIGNAL
  const int flags = MSG_NOSIGNAL;
#else
  const int flags = 0;
#endif
  for (std::size_t sent = 0; sent < bytes.size();) {
    const int size = static_cast<int>(std::min<std::size_t>(bytes.size() - sent, 1 << 20));
    const auto count = ::send(static_cast<decltype(::socket(0, 0, 0))>(socket_), bytes.data() + sent, size, flags);
    if (count <= 0) lost();
    sent += static_cast<std::size_t>(count);
  }
}

std::string PageConnection::receive(std::size_t count) {
  std::string bytes(count, '\0');
  for (std::size_t done = 0; done < count;) {
    const int size = static_cast<int>(std::min<std::size_t>(count - done, 1 << 20));
    const auto got = ::recv(static_cast<decltype(::socket(0, 0, 0))>(socket_), &bytes[done], size, 0);
    if (got <= 0) lost();
    done += static_cast<std::size_t>(got);
  }
  return bytes;
}

void PageConnection::send_frame(int kind, const std::string& content) {
  std::string frame(1, static_cast<char>(0x80 | kind));
  const std::uint64_t size = content.size();
  const int extra = size < 126 ? 0 : size < 65536 ? 2 : 8;
  frame += static_cast<char>(0x80 | (extra == 0 ? static_cast<int>(size) : extra == 2 ? 126 : 127));
  for (int i = extra - 1; i >= 0; --i) frame += static_cast<char>((size >> (8 * i)) & 0xFF);
  frame += std::string(4, '\0');  // a mask is required; zeros leave the text as it is
  send_all(frame + content);
}

std::string PageConnection::receive_message() {
  std::string message;
  for (;;) {
    const std::string head = receive(2);
    const int kind = head[0] & 0x0F;
    std::uint64_t size = static_cast<unsigned char>(head[1]) & 0x7Fu;
    if (size >= 126) {
      const std::string longer = receive(size == 126 ? 2 : 8);
      size = 0;
      for (char byte : longer) size = size << 8 | static_cast<unsigned char>(byte);
    }
    if (size + message.size() > kLargest) lost();
    const std::string content = receive(static_cast<std::size_t>(size));
    if (kind == 8) lost();
    if (kind == 9) send_frame(10, content);
    if (kind > 2) continue;
    message += content;
    if (head[0] & 0x80) return message;
  }
}

json PageConnection::call(const std::string& method, const json& parameters) {
  const int id = ++last_id_;
  send_frame(1, json{{"id", id}, {"method", method}, {"params", parameters}}.dump());
  for (;;) {
    const json answer = json::parse(receive_message(), nullptr, false);
    if (!answer.is_object() || answer.value("id", 0) != id) continue;  // an event
    if (answer.contains("error")) throw std::runtime_error("The browser refused: " + answer["error"].value("message", ""));
    return answer.value("result", json::object());
  }
}
