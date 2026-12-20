// GPL-3.0
#pragma once
#include "utf8.h"

namespace szvim {
class Document {
 public:
  explicit Document(const std::string& path);
  const std::string& path() const { return path_; }
  const Text& saved() const { return saved_; }
  void Write(const Text& text, const std::string& destination);

 private:
  std::string path_;
  Text saved_;
  bool exists_ = false, crlf_ = false, final_lf_ = true;
};
}  // namespace szvim
