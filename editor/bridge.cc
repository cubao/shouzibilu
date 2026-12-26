// GPL-3.0. One editor per view. Only borrow the engine during dispatch:
// changing a dictionary/layout must not destroy undo, registers or the buffer.
#include <naive_pinyin/c_api.h>

#include <cstdlib>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <yyjson.h>

#include "editor.h"

namespace szvim {
namespace {

struct DocGuard {
  yyjson_doc* doc = nullptr;
  ~DocGuard() {
    if (doc) yyjson_doc_free(doc);
  }
};

const yyjson_val* Field(const yyjson_val* object, const char* name) {
  return object && yyjson_is_obj(object) ? yyjson_obj_get(object, name) : nullptr;
}

bool HasField(const yyjson_val* object, const char* name) {
  return Field(object, name) != nullptr;
}

std::string StringValue(const yyjson_val* value, const char* field) {
  if (!value || !yyjson_is_str(value))
    throw std::invalid_argument(std::string(field) + " must be a string");
  return yyjson_get_str(value);
}

bool BoolValue(const yyjson_val* value, bool fallback, const char* field) {
  if (!value) return fallback;
  if (!yyjson_is_bool(value))
    throw std::invalid_argument(std::string(field) + " must be a boolean");
  return yyjson_get_bool(value);
}

size_t SizeValue(const yyjson_val* value, const char* field) {
  if (!value || !yyjson_is_num(value) || yyjson_get_num(value) < 0 ||
      yyjson_get_num(value) != std::trunc(yyjson_get_num(value)))
    throw std::invalid_argument(std::string(field) + " must be a non-negative integer");
  return static_cast<size_t>(yyjson_get_num(value));
}

std::string WriteJson(yyjson_mut_doc* doc) {
  if (!doc) return "{}";
  size_t length = 0;
  char* data = yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &length);
  std::string result = data ? std::string(data, length) : "{}";
  std::free(data);
  yyjson_mut_doc_free(doc);
  return result;
}

void ApplyOptions(Editor& editor, const yyjson_val* value) {
  if (!yyjson_is_obj(value)) throw std::invalid_argument("options must be an object");
  auto options = editor.options();
  options.vim = BoolValue(Field(value, "vim"), options.vim, "vim");
  // `punctStyle` is the public browser/npm spelling. `punct` remains accepted
  // for the native bridge and older callers.
  const auto* punct = Field(value, "punctStyle");
  if (!punct) punct = Field(value, "punct");
  if (punct) options.punct = StringValue(punct, "punctStyle");
  if (const auto* paging = Field(value, "pagingKeys")) {
    options.paging = yyjson_is_null(paging) ? "" : StringValue(paging, "pagingKeys");
    // Both legacy browser preferences enabled both pairs. Native settings
    // specify exactly which keys to bind.
    if (options.paging == ",." || options.paging == "[]") options.paging = kDefaultPagingKeys;
  }
  options.line_numbers = BoolValue(Field(value, "lineNumbers"), options.line_numbers, "lineNumbers");
  options.expand_tab = BoolValue(Field(value, "expandTab"), options.expand_tab, "expandTab");
  if (const auto* mappings = Field(value, "mappings")) {
    if (!yyjson_is_obj(mappings)) throw std::invalid_argument("mappings must be an object");
    options.mappings.clear();
    yyjson_obj_iter iter = yyjson_obj_iter_with(mappings);
    yyjson_val* key = nullptr;
    while ((key = yyjson_obj_iter_next(&iter))) {
      options.mappings[yyjson_get_str(key)] =
          StringValue(yyjson_obj_iter_get_val(key), "mapping value");
    }
  }
  editor.Configure(std::move(options));
}

std::vector<std::string> StringArray(const yyjson_val* value, const char* field) {
  if (!yyjson_is_arr(value)) throw std::invalid_argument(std::string(field) + " must be an array");
  std::vector<std::string> result;
  yyjson_arr_iter iter = yyjson_arr_iter_with(value);
  yyjson_val* item = nullptr;
  while ((item = yyjson_arr_iter_next(&iter))) result.push_back(StringValue(item, field));
  return result;
}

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

std::string Dispatch(Handle& handle, Engine& engine, const yyjson_val* request) {
  if (!yyjson_is_obj(request)) throw std::invalid_argument("editor request must be an object");
  auto& editor = handle.editor;
  if (handle.initial && HasField(request, "text"))
    editor = Editor(Decode(StringValue(Field(request, "text"), "text")));
  if (const auto* options = Field(request, "options")) ApplyOptions(editor, options);
  if (HasField(request, "text") || HasField(request, "start")) {
    std::optional<Text> text;
    if (!handle.initial && HasField(request, "text"))
      text = Decode(StringValue(Field(request, "text"), "text"));
    View view = text ? View(*text) : View(editor.text());
    const size_t start = HasField(request, "start")
                             ? SizeValue(Field(request, "start"), "start")
                             : 0;
    const size_t end = HasField(request, "end")
                          ? SizeValue(Field(request, "end"), "end")
                          : start;
    editor.Sync(std::move(text), FromDom(view, start), FromDom(view, end),
                BoolValue(Field(request, "backwards"), false, "backwards"));
  }
  handle.initial = false;
  if (BoolValue(Field(request, "cancel"), false, "cancel")) editor.CancelComposition();
  if (const auto* resolved = Field(request, "resolved"))
    editor.ResolveMappings(StringArray(resolved, "resolved"));
  const auto revision = editor.revision();
  const auto commits = editor.commits();
  if (const auto* key = Field(request, "key")) editor.Key(StringValue(key, "key"), engine);
  if (const auto* paste = Field(request, "paste"))
    editor.Paste(Decode(StringValue(paste, "paste")));

  const auto selection = editor.Selection();
  const auto& composition = editor.composition();
  const auto offset = ToDom(editor.text(), selection.start);
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* output = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, output);
  yyjson_mut_obj_add_str(doc, output, "mode", editor.ModeName());
  yyjson_mut_obj_add_bool(doc, output, "english", editor.english());
  yyjson_mut_obj_add_uint(doc, output, "start", offset);
  yyjson_mut_obj_add_uint(doc, output, "end",
                          offset + ToDom(View(editor.text()).substr(selection.start),
                                         selection.end - selection.start));
  yyjson_mut_obj_add_bool(doc, output, "backwards", editor.Reversed());
  yyjson_mut_obj_add_bool(doc, output, "lineNumbers", editor.options().line_numbers);
  yyjson_mut_obj_add_bool(doc, output, "expandTab", editor.options().expand_tab);
  const std::string command = Encode(editor.command());
  const std::string message = Encode(editor.message());
  yyjson_mut_obj_add_strncpy(doc, output, "command", command.data(), command.size());
  yyjson_mut_obj_add_strncpy(doc, output, "message", message.data(), message.size());
  yyjson_mut_obj_add_uint(doc, output, "cursor",
                          editor.cursor() == selection.start
                              ? offset
                              : ToDom(editor.text(), editor.cursor()));
  yyjson_mut_obj_add_strncpy(doc, output, "composition", composition.raw.data(), composition.raw.size());
  yyjson_mut_obj_add_uint(doc, output, "caret", composition.caret);
  yyjson_mut_val* path = yyjson_mut_obj_add_arr(doc, output, "path");
  for (int point : composition.split.path) yyjson_mut_arr_add_int(doc, path, point);
  yyjson_mut_obj_add_uint(doc, output, "page", composition.page);
  yyjson_mut_obj_add_uint(doc, output, "pages", composition.pages());
  yyjson_mut_val* mapping_keys = yyjson_mut_obj_add_arr(doc, output, "mappingKeys");
  for (const auto& key : composition.mapping_keys)
    yyjson_mut_arr_add_strncpy(doc, mapping_keys, key.data(), key.size());
  const std::string search = Encode(editor.search());
  yyjson_mut_obj_add_strncpy(doc, output, "search", search.data(), search.size());
  yyjson_mut_obj_add_bool(doc, output, "reverse", editor.backwards());
  const std::string highlight = Encode(editor.Highlight());
  yyjson_mut_obj_add_strncpy(doc, output, "highlight", highlight.data(), highlight.size());
  yyjson_mut_obj_add_bool(doc, output, "learned", commits != editor.commits());

  yyjson_mut_val* ranges = yyjson_mut_obj_add_arr(doc, output, "ranges");
  yyjson_mut_val* tab_edges = nullptr;
  if (editor.mode() == Mode::VisualBlock) {
    size_t at = 0, units = 0;
    for (const auto& range : editor.SelectionRanges()) {
      const auto start = units + ToDom(View(editor.text()).substr(at), range.start - at);
      units = start + ToDom(View(editor.text()).substr(range.start), range.end - range.start);
      if (range.trim_left || range.trim_right) {
        if (!tab_edges) tab_edges = yyjson_mut_obj_add_obj(doc, output, "tabEdges");
        const std::string index = std::to_string(yyjson_mut_arr_size(ranges));
        yyjson_mut_val* edge = yyjson_mut_obj_add_arr(doc, tab_edges, index.c_str());
        yyjson_mut_arr_add_uint(doc, edge, range.trim_left);
        yyjson_mut_arr_add_uint(doc, edge, range.trim_right);
      }
      yyjson_mut_val* pair = yyjson_mut_arr_add_arr(doc, ranges);
      yyjson_mut_arr_add_uint(doc, pair, start);
      yyjson_mut_arr_add_uint(doc, pair, units);
      at = range.end;
    }
  } else if (selection.start != selection.end || editor.IsVisual()) {
    yyjson_mut_val* pair = yyjson_mut_arr_add_arr(doc, ranges);
    yyjson_mut_arr_add_uint(doc, pair, offset);
    yyjson_mut_arr_add_uint(doc, pair,
                            offset + ToDom(View(editor.text()).substr(selection.start),
                                           selection.end - selection.start));
  }
  if (revision != editor.revision()) {
    const std::string text = Encode(editor.text());
    yyjson_mut_obj_add_strncpy(doc, output, "text", text.data(), text.size());
  }
  yyjson_mut_val* items = yyjson_mut_obj_add_arr(doc, output, "items");
  const size_t first = composition.page * Composition::page_size;
  for (size_t i = first; i < composition.candidates.size() &&
                         i < first + Composition::page_size; ++i) {
    const std::string& text = composition.candidates[i].text;
    yyjson_mut_arr_add_strncpy(doc, items, text.data(), text.size());
  }
  return WriteJson(doc);
}

}  // namespace
}  // namespace szvim

void* np_editor_create() { return new szvim::Handle; }

const char* np_editor_step(void* editor, void* ctx, const char* request) {
  if (!editor || !ctx || !request) return nullptr;
  auto& handle = *static_cast<szvim::Handle*>(editor);
  szvim::DocGuard doc;
  doc.doc = yyjson_read(request, std::strlen(request), 0);
  if (!doc.doc) return nullptr;
  try {
    handle.response = szvim::Dispatch(handle, *static_cast<szvim::Engine*>(ctx),
                                      yyjson_doc_get_root(doc.doc));
    return handle.response.c_str();
  } catch (const std::exception&) {
    return nullptr;
  }
}

void np_editor_destroy(void* editor) { delete static_cast<szvim::Handle*>(editor); }
