// GPL-3.0
#pragma once

#include "document.h"
#include "editor.h"

namespace szvim {
class Screen {
 public:
  void Draw(const Editor& editor, const Document& file, View command, View message);

 private:
  size_t top_ = 0, left_ = 0;
};
}  // namespace szvim
