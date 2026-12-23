#include "folder_project.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <system_error>

#include "source_file.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t kLargestFile = 1024 * 1024;
constexpr std::size_t kMostFiles = 20000;

std::string lower(std::string text) {
  for (char& letter : text) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  return text;
}

// The history of version control isn't code, and an empty copy of it would
// confuse Git.
bool is_history(const fs::path& name) { return name == ".git" || name == ".hg" || name == ".svn"; }

bool inside(const fs::path& path, const fs::path& folder) {
  std::error_code error;
  for (fs::path place = path; place.has_relative_path(); place = place.parent_path())
    if (place == folder || fs::equivalent(place, folder, error)) return true;
  return false;
}

}  // namespace

FolderProject::FolderProject(const fs::path& input, Store& store) : GroupedProject(input, store) {
  std::error_code error;
  if (!fs::exists(input_, error)) throw std::runtime_error("There is no folder at " + input_.u8string());
  if (!fs::is_directory(input_, error)) throw std::runtime_error(input_.u8string() + " is a file. Choose a folder");
  scan(input_);
  if (std::none_of(groups_.begin(), groups_.end(), [](const Group& group) { return group.typable; }))
    throw std::runtime_error("This folder has no text files to type");
}

// Folders first, then files, by name: the order File Explorer shows.
void FolderProject::scan(const fs::path& folder) {
  std::vector<fs::directory_entry> entries;
  std::error_code error;
  for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
    entries.push_back(*it);
  if (error) throw std::runtime_error("Can't read the folder " + folder.u8string());
  std::sort(entries.begin(), entries.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
    std::error_code ignored;
    const bool a_folder = a.is_directory(ignored), b_folder = b.is_directory(ignored);
    if (a_folder != b_folder) return a_folder;
    return lower(a.path().filename().u8string()) < lower(b.path().filename().u8string());
  });
  for (const fs::directory_entry& entry : entries) {
    if (entry.is_symlink(error)) continue;
    const fs::path relative = entry.path().lexically_relative(input_);
    if (entry.is_directory(error)) {
      if (is_history(entry.path().filename())) continue;
      folders_.push_back(relative);
      scan(entry.path());
      continue;
    }
    if (!entry.is_regular_file(error)) continue;
    if (groups_.size() >= kMostFiles)
      throw std::runtime_error("This folder has more than 20,000 files. Choose a smaller folder inside it");
    Group group;
    group.id = relative.generic_u8string();
    group.name = relative.filename().u8string();
    const std::uintmax_t size = entry.file_size(error);
    if (error || size > kLargestFile) {
      group.typable = false;
      group.note = "Too big to type";
    } else {
      std::ifstream file(entry.path(), std::ios::binary);
      std::string start(static_cast<std::size_t>(std::min<std::uintmax_t>(size, 65536)), '\0');
      file.read(&start[0], static_cast<std::streamsize>(start.size()));
      if (!file && size > 0) {
        group.typable = false;
        group.note = "Can't be read";
      } else if (!looks_like_text(start)) {
        group.typable = false;
        group.note = "Not a text file";
      } else if (blank(start)) {
        group.typable = false;
        group.note = "Empty";
      }
    }
    groups_.push_back(group);
  }
}

void FolderProject::check_output(const fs::path& output) const {
  if (inside(output, input_))
    throw std::runtime_error("The new folder can't be inside the folder you're typing from. Choose another place");
  if (inside(input_, output))
    throw std::runtime_error("The folder you're typing from is inside that one. Choose another place");
}

// The same folders and files, with nothing in them.
void FolderProject::make_output() {
  for (const fs::path& folder : folders_) {
    std::error_code error;
    fs::create_directories(output_ / folder, error);
    if (error) throw std::runtime_error("Can't create the folder " + (output_ / folder).u8string());
  }
  for (const Group& group : groups_) {
    const fs::path path = output_ / fs::u8path(group.id);
    std::ofstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Can't create the file " + path.u8string());
  }
}

fs::path FolderProject::copy_of(const Group& group) const {
  return store_.folder() / fs::u8path(storage_name()) / (fingerprint(group.id) + ".txt");
}

std::vector<std::string> FolderProject::texts_of(const Group& group) {
  const fs::path copy = copy_of(group);
  std::error_code error;
  if (state_of(group) == "new" || !fs::exists(copy, error)) {
    const std::string bytes = read_file(input_ / fs::u8path(group.id));
    fs::create_directories(copy.parent_path(), error);
    write_file_atomically(copy, bytes);
  }
  return cut_into_parts(SourceFile::decode(read_file(copy)).text);
}

void FolderProject::forget(const Group& group) {
  std::error_code ignored;
  fs::remove(copy_of(group), ignored);
}

void FolderProject::write_output(const Group& group, const Parts& parts) {
  const std::string original = read_file(copy_of(group));
  std::string bytes;
  if (std::all_of(parts.begin(), parts.end(), [](const Part& part) { return part.status == Status::typed; })) {
    bytes = original;  // finished: exactly the original, byte for byte
  } else {
    std::string text;
    for (const Part& part : parts) {
      if (part.status == Status::typed) {
        text += part.text;
      } else if (part.position > 0) {
        const std::string typed = without_trailing_space(beginning(part.text, part.position));
        if (!typed.empty()) text += typed + "\n";
      }
    }
    bytes = SourceFile::decode(original).encode(text);
  }
  const fs::path path = output_ / fs::u8path(group.id);
  std::error_code error;
  fs::create_directories(path.parent_path(), error);
  write_file_atomically(path, bytes);
}

fs::path FolderProject::file_to_show() const { return output_ / fs::u8path(group()); }
