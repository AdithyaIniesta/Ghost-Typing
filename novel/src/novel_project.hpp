#pragma once
#include <memory>
#include <string>
#include <vector>

#include "book.hpp"
#include "grouped_project.hpp"

// A PDF novel. The window reads the PDF once and sends its text here; the
// output is a folder with one LaTeX document and its fonts.
class NovelProject : public GroupedProject {
 public:
  NovelProject(const std::filesystem::path& input, Store& store);

  nlohmann::json screen_before_typing() const override;
  std::string pdf() const { return read_file(input_); }
  void set_book(const nlohmann::json& value);

  nlohmann::json describe() const override;
  void settings_changed() override;
  void resume() override;
  void request_output(const std::filesystem::path& output) override;
  void continue_from(const std::filesystem::path& output) override;
  static std::filesystem::path original_of(const std::filesystem::path& typed, Store& store);
  std::filesystem::path file_to_show() const override;

  // The LaTeX of one part, up to a position, for the pane beside the text.
  std::string latex_preview(std::size_t part, std::int64_t position);
  // The words of every part and how far each is typed, for the highlighter.
  nlohmann::json original_text() const;
  // Adds a space inside a word of a part, or takes an added one away. The
  // letters of the original always stay. Returns the part's new text.
  nlohmann::json change_space(std::size_t part, std::int64_t position, bool add);
  // Makes the PDF. Returns {"ok": bool, "file": name, "problem": text}.
  nlohmann::json render();
  std::string rendered_pdf() const;

 protected:
  std::string output_ending() const override { return "_latex"; }
  std::string unit_name() const override { return "chapter"; }
  void make_output() override;
  void continue_output() override;
  std::vector<std::string> texts_of(const Group& group) override;
  void write_output(const Group& group, const Parts& parts) override;
  void progress_saved() override;

 private:
  bool adopt(const std::filesystem::path& output);
  void look_around();
  void name_groups();
  nlohmann::json added_spaces(std::size_t part) const;
  void use_book(const std::string& name);
  Style chosen_style() const;
  void write_document() const;
  void copy_fonts() const;
  std::filesystem::path document() const;  // the .tex file
  std::string chapter_latex(std::size_t chapter, const Parts& parts) const;

  std::string pdf_hash_;
  std::string book_name_;  // where the text of the PDF is kept
  std::unique_ptr<Book> book_;
  Style style_ = Style::words;
  std::vector<PagePart> open_parts_;
  std::filesystem::path wanted_first_;  // named on the command line, before the PDF was read
};
