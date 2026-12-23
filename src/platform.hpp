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
void show_error(const std::string& message);
std::filesystem::path data_folder();
std::filesystem::path program_folder();
std::string choose_notebook();  // empty when cancelled
void open_window(const std::string& url);
void show_in_folder(const std::filesystem::path& file);
std::string random_token();

}  // namespace platform
