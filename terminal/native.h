// GPL-3.0
#pragma once

#include "editor.h"

namespace szvim {
std::unique_ptr<Engine> BundledEngine(const std::string& config, bool ziranma, bool lm);
int Run(const std::vector<std::string>& args);
}  // namespace szvim
