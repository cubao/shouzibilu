// GPL-3.0. Save next to the original, then replace only a complete file.
#include "document.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace szvim {
namespace {
namespace fs = std::filesystem;

std::string Read(const std::string& path) {
  if (!fs::is_regular_file(path)) throw std::runtime_error("Not a regular file");
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("Cannot read " + path);
  std::string bytes((std::istreambuf_iterator<char>(file)), {});
  if (file.bad()) throw std::runtime_error("Read failed");
  if (bytes.find('\0') != std::string::npos) throw std::runtime_error("Not a UTF-8 text file");
  return bytes;
}

std::string Bytes(const Text& text, bool crlf, bool final_lf) {
  auto bytes = Encode(text);
  if (final_lf) bytes += '\n';
  if (!crlf) return bytes;
  std::string result;
  for (char c : bytes) {
    if (c == '\n') result += '\r';
    result += c;
  }
  return result;
}

void Save(const std::string& path, const std::string& bytes, const struct stat* previous) {
  auto tmp = path + ".szvim.XXXXXX";
  int fd = mkstemp(tmp.data());
  if (fd < 0) throw std::runtime_error(std::strerror(errno));
  try {
    size_t n = 0;
    while (n < bytes.size()) {
      auto wrote = write(fd, bytes.data() + n, bytes.size() - n);
      if (wrote < 0 && errno == EINTR) continue;
      if (wrote <= 0) throw std::runtime_error("Write failed");
      n += wrote;
    }
    if (previous && fchmod(fd, previous->st_mode & 0777) < 0)
      throw std::runtime_error("Cannot preserve file mode");
    if (fsync(fd) < 0) throw std::runtime_error(std::strerror(errno));
    int result = close(fd);
    fd = -1;
    if (result < 0) throw std::runtime_error("Close failed");
    if (previous) {
      if (rename(tmp.c_str(), path.c_str()) < 0) throw std::runtime_error(std::strerror(errno));
    } else {
      // link refuses to replace an existing destination, even if it just appeared.
      if (link(tmp.c_str(), path.c_str()) < 0) throw std::runtime_error(std::strerror(errno));
      unlink(tmp.c_str());
    }
  } catch (...) {
    if (fd >= 0) close(fd);
    unlink(tmp.c_str());
    throw;
  }
}
}  // namespace

Document::Document(const std::string& path) : path_(path) {
  if (path.empty() || !fs::exists(path)) return;
  exists_ = true;
  std::string bytes = Read(path);
  final_lf_ = !bytes.empty() && bytes.back() == '\n';
  crlf_ = bytes.find("\r\n") != std::string::npos;
  if (crlf_) {
    std::string normalized;
    for (size_t i = 0; i < bytes.size(); ++i) {
      if (bytes[i] == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') continue;
      if (bytes[i] == '\n' && (!i || bytes[i - 1] != '\r'))
        throw std::runtime_error("Mixed LF and CRLF line endings");
      normalized += bytes[i];
    }
    bytes = std::move(normalized);
  }
  if (final_lf_) bytes.pop_back();
  saved_ = Decode(bytes);
}

void Document::Write(const Text& text, const std::string& destination) {
  const auto& target = destination.empty() ? path_ : destination;
  if (target.empty()) throw std::runtime_error("No file name. Use :w path");
  bool replace = exists_ && target == path_;
  struct stat st{};
  auto path = replace ? fs::canonical(target).string() : target;
  if (replace) {
    if (stat(path.c_str(), &st) || st.st_nlink != 1 || access(path.c_str(), W_OK))
      throw std::runtime_error("Cannot replace this file. Use :w new-path");
    // Compare bytes. An originally unterminated file may now end in an
    // empty line, which would parse as a distinct final-LF flag on reopen.
    if (Read(path) != Bytes(saved_, crlf_, final_lf_))
      throw std::runtime_error("File changed on disk. Use :w new-path");
    if (text == saved_) return;
  }
  Save(path, Bytes(text, crlf_, final_lf_ && !text.empty()), replace ? &st : nullptr);
  path_ = target;
  exists_ = true;
  saved_ = text;
  if (text.empty()) final_lf_ = false;
  if (!final_lf_ && text.find('\n') == Text::npos) crlf_ = false;
}
}  // namespace szvim
