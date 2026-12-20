// GPL-3.0
#include <nanobind/nanobind.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include "native.h"

namespace nb = nanobind;
namespace szvim {
namespace {
struct Session {
  std::unique_ptr<Engine> engine;
  Editor editor;

  Session(const std::string& text, const std::string& config, bool ziranma, bool lm)
      : engine(BundledEngine(config, ziranma, lm)), editor(Decode(text)) {}
};
}  // namespace

NB_MODULE(_core, m) {
  m.def("run", &Run);
  nb::class_<Session>(m, "Session")
      .def(nb::init<const std::string&, const std::string&, bool, bool>())
      .def("key", [](Session& s, const std::string& key) { s.editor.Key(key, *s.engine); })
      .def("paste", [](Session& s, const std::string& text) { s.editor.Paste(Decode(text)); })
      .def("query", [](Session& s, const std::string& code) { return s.engine->Query(code); })
      .def("segment", [](Session& s, const std::string& code) { return s.engine->Segment(code); })
      .def("dump_user", [](Session& s) { return s.engine->DumpUser(); })
      .def_prop_ro("text", [](Session& s) { return Encode(s.editor.text()); })
      .def_prop_ro("cursor", [](Session& s) { return s.editor.cursor(); })
      .def_prop_ro("selection",
                   [](Session& s) {
                     auto r = s.editor.Selection();
                     return std::make_pair(r.start, r.end);
                   })
      .def_prop_ro("ranges",
                   [](Session& s) {
                     std::vector<std::pair<size_t, size_t>> ranges;
                     for (auto r : s.editor.SelectionRanges()) ranges.emplace_back(r.start, r.end);
                     return ranges;
                   })
      .def_prop_ro("line_numbers", [](Session& s) { return s.editor.options().line_numbers; })
      .def_prop_ro("expand_tab", [](Session& s) { return s.editor.options().expand_tab; })
      .def_prop_ro("command", [](Session& s) { return Encode(s.editor.command()); })
      .def_prop_ro("message", [](Session& s) { return Encode(s.editor.message()); })
      .def_prop_ro("mode", [](Session& s) { return s.editor.ModeName(); })
      .def_prop_ro("english", [](Session& s) { return s.editor.english(); })
      .def_prop_ro("composition", [](Session& s) { return s.editor.composition().raw; })
      .def_prop_ro("highlight", [](Session& s) { return Encode(s.editor.Highlight()); })
      .def_prop_ro("candidates", [](Session& s) {
        std::vector<std::string> page;
        const auto& c = s.editor.composition();
        size_t first = c.page * Composition::page_size;
        for (size_t i = first; i < first + Composition::page_size && i < c.candidates.size(); ++i)
          page.push_back(c.candidates[i].text);
        return page;
      });
}
}  // namespace szvim
