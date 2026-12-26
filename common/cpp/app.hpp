#pragma once
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "files.hpp"
#include "project.hpp"

// What makes one program different from the others.
struct Program {
  using Action = std::function<void(Project&, const nlohmann::json&)>;
  using Question = std::function<nlohmann::json(Project&, const nlohmann::json&)>;

  std::string command;      // ghost_type
  std::string title;        // Ghost Type
  std::string data_folder;  // settings and progress
  std::string sample;       // a sample beside the program, may be empty
  std::string usage;

  std::function<std::unique_ptr<Project>(const std::filesystem::path&, Store&)> open;
  std::function<std::string()> choose_input;
  std::function<std::string(const std::string&)> choose_output;

  // For "Continue earlier work". Programs without it leave these empty.
  std::function<std::string()> choose_typed;
  // What the typed file or folder was typed from. Empty if it can't be found.
  std::function<std::filesystem::path(const std::filesystem::path&, Store&)> original_of;

  // Extra buttons. An action changes something and the window is drawn again;
  // a question only returns an answer.
  std::vector<std::pair<std::string, Action>> actions;
  std::vector<std::pair<std::string, Question>> questions;
  // Files the window may read, by address. Returns the content.
  std::vector<std::pair<std::string, std::function<std::string(Project&)>>> downloads;
};

// Reads the command line, opens the window and runs until it is closed.
int run_program(const Program& program, int argc, char** argv);
