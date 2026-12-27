#include "app.hpp"
#include "dictionary.hpp"
#include "novel_project.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
  using nlohmann::json;
  const platform::FileKind documents{"PDF documents", "*.pdf"};
  const auto novel = [](Project& project) -> NovelProject& { return static_cast<NovelProject&>(project); };
  Program program;
  program.command = "ghost_novel";
  program.title = "Ghost Novel";
  program.data_folder = "data-novel";
  program.sample = "sample.pdf";
  program.usage =
      "Type over a novel from a PDF. It is written as a LaTeX document.\n\n"
      "  ghost_novel                          open the start screen\n"
      "  ghost_novel <novel.pdf> [new folder] type a novel\n\n"
      "The new folder gets the LaTeX document, its fonts and, after Render, the PDF.\n";
  program.open = [](const std::filesystem::path& input, Store& store) { return std::make_unique<NovelProject>(input, store); };
  program.choose_input = [documents] { return platform::choose_file("Choose a novel to type", documents); };
  program.choose_output = [](const std::string&) { return platform::choose_folder("Choose where to put the new folder"); };
  program.choose_typed = [] { return platform::choose_folder("Choose the folder Ghost Novel made for your book"); };
  program.original_of = NovelProject::original_of;
  program.actions = {
      {"book", [novel](Project& project, const json& body) { novel(project).set_book(body.at("book")); }},
  };
  program.questions = {
      {"latex",
       [novel](Project& project, const json& body) {
         return json{{"latex", novel(project).latex_preview(body.at("cell").get<std::size_t>(), body.at("position").get<std::int64_t>())}};
       }},
      {"meaning", [](Project&, const json& body) { return meaning_of(body.at("word").get<std::string>()); }},
      {"space",
       [novel](Project& project, const json& body) {
         return novel(project).change_space(body.at("cell").get<std::size_t>(), body.at("position").get<std::int64_t>(),
                                            body.at("add").get<bool>());
       }},
      {"original", [novel](Project& project, const json&) { return novel(project).original_text(); }},
      {"render", [novel](Project& project, const json&) { return novel(project).render(); }},
  };
  program.downloads = {
      {"pdf", [novel](Project& project) { return novel(project).pdf(); }},
      {"rendered", [novel](Project& project) { return novel(project).rendered_pdf(); }},
  };
  return run_program(program, argc, argv);
}
