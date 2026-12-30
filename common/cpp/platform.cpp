#include "platform.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <random>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#endif

namespace fs = std::filesystem;

namespace platform {

fs::path find_program(const std::string& name) {
  const char* path = std::getenv("PATH");
  if (!path) return {};
#ifdef _WIN32
  const char separator = ';';
  const std::string file = name + ".exe";
#else
  const char separator = ':';
  const std::string file = name;
#endif
  const std::string all = path;
  std::error_code error;
  for (std::size_t start = 0; start <= all.size();) {
    const std::size_t end = std::min(all.find(separator, start), all.size());
    const fs::path candidate = fs::path(all.substr(start, end - start)) / file;
    if (end > start && fs::is_regular_file(candidate, error)) return candidate;
    start = end + 1;
  }
  return {};
}

std::string random_token() {
  static const char digits[] = "0123456789abcdef";
  std::random_device device;
  std::string token;
  for (int i = 0; i < 32; ++i) token += digits[device() & 15u];
  return token;
}

#ifdef _WIN32

namespace {

std::wstring widen(const std::string& text) {
  if (text.empty()) return L"";
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &wide[0], size);
  return wide;
}

std::string narrow(const std::wstring& wide) {
  if (wide.empty()) return "";
  const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string text(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), &text[0], size, nullptr, nullptr);
  return text;
}

bool launched(HINSTANCE result) { return reinterpret_cast<INT_PTR>(result) > 32; }

}  // namespace

std::vector<std::string> arguments(int argc, char** argv) {
  int count = 0;
  LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
  if (!wide) return std::vector<std::string>(argv + 1, argv + argc);
  std::vector<std::string> list;
  for (int i = 1; i < count; ++i) list.push_back(narrow(wide[i]));
  LocalFree(wide);
  return list;
}

void prepare_console() { SetConsoleOutputCP(CP_UTF8); }

void release_own_console() {
  DWORD processes[2];
  if (GetConsoleProcessList(processes, 2) == 1) FreeConsole();
}

void show_error(const std::string& program, const std::string& message) {
  std::cerr << program << ": " << message << std::endl;
  DWORD processes[2];
  if (GetConsoleProcessList(processes, 2) <= 1)
    MessageBoxW(nullptr, widen(message).c_str(), widen(program).c_str(), MB_OK | MB_ICONERROR);
}

fs::path data_folder(const std::string& name) {
  const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
  if (size == 0) return fs::temp_directory_path() / "ghost_type" / name;
  std::wstring value(size, L'\0');
  value.resize(GetEnvironmentVariableW(L"LOCALAPPDATA", &value[0], size));
  return fs::path(value) / "ghost_type" / name;
}

fs::path program_folder() {
  std::wstring buffer(32768, L'\0');
  buffer.resize(GetModuleFileNameW(nullptr, &buffer[0], static_cast<DWORD>(buffer.size())));
  return fs::path(buffer).parent_path();
}

namespace {

// Dialogs need COM and an owner window. The owner is invisible and always on
// top, which keeps the dialog in front of the browser window.
class DialogOwner {
 public:
  DialogOwner() : com_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"Ghost Type", WS_POPUP,
                             GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 3, 1, 1, nullptr,
                             nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
  }
  ~DialogOwner() {
    DestroyWindow(window);
    if (SUCCEEDED(com_)) CoUninitialize();
  }
  DialogOwner(const DialogOwner&) = delete;
  DialogOwner& operator=(const DialogOwner&) = delete;
  HWND window;

 private:
  HRESULT com_;
};

std::string file_dialog(bool saving, const std::string& title, const FileKind& kind, const std::string& suggested) {
  const DialogOwner owner;
  std::wstring file = widen(suggested);
  file.resize(32768, L'\0');
  const std::wstring wide_title = widen(title), pattern = widen(kind.pattern);
  std::wstring filter = widen(kind.label + " (" + kind.pattern + ")") + L'\0' + pattern + L'\0';
  if (!saving) filter += std::wstring(L"All files\0*.*\0", 14);
  filter += L'\0';
  const std::wstring extension = pattern.substr(pattern.rfind(L'.') + 1);
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = owner.window;
  dialog.lpstrFilter = filter.c_str();
  dialog.lpstrFile = &file[0];
  dialog.nMaxFile = static_cast<DWORD>(file.size());
  dialog.lpstrDefExt = extension.c_str();
  dialog.lpstrTitle = wide_title.c_str();
  dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_EXPLORER |
                 (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  const BOOL accepted = saving ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
  return accepted ? narrow(std::wstring(file.c_str())) : "";
}

}  // namespace

std::string choose_file(const std::string& title, const FileKind& kind) { return file_dialog(false, title, kind, ""); }
std::string choose_new_file(const std::string& title, const FileKind& kind, const std::string& suggested) {
  return file_dialog(true, title, kind, suggested);
}

std::string choose_folder(const std::string& title) {
  const DialogOwner owner;
  std::string chosen;
  IFileOpenDialog* dialog = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                              reinterpret_cast<void**>(&dialog))))
    return chosen;
  DWORD options = 0;
  dialog->GetOptions(&options);
  dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
  dialog->SetTitle(widen(title).c_str());
  IShellItem* item = nullptr;
  if (SUCCEEDED(dialog->Show(owner.window)) && SUCCEEDED(dialog->GetResult(&item))) {
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      chosen = narrow(path);
      CoTaskMemFree(path);
    }
    item->Release();
  }
  dialog->Release();
  return chosen;
}

int run_hidden(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& folder, int seconds,
               std::string& output) {
  std::wstring command = L"\"" + program.wstring() + L"\"";
  for (const std::string& argument : arguments) command += L" \"" + widen(argument) + L"\"";

  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE read_end = nullptr, write_end = nullptr;
  if (!CreatePipe(&read_end, &write_end, &inherit, 0)) return -1;
  SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
  HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &inherit, OPEN_EXISTING, 0, nullptr);

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = nothing;
  startup.hStdOutput = write_end;
  startup.hStdError = write_end;
  PROCESS_INFORMATION process{};
  const BOOL started = CreateProcessW(nullptr, &command[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                      folder.wstring().c_str(), &startup, &process);
  CloseHandle(write_end);
  CloseHandle(nothing);
  if (!started) {
    CloseHandle(read_end);
    return -1;
  }
  const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(seconds) * 1000;
  bool in_time = true;
  char buffer[4096];
  for (;;) {
    DWORD waiting = 0, count = 0;
    const bool open = PeekNamedPipe(read_end, nullptr, 0, nullptr, &waiting, nullptr) != 0;
    if (waiting > 0 && ReadFile(read_end, buffer, sizeof(buffer), &count, nullptr)) {
      output.append(buffer, count);
      continue;
    }
    if (!open || WaitForSingleObject(process.hProcess, 50) == WAIT_OBJECT_0) {
      // Finished: read what is still in the pipe.
      while (PeekNamedPipe(read_end, nullptr, 0, nullptr, &waiting, nullptr) && waiting > 0 &&
             ReadFile(read_end, buffer, sizeof(buffer), &count, nullptr))
        output.append(buffer, count);
      break;
    }
    if (GetTickCount64() > deadline) {
      TerminateProcess(process.hProcess, 1);
      in_time = false;
      break;
    }
  }
  WaitForSingleObject(process.hProcess, 5000);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  CloseHandle(read_end);
  return in_time ? static_cast<int>(code) : -1;
}

bool start_browser(const std::vector<std::string>& arguments) {
  std::wstring all;
  for (const std::string& argument : arguments) all += (all.empty() ? L"\"" : L" \"") + widen(argument) + L"\"";
  for (const wchar_t* browser : {L"msedge.exe", L"chrome.exe", L"brave.exe"}) {
    SHELLEXECUTEINFOW request{};
    request.cbSize = sizeof(request);
    request.fMask = SEE_MASK_FLAG_NO_UI;
    request.lpFile = browser;
    request.lpParameters = all.c_str();
    request.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&request)) return true;
  }
  return false;
}

void open_window(const std::string& url) {
  const std::wstring address = widen(url);
  // A window without tabs or address bar looks like a desktop program.
  if (start_browser({"--app=" + url})) return;
  if (!launched(ShellExecuteW(nullptr, L"open", address.c_str(), nullptr, nullptr, SW_SHOWNORMAL)))
    show_error("Ghost Type", "No browser could be opened. Open this address yourself: " + url);
}

void show_in_folder(const fs::path& file) {
  const std::wstring parameters = L"/select,\"" + file.wstring() + L"\"";
  ShellExecuteW(nullptr, L"open", L"explorer.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL);
}

#else

std::vector<std::string> arguments(int argc, char** argv) {
  return std::vector<std::string>(argv + 1, argv + argc);
}
void prepare_console() {}
void release_own_console() {}
void show_error(const std::string& program, const std::string& message) {
  std::cerr << program << ": " << message << std::endl;
}

fs::path data_folder(const std::string& name) {
  if (const char* folder = std::getenv("XDG_DATA_HOME")) return fs::path(folder) / "ghost_type" / name;
  if (const char* home = std::getenv("HOME")) return fs::path(home) / ".local/share/ghost_type" / name;
  return fs::temp_directory_path() / "ghost_type" / name;
}
fs::path program_folder() {
  std::error_code error;
  const fs::path self = fs::read_symlink("/proc/self/exe", error);
  return error ? fs::current_path() : self.parent_path();
}
std::string choose_file(const std::string&, const FileKind&) { return ""; }
std::string choose_new_file(const std::string&, const FileKind&, const std::string&) { return ""; }
std::string choose_folder(const std::string&) { return ""; }

int run_hidden(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& folder, int seconds,
               std::string& output) {
  const auto quoted = [](const std::string& text) {
    std::string result = "'";
    for (char letter : text) result += letter == '\'' ? std::string("'\\''") : std::string(1, letter);
    return result + "'";
  };
  std::string command = "cd " + quoted(folder.u8string()) + " && timeout " + std::to_string(seconds) + " " + quoted(program.u8string());
  for (const std::string& argument : arguments) command += " " + quoted(argument);
  FILE* pipe = popen((command + " 2>&1 </dev/null").c_str(), "r");
  if (!pipe) return -1;
  char buffer[4096];
  while (std::size_t count = fread(buffer, 1, sizeof(buffer), pipe)) output.append(buffer, count);
  const int status = pclose(pipe);
  return status == -1 ? -1 : (status >> 8) & 0xFF;
}

bool start_browser(const std::vector<std::string>& arguments) {
  const char* browser = std::getenv("BROWSER");
  if (!browser) return false;
  std::string command = std::string("'") + browser + "'";
  for (const std::string& argument : arguments) command += " '" + argument + "'";
  return std::system((command + " >/dev/null 2>&1 &").c_str()) == 0;
}
void open_window(const std::string& url) { std::cout << "Open " << url << std::endl; }
void show_in_folder(const fs::path& file) { std::cout << file.u8string() << std::endl; }

#endif

}  // namespace platform
