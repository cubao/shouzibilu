// GPL-3.0
#pragma once

#include "document.h"
#include "directory.h"
#include "editor.h"

namespace szvim {
class Screen {
 public:
  void Draw(const Editor& editor, const Document& file, View message);
  void Draw(const Editor& editor, const Document& file, View message, size_t tab, size_t tabs);
  void Draw(DirectoryView& directory, View message, size_t tab, size_t tabs);
  void Reset();

 private:
  size_t top_ = 0, left_ = 0;
  size_t gutter_ = 0, revision_ = 0;
};
}  // namespace szvim
