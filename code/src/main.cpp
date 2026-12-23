#include "app.hpp"
#include "folder_project.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
  Program program;
  program.command = "ghost_code";
  program.title = "Ghost Code";
  program.data_folder = "data-code";
  program.sample = "sample-code";
  program.usage =
      "Type over a folder of code, file by file.\n\n"
      "  ghost_code                           open the start screen\n"
      "  ghost_code <folder> [new folder]     type a folder\n\n"
      "The new folder gets the same files, all empty. Each fills up as you type it.\n";
  program.open = [](const std::filesystem::path& input, Store& store) { return std::make_unique<FolderProject>(input, store); };
  program.choose_input = [] { return platform::choose_folder("Choose a folder of code to type"); };
  program.choose_output = [](const std::string&) { return platform::choose_folder("Choose where to put the new folder"); };
  return run_program(program, argc, argv);
}
