// File-backed dictionary loading with an internal binary cache.
#pragma once

#include <string>

#include "dict.h"

namespace naive_pinyin {

// Load one dictionary source into an existing Dict. The source remains the
// user-facing compact text format. cache_path may be empty to disable the
// sidecar cache. Cache failures are deliberately non-fatal.
bool LoadDictFile(Dict* dict, const std::string& source_path,
                  const std::string& cache_path, std::string* error = nullptr);

}  // namespace naive_pinyin
