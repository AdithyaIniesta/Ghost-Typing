#include "clipboard.hpp"

#include <stdexcept>

#ifdef _WIN32
#include <windows.h>

namespace {

// Another program may be holding the clipboard for a moment.
class OpenClipboardGuard {
 public:
  OpenClipboardGuard() {
    for (int i = 0; i < 20 && !open_; ++i) {
      open_ = OpenClipboard(nullptr) != 0;
      if (!open_) Sleep(25);
    }
    if (!open_) throw std::runtime_error("Another program is using the clipboard. Copy again");
  }
  ~OpenClipboardGuard() { CloseClipboard(); }
  OpenClipboardGuard(const OpenClipboardGuard&) = delete;
  OpenClipboardGuard& operator=(const OpenClipboardGuard&) = delete;

 private:
  bool open_ = false;
};

// The "HTML Format" starts with a header giving byte positions.
std::string fragment(const std::string& data) {
  const auto position = [&data](const char* name) -> std::size_t {
    const std::size_t found = data.find(name);
    if (found == std::string::npos) return std::string::npos;
    std::size_t value = 0;
    bool any = false;
    for (std::size_t i = found + std::string(name).size(); i < data.size() && data[i] >= '0' && data[i] <= '9'; ++i) {
      value = value * 10 + static_cast<std::size_t>(data[i] - '0');
      any = true;
    }
    return any ? value : std::string::npos;
  };
  const std::size_t start = position("StartHTML:"), end = position("EndHTML:");
  if (start < end && end <= data.size()) return data.substr(start, end - start);
  const std::size_t tag = data.find('<');
  return tag == std::string::npos ? "" : data.substr(tag);
}

}  // namespace

Copied read_clipboard(std::int64_t after) {
  Copied copied;
  copied.number = static_cast<std::int64_t>(GetClipboardSequenceNumber());
  if (after < 0 || after == copied.number) return copied;
  const OpenClipboardGuard guard;
  if (HANDLE data = GetClipboardData(RegisterClipboardFormatW(L"HTML Format"))) {
    if (const char* bytes = static_cast<const char*>(GlobalLock(data))) {
      std::string all(bytes, GlobalSize(data));
      copied.html = fragment(all.substr(0, all.find('\0')));
      GlobalUnlock(data);
    }
  }
  if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
    if (const wchar_t* wide = static_cast<const wchar_t*>(GlobalLock(data))) {
      const int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
      if (size > 1) {
        copied.text.resize(static_cast<std::size_t>(size));
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, &copied.text[0], size, nullptr, nullptr);
        copied.text.pop_back();
      }
      GlobalUnlock(data);
    }
  }
  return copied;
}

void write_clipboard(const std::string& text) {
  std::string windows;  // Windows programs expect \r\n
  for (char letter : text) windows += letter == '\n' ? std::string("\r\n") : std::string(1, letter);
  const int size = MultiByteToWideChar(CP_UTF8, 0, windows.c_str(), -1, nullptr, 0);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(size) * sizeof(wchar_t));
  if (!memory) throw std::runtime_error("The text couldn't be copied");
  MultiByteToWideChar(CP_UTF8, 0, windows.c_str(), -1, static_cast<wchar_t*>(GlobalLock(memory)), size);
  GlobalUnlock(memory);
  const OpenClipboardGuard guard;
  EmptyClipboard();
  if (!SetClipboardData(CF_UNICODETEXT, memory)) {
    GlobalFree(memory);
    throw std::runtime_error("The text couldn't be copied");
  }
}

#else

Copied read_clipboard(std::int64_t) { return {}; }
void write_clipboard(const std::string&) { throw std::runtime_error("Copying works only on Windows"); }

#endif
