#include "source_file.hpp"

#include "files.hpp"

namespace {

bool valid_utf8(const std::string& bytes) {
  for (std::size_t i = 0; i < bytes.size();) {
    const unsigned char lead = static_cast<unsigned char>(bytes[i]);
    const std::size_t length = lead < 0x80 ? 1 : lead >= 0xC2 && lead < 0xE0 ? 2 : lead >= 0xE0 && lead < 0xF0 ? 3 : lead >= 0xF0 && lead < 0xF5 ? 4 : 0;
    if (length == 0 || i + length > bytes.size()) return false;
    for (std::size_t k = 1; k < length; ++k)
      if ((static_cast<unsigned char>(bytes[i + k]) & 0xC0) != 0x80) return false;
    if (length == 3) {
      const unsigned char second = static_cast<unsigned char>(bytes[i + 1]);
      if ((lead == 0xE0 && second < 0xA0) || (lead == 0xED && second > 0x9F)) return false;
    }
    if (length == 4) {
      const unsigned char second = static_cast<unsigned char>(bytes[i + 1]);
      if ((lead == 0xF0 && second < 0x90) || (lead == 0xF4 && second > 0x8F)) return false;
    }
    i += length;
  }
  return true;
}

}  // namespace

bool looks_like_text(const std::string& bytes) {
  std::size_t control = 0;
  for (unsigned char byte : bytes) {
    if (byte == 0) return false;
    if (byte < 32 && byte != '\t' && byte != '\n' && byte != '\r' && byte != '\f') ++control;
  }
  return control * 100 <= bytes.size();
}

SourceFile SourceFile::decode(const std::string& bytes) {
  SourceFile file;
  std::size_t start = 0;
  if (bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) {
    file.byte_order_mark = true;
    start = 3;
  }
  file.latin1 = !valid_utf8(bytes.substr(start));
  file.windows_lines = bytes.find("\r\n") != std::string::npos;
  for (std::size_t i = start; i < bytes.size(); ++i) {
    const unsigned char byte = static_cast<unsigned char>(bytes[i]);
    if (byte == '\r') {
      if (i + 1 >= bytes.size() || bytes[i + 1] != '\n') file.text += '\n';
    } else if (byte >= 0x80 && file.latin1) {
      file.text += static_cast<char>(0xC0 | byte >> 6);
      file.text += static_cast<char>(0x80 | (byte & 0x3F));
    } else {
      file.text += static_cast<char>(byte);
    }
  }
  return file;
}

std::string SourceFile::encode(const std::string& typed) const {
  std::string bytes;
  if (byte_order_mark && !typed.empty()) bytes = "\xEF\xBB\xBF";
  for (std::size_t i = 0; i < typed.size(); ++i) {
    const unsigned char byte = static_cast<unsigned char>(typed[i]);
    if (byte == '\n' && windows_lines) {
      bytes += "\r\n";
    } else if (byte >= 0xC0 && latin1 && i + 1 < typed.size()) {
      bytes += static_cast<char>((byte & 0x03) << 6 | (static_cast<unsigned char>(typed[++i]) & 0x3F));
    } else {
      bytes += static_cast<char>(byte);
    }
  }
  return bytes;
}

std::vector<std::string> cut_into_parts(const std::string& text) {
  constexpr std::size_t kShortest = 25, kLongest = 60;
  const std::vector<std::string> lines = split_lines(text);
  // A good place to cut before line i: after an empty line, and best where the
  // code is back at the left edge.
  const auto quality = [&lines](std::size_t i) {
    if (!blank(lines[i - 1]) || blank(lines[i])) return 0;
    return lines[i][0] == ' ' || lines[i][0] == '\t' ? 1 : 2;
  };
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start < lines.size()) {
    std::size_t end = lines.size();
    if (end - start > kLongest) {
      end = start + kLongest;
      int best = 0;
      for (std::size_t i = start + kShortest; i <= start + kLongest; ++i)
        if (quality(i) >= best && quality(i) > 0) {
          best = quality(i);
          end = i;
        }
    }
    std::string part;
    for (std::size_t i = start; i < end; ++i) part += lines[i];
    // Empty lines alone aren't a part.
    if (blank(part) && !parts.empty()) parts.back() += part;
    else parts.push_back(part);
    start = end;
  }
  if (parts.size() > 1 && blank(parts.front())) {
    parts[1] = parts[0] + parts[1];
    parts.erase(parts.begin());
  }
  return parts;
}
