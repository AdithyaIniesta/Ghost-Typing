#include "platform.hpp"

#include <cstdlib>
#include <iostream>
#include <random>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace platform {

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

void show_error(const std::string& message) {
  std::cerr << "ghost_type: " << message << std::endl;
  DWORD processes[2];
  if (GetConsoleProcessList(processes, 2) <= 1)
    MessageBoxW(nullptr, widen(message).c_str(), L"Ghost Type", MB_OK | MB_ICONERROR);
}

fs::path data_folder() {
  const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
  if (size == 0) return fs::temp_directory_path() / "ghost_type" / "data";
  std::wstring value(size, L'\0');
  value.resize(GetEnvironmentVariableW(L"LOCALAPPDATA", &value[0], size));
  return fs::path(value) / "ghost_type" / "data";
}

fs::path program_folder() {
  std::wstring buffer(32768, L'\0');
  buffer.resize(GetModuleFileNameW(nullptr, &buffer[0], static_cast<DWORD>(buffer.size())));
  return fs::path(buffer).parent_path();
}

namespace {

std::string file_dialog(bool saving, const std::wstring& suggested) {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  // An invisible always-on-top owner keeps the dialog in front of the browser window.
  HWND owner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"Ghost Type", WS_POPUP,
                               GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 3, 1, 1,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  ShowWindow(owner, SW_SHOW);
  SetForegroundWindow(owner);
  std::wstring file = suggested;
  file.resize(32768, L'\0');
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = owner;
  dialog.lpstrFilter = saving ? L"Jupyter notebooks (*.ipynb)\0*.ipynb\0"
                              : L"Jupyter notebooks (*.ipynb)\0*.ipynb\0All files\0*.*\0";
  dialog.lpstrFile = &file[0];
  dialog.nMaxFile = static_cast<DWORD>(file.size());
  dialog.lpstrDefExt = L"ipynb";
  dialog.lpstrTitle = saving ? L"Create a file for your typing" : L"Choose a notebook to type";
  dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_EXPLORER |
                 (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  const BOOL accepted = saving ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
  const std::string chosen = accepted ? narrow(std::wstring(file.c_str())) : "";
  DestroyWindow(owner);
  if (SUCCEEDED(com)) CoUninitialize();
  return chosen;
}

}  // namespace

std::string choose_notebook() { return file_dialog(false, L""); }
std::string choose_new_file(const std::string& suggested) { return file_dialog(true, widen(suggested)); }

void open_window(const std::string& url) {
  const std::wstring address = widen(url);
  const std::wstring as_app = L"--app=\"" + address + L"\"";
  // A window without tabs or address bar looks like a desktop program.
  for (const wchar_t* browser : {L"msedge.exe", L"chrome.exe", L"brave.exe"}) {
    SHELLEXECUTEINFOW request{};
    request.cbSize = sizeof(request);
    request.fMask = SEE_MASK_FLAG_NO_UI;
    request.lpFile = browser;
    request.lpParameters = as_app.c_str();
    request.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&request)) return;
  }
  if (!launched(ShellExecuteW(nullptr, L"open", address.c_str(), nullptr, nullptr, SW_SHOWNORMAL)))
    show_error("No browser could be opened. Open this address yourself: " + url);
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
void show_error(const std::string& message) { std::cerr << "ghost_type: " << message << std::endl; }

fs::path data_folder() {
  if (const char* folder = std::getenv("XDG_DATA_HOME")) return fs::path(folder) / "ghost_type";
  if (const char* home = std::getenv("HOME")) return fs::path(home) / ".local/share/ghost_type";
  return fs::temp_directory_path() / "ghost_type";
}
fs::path program_folder() {
  std::error_code error;
  const fs::path self = fs::read_symlink("/proc/self/exe", error);
  return error ? fs::current_path() : self.parent_path();
}
std::string choose_notebook() { return ""; }
std::string choose_new_file(const std::string&) { return ""; }
void open_window(const std::string& url) { std::cout << "Open " << url << std::endl; }
void show_in_folder(const fs::path& file) { std::cout << file.u8string() << std::endl; }

#endif

}  // namespace platform
