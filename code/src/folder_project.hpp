#pragma once
#include <string>
#include <vector>

#include "grouped_project.hpp"

// A folder of code. The output is a second folder with the same files, all
// empty at first; each fills up as it is typed.
class FolderProject : public GroupedProject {
 public:
  FolderProject(const std::filesystem::path& input, Store& store);
  std::filesystem::path file_to_show() const override;

 protected:
  std::string output_ending() const override { return "_typed"; }
  std::string unit_name() const override { return "file"; }
  void check_output(const std::filesystem::path& output) const override;
  void make_output() override;
  std::vector<std::string> texts_of(const Group& group) override;
  void forget(const Group& group) override;
  void write_output(const Group& group, const Parts& parts) override;

 private:
  void scan(const std::filesystem::path& folder);
  // The file as it was when its typing began, so later edits don't mix in.
  std::filesystem::path copy_of(const Group& group) const;

  std::vector<std::filesystem::path> folders_;  // relative
};
