#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Everything that talks to Windows directly. Each call also has a plain
// fallback so the program can be built and tested on other systems.
namespace platform {

std::vector<std::string> arguments(int argc, char** argv);  // UTF-8
void prepare_console();
void release_own_console();  // closes the console opened by a double-click
void show_error(const std::string& program, const std::string& message);
std::filesystem::path data_folder(const std::string& name);
std::filesystem::path program_folder();
// Windows dialogs. Each returns an empty text when cancelled.
struct FileKind {
  std::string label;    // "Jupyter notebooks"
  std::string pattern;  // "*.ipynb"
};
std::string choose_file(const std::string& title, const FileKind& kind);
// Asks before replacing a file.
std::string choose_new_file(const std::string& title, const FileKind& kind, const std::string& suggested);
std::string choose_folder(const std::string& title);

void open_window(const std::string& url);
// Starts Edge, or Chrome without Edge, with these arguments. False if there is neither.
bool start_browser(const std::vector<std::string>& arguments);
void show_in_folder(const std::filesystem::path& file);
std::string random_token();

// Looks for an installed program, as a terminal would. Empty if not found.
std::filesystem::path find_program(const std::string& name);

// Runs a program without a window and waits. `output` gets what it printed.
// Returns its exit code, or -1 if it couldn't start or took too long.
int run_hidden(const std::filesystem::path& program, const std::vector<std::string>& arguments,
               const std::filesystem::path& folder, int seconds, std::string& output);

}  // namespace platform
