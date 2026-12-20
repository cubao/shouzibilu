// GPL-3.0. data/keyboard-layouts.json is generated from ime-editor.js.
#include "layout.h"

#include <fstream>
#include <nlohmann/json.hpp>

#include "utf8.h"

extern "C" {
extern const char sz_layouts[], sz_layouts_end[];
}

namespace szvim {
namespace {
using Json = nlohmann::ordered_json;

const Json& Layouts() {
  static const Json tables = Json::parse(sz_layouts, sz_layouts_end);
  return tables;
}

std::string Builtin(std::string name) {
  for (auto& ch : name)
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
  if (name == "dvorak-mod" || name == "dvorak_mod" || name == "dvorak(mod)" ||
      name == "dvorak (mod)" || name == "dvorak（mod）" || name == "dvorakmod")
    return "dvorak4tzx";
  if (name == "colmak") return "colemak";
  return name;
}

Json Load(const std::string& spec) {
  const auto& tables = Layouts();
  auto id = Builtin(spec);
  if (tables.contains(id)) return tables.at(id);

  std::ifstream file(spec);
  if (!file) throw std::invalid_argument("unknown layout or unreadable file: " + spec);
  auto overrides = Json::parse(file, nullptr, false);
  if (!overrides.is_object() || overrides.empty())
    throw std::invalid_argument("layout must be a nonempty JSON object: " + spec);
  Json table = tables.at("qwerty");
  for (auto& [code, pair] : overrides.items()) {
    if (!table.contains(code)) throw std::invalid_argument("unknown keyboard key: " + code);
    if (!pair.is_array() || pair.size() != 2)
      throw std::invalid_argument("expected [normal, shifted] for " + code);
    for (const auto& key : pair) {
      auto s = key.is_string() ? Decode(key.get<std::string>()) : Text{};
      if (s.size() != 1 || s[0] < 32 || (s[0] >= 127 && s[0] <= 159))
        throw std::invalid_argument("expected a printable character for " + code);
    }
    if (code == "Space" && pair[0] != pair[1])
      throw std::invalid_argument("terminal cannot distinguish Shift+Space from Space");
    table[code] = pair;
  }
  return table;
}
}  // namespace

KeyboardLayout::KeyboardLayout(const std::string& spec) {
  const auto table = Load(spec);
  for (const auto& [code, pair] : Layouts().at("qwerty").items()) {
    // Kitty may send just the unshifted key and the Shift modifier.
    shifted_[pair[0].get<std::string>().front()] = pair[1].get<std::string>().front();
    for (int shift : {0, 1}) {
      auto key = pair[shift].get<std::string>().front();
      keys_[static_cast<unsigned char>(key)] = table.at(code)[shift].get<std::string>();
    }
  }
}

std::string KeyboardLayout::Export(const std::string& name) {
  auto id = Builtin(name);
  if (!Layouts().contains(id)) throw std::invalid_argument("unknown built-in layout: " + name);
  return Layouts().at(id).dump(2);
}
}  // namespace szvim
