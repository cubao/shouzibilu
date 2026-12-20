// GPL-3.0. One editor per view. Only borrow the engine during dispatch:
// changing a dictionary/layout must not destroy undo, registers or the buffer.
#include <naive_pinyin/c_api.h>

#include <nlohmann/json.hpp>

#include "editor.h"

namespace szvim {
namespace {
using Json = nlohmann::json;

struct Handle {
  Editor editor;
  bool initial = true;
  std::string response;
};

// Browser selection offsets are UTF-16, unlike editor/terminal/Python positions.
size_t FromDom(View s, size_t units) {
  size_t i = 0;
  while (units && i < s.size()) {
    if (s[i] > 0xffff && --units == 0) break;
    --units;
    ++i;
  }
  return i;
}

size_t ToDom(View s, size_t pos) {
  size_t units = pos;
  for (size_t i = 0; i < pos; ++i) units += s[i] > 0xffff;
  return units;
}

void ApplyOptions(Editor& e, const Json& j) {
  auto opts = e.options();
  opts.vim = j.value("vim", opts.vim);
  opts.punct = j.value("punctStyle", opts.punct);
  if (j.contains("pagingKeys"))
    opts.paging = j["pagingKeys"].is_null() ? "" : j["pagingKeys"].get<std::string>();
  opts.line_numbers = j.value("lineNumbers", opts.line_numbers);
  opts.expand_tab = j.value("expandTab", opts.expand_tab);
  if (j.contains("mappings")) opts.mappings = j.at("mappings").get<decltype(opts.mappings)>();
  e.Configure(std::move(opts));
}

Json Dispatch(Handle& handle, Engine& engine, const Json& j) {
  auto& e = handle.editor;
  // Loading an existing textarea is not an undoable paste.
  if (handle.initial && j.contains("text")) e = Editor(Decode(j["text"].get<std::string>()));
  if (j.contains("options")) ApplyOptions(e, j.at("options"));
  if (j.contains("text") || j.contains("start")) {
    std::optional<Text> text;
    if (!handle.initial && j.contains("text")) text = Decode(j["text"].get<std::string>());
    View s = text ? View(*text) : View(e.text());
    auto a = FromDom(s, j.value("start", size_t{}));
    auto b = j.contains("end") ? FromDom(s, j["end"].get<size_t>()) : a;
    e.Sync(std::move(text), a, b, j.value("backwards", false));
  }
  handle.initial = false;
  if (j.value("cancel", false)) e.CancelComposition();
  if (j.contains("resolved")) e.ResolveMappings(j["resolved"].get<std::vector<std::string>>());
  auto rev = e.revision(), commits = e.commits();
  if (j.contains("key")) e.Key(j.at("key").get<std::string>(), engine);
  if (j.contains("paste")) e.Paste(Decode(j.at("paste").get<std::string>()));

  auto sel = e.Selection();
  const auto& c = e.composition();
  auto offset = ToDom(e.text(), sel.start);
  Json out = {{"mode", e.ModeName()},
              {"english", e.english()},
              {"start", offset},
              {"end", offset + ToDom(View(e.text()).substr(sel.start), sel.end - sel.start)},
              {"backwards", e.Reversed()},
              {"lineNumbers", e.options().line_numbers},
              {"expandTab", e.options().expand_tab},
              {"command", Encode(e.command())},
              {"message", Encode(e.message())},
              {"cursor", e.cursor() == sel.start ? offset : ToDom(e.text(), e.cursor())},
              {"composition", c.raw},
              {"caret", c.caret},
              {"path", c.split.path},
              {"page", c.page},
              {"pages", c.pages()},
              {"mappingKeys", c.mapping_keys},
              {"search", Encode(e.search())},
              {"reverse", e.backwards()},
              {"highlight", Encode(e.Highlight())},
              {"learned", commits != e.commits()}};
  auto& ranges = out["ranges"] = Json::array();
  if (e.mode() == Mode::VisualBlock) {
    size_t at = 0, units = 0;
    for (auto r : e.SelectionRanges()) {
      auto start = units + ToDom(View(e.text()).substr(at), r.start - at);
      units = start + ToDom(View(e.text()).substr(r.start), r.end - r.start);
      if (r.trim_left || r.trim_right)
        out["tabEdges"][std::to_string(ranges.size())] = {r.trim_left, r.trim_right};
      ranges.push_back({start, units});
      at = r.end;
    }
  } else if (sel.start != sel.end || e.IsVisual())
    ranges.push_back(Json::array({out["start"], out["end"]}));
  if (rev != e.revision()) out["text"] = Encode(e.text());
  auto& items = out["items"] = Json::array();
  size_t first = c.page * Composition::page_size;
  for (size_t i = first; i < c.candidates.size() && i < first + Composition::page_size; ++i)
    items.push_back(c.candidates[i].text);
  return out;
}
}  // namespace
}  // namespace szvim

void* np_editor_create() { return new szvim::Handle; }

const char* np_editor_step(void* editor, void* ctx, const char* request) {
  if (!editor || !ctx || !request) return nullptr;
  auto& h = *static_cast<szvim::Handle*>(editor);
  try {
    h.response =
        szvim::Dispatch(h, *static_cast<szvim::Engine*>(ctx), nlohmann::json::parse(request))
            .dump();
    return h.response.c_str();
  } catch (const std::exception&) {
    return nullptr;
  }
}

void np_editor_destroy(void* editor) { delete static_cast<szvim::Handle*>(editor); }
