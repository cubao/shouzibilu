// Export the original natural-code JSON for existing npm and macOS consumers.
#include <cstdlib>
#include <iostream>
#include <map>

#include <yyjson.h>

#include "shuangpin.h"

int main() {
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* root = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, root);
  yyjson_mut_val* shuangpin = yyjson_mut_obj_add_obj(doc, root, "shuangpin");
  yyjson_mut_val* map = yyjson_mut_obj_add_obj(doc, shuangpin, "map");
  const auto source = naive_pinyin::ShuangpinMap("ziranma");
  const std::map<std::string, std::string> codes(source.begin(), source.end());
  for (const auto& [code, syllable] : codes)
    yyjson_mut_obj_add_str(doc, map, code.c_str(), syllable.c_str());
  size_t length = 0;
  char* data = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES |
                                      YYJSON_WRITE_NEWLINE_AT_END, &length);
  if (!data) {
    yyjson_mut_doc_free(doc);
    return 1;
  }
  std::cout.write(data, static_cast<std::streamsize>(length));
  const bool ok = std::cout.good();
  std::free(data);
  yyjson_mut_doc_free(doc);
  return ok ? 0 : 1;
}
