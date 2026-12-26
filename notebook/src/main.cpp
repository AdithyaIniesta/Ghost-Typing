#include "app.hpp"
#include "platform.hpp"
#include "session.hpp"

int main(int argc, char** argv) {
  const platform::FileKind notebooks{"Jupyter notebooks", "*.ipynb"};
  Program program;
  program.command = "ghost_type";
  program.title = "Ghost Type";
  program.data_folder = "data";
  program.sample = "sample.ipynb";
  program.usage =
      "Type over the text and code in a Jupyter notebook.\n\n"
      "  ghost_type                                open the start screen\n"
      "  ghost_type <input.ipynb> [output.ipynb]   type a notebook\n\n"
      "Without an output, Ghost Type asks you to create a file for your typing.\n";
  program.open = [](const std::filesystem::path& input, Store& store) { return std::make_unique<Session>(input, store); };
  program.choose_input = [notebooks] { return platform::choose_file("Choose a notebook to type", notebooks); };
  program.choose_output = [notebooks](const std::string& suggested) {
    return platform::choose_new_file("Create a file for your typing", notebooks, suggested);
  };
  program.choose_typed = [notebooks] { return platform::choose_file("Choose the notebook you typed", notebooks); };
  program.original_of = Session::original_of;
  const auto session = [](Project& project) -> Session& { return static_cast<Session&>(project); };
  program.actions = {
      {"check-changes", [session](Project& project, const nlohmann::json&) { session(project).check_for_changes(); }},
      {"apply-changes",
       [session](Project& project, const nlohmann::json& body) {
         session(project).apply_changes(body.at("removeDeleted").get<bool>());
       }},
      {"drop-changes", [session](Project& project, const nlohmann::json&) { session(project).drop_changes(); }},
  };
  return run_program(program, argc, argv);
}
