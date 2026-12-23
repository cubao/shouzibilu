// GPL-3.0. data/keyboard-layouts.json is generated from ime-editor.js.
#include "layout.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <yyjson.h>

#include "utf8.h"

extern "C" {
extern const char sz_layouts[], sz_layouts_end[];
}

namespace szvim {
namespace {

struct DocGuard {
  yyjson_doc* doc = nullptr;
  ~DocGuard() {
    if (doc) yyjson_doc_free(doc);
  }
};

struct Binding {
  std::string code;
  std::array<std::string, 2> keys;
};

struct Layout {
  std::vector<Binding> bindings;

  Binding* Find(std::string_view code) {
    for (auto& binding : bindings) {
      if (binding.code == code) return &binding;
    }
    return nullptr;
  }

  const Binding* Find(std::string_view code) const {
    for (const auto& binding : bindings) {
      if (binding.code == code) return &binding;
    }
    return nullptr;
  }

  void Set(std::string code, std::array<std::string, 2> keys) {
    if (auto* existing = Find(code)) {
      existing->keys = std::move(keys);
    } else {
      bindings.push_back({std::move(code), std::move(keys)});
    }
  }
};

using Tables = std::map<std::string, Layout>;

std::array<std::string, 2> ParseBinding(const yyjson_val* value,
                                        const std::string& code) {
  if (!yyjson_is_arr(value) || yyjson_arr_size(value) != 2)
    throw std::invalid_argument("expected [normal, shifted] for " + code);
  std::array<std::string, 2> keys;
  for (size_t i = 0; i < 2; ++i) {
    const yyjson_val* item = yyjson_arr_get(value, i);
    if (!yyjson_is_str(item))
      throw std::invalid_argument("expected printable characters for " + code);
    auto decoded = Decode(yyjson_get_str(item));
    if (decoded.size() != 1 || decoded[0] < 32 ||
        (decoded[0] >= 127 && decoded[0] <= 159))
      throw std::invalid_argument("expected a printable character for " + code);
    keys[i] = yyjson_get_str(item);
  }
  if (code == "Space" && keys[0] != keys[1])
    throw std::invalid_argument("terminal cannot distinguish Shift+Space from Space");
  return keys;
}

Layout ParseLayout(const yyjson_val* value) {
  if (!yyjson_is_obj(value)) throw std::invalid_argument("layout must be a JSON object");
  Layout layout;
  yyjson_obj_iter iter = yyjson_obj_iter_with(value);
  yyjson_val* key = nullptr;
  while ((key = yyjson_obj_iter_next(&iter))) {
    const std::string code = yyjson_get_str(key);
    layout.Set(code, ParseBinding(yyjson_obj_iter_get_val(key), code));
  }
  return layout;
}

Tables ParseTables(const char* data, size_t size) {
  DocGuard guard;
  guard.doc = yyjson_read(data, size, 0);
  if (!guard.doc || !yyjson_is_obj(yyjson_doc_get_root(guard.doc)))
    throw std::invalid_argument("keyboard layouts must be a JSON object");
  Tables tables;
  yyjson_obj_iter iter = yyjson_obj_iter_with(yyjson_doc_get_root(guard.doc));
  yyjson_val* key = nullptr;
  while ((key = yyjson_obj_iter_next(&iter))) {
    tables.emplace(yyjson_get_str(key), ParseLayout(yyjson_obj_iter_get_val(key)));
  }
  return tables;
}

const Tables& Layouts() {
  static const Tables tables = ParseTables(sz_layouts, sz_layouts_end - sz_layouts);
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

Layout Load(const std::string& spec) {
  const auto& tables = Layouts();
  const auto id = Builtin(spec);
  if (const auto it = tables.find(id); it != tables.end()) return it->second;

  std::ifstream file(spec);
  if (!file) throw std::invalid_argument("unknown layout or unreadable file: " + spec);
  const std::string source((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
  DocGuard guard;
  guard.doc = yyjson_read(source.data(), source.size(), 0);
  if (!guard.doc) throw std::invalid_argument("invalid layout JSON: " + spec);
  const yyjson_val* overrides = yyjson_doc_get_root(guard.doc);
  if (!yyjson_is_obj(overrides) || yyjson_obj_size(overrides) == 0)
    throw std::invalid_argument("layout must be a nonempty JSON object: " + spec);

  const auto qwerty = tables.find("qwerty");
  if (qwerty == tables.end()) throw std::invalid_argument("missing built-in qwerty layout");
  Layout table = qwerty->second;
  yyjson_obj_iter iter = yyjson_obj_iter_with(overrides);
  yyjson_val* key = nullptr;
  while ((key = yyjson_obj_iter_next(&iter))) {
    const std::string code = yyjson_get_str(key);
    if (!table.Find(code)) throw std::invalid_argument("unknown keyboard key: " + code);
    table.Set(code, ParseBinding(yyjson_obj_iter_get_val(key), code));
  }
  return table;
}

std::string Dump(const Layout& layout) {
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* root = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, root);
  for (const auto& binding : layout.bindings) {
    yyjson_mut_val* pair = yyjson_mut_obj_add_arr(doc, root, binding.code.c_str());
    yyjson_mut_arr_add_strncpy(doc, pair, binding.keys[0].data(), binding.keys[0].size());
    yyjson_mut_arr_add_strncpy(doc, pair, binding.keys[1].data(), binding.keys[1].size());
  }
  size_t length = 0;
  char* data = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES |
                                      YYJSON_WRITE_NEWLINE_AT_END, &length);
  std::string result = data ? std::string(data, length) : "{}\n";
  std::free(data);
  yyjson_mut_doc_free(doc);
  return result;
}

}  // namespace

KeyboardLayout::KeyboardLayout(const std::string& spec) {
  const auto table = Load(spec);
  const auto& base = Layouts().at("qwerty");
  for (const auto& binding : base.bindings) {
    // Kitty may send just the unshifted key and the Shift modifier.
    shifted_[static_cast<unsigned char>(binding.keys[0].front())] = binding.keys[1].front();
    const auto* replacement = table.Find(binding.code);
    if (!replacement) throw std::invalid_argument("missing keyboard key: " + binding.code);
    for (int shift : {0, 1}) {
      const auto key = binding.keys[shift].front();
      keys_[static_cast<unsigned char>(key)] = replacement->keys[shift];
    }
  }
}

std::string KeyboardLayout::Export(const std::string& name) {
  const auto id = Builtin(name);
  const auto it = Layouts().find(id);
  if (it == Layouts().end()) throw std::invalid_argument("unknown built-in layout: " + name);
  return Dump(it->second);
}
}  // namespace szvim
