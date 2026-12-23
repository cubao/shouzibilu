#include "dict.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <string_view>

#include <fast_float/fast_float.h>
#include <ankerl/unordered_dense.h>

namespace naive_pinyin {

namespace {

constexpr char kBinaryMagic[] = "NPDICTB1";
constexpr uint32_t kBinaryVersion = 1;

void AppendU32(std::string* out, uint32_t value) {
  for (int i = 0; i < 4; ++i) out->push_back(static_cast<char>(value >> (i * 8)));
}

void AppendU64(std::string* out, uint64_t value) {
  for (int i = 0; i < 8; ++i) out->push_back(static_cast<char>(value >> (i * 8)));
}

bool ReadU32(const char* data, size_t size, size_t* offset, uint32_t* value) {
  if (*offset > size || size - *offset < 4) return false;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(data + *offset);
  *value = static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
  *offset += 4;
  return true;
}

bool ReadU64(const char* data, size_t size, size_t* offset, uint64_t* value) {
  if (*offset > size || size - *offset < 8) return false;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(data + *offset);
  *value = 0;
  for (int i = 0; i < 8; ++i) *value |= static_cast<uint64_t>(p[i]) << (i * 8);
  *offset += 8;
  return true;
}

int ParseScore(const char* begin, const char* end) {
  if (begin >= end) return 0;
  bool integer = true;
  long long value = 0;
  for (const char* p = begin; p < end; ++p) {
    if (*p < '0' || *p > '9') {
      integer = false;
      break;
    }
    if (value <= std::numeric_limits<int>::max())
      value = value * 10 + (*p - '0');
  }
  if (integer) return static_cast<int>(std::min<long long>(value, 1000));

  double parsed = 0;
  auto result = fast_float::from_chars(begin, end, parsed);
  if (result.ec != std::errc() || result.ptr != end || !std::isfinite(parsed))
    return 0;
  if (parsed <= 0) return 0;
  return static_cast<int>(std::clamp(std::lround(parsed), 0L, 1000L));
}

// 按空格切分音节 key。
std::vector<std::string> SplitKey(const char* begin, const char* end) {
  std::vector<std::string> syllables;
  const char* p = begin;
  while (p < end) {
    while (p < end && *p == ' ') ++p;
    const char* s = p;
    while (p < end && *p != ' ') ++p;
    if (p > s) syllables.emplace_back(s, p - s);
  }
  return syllables;
}

}  // namespace

void Dict::AddEntry(const std::string& key, const std::string& word, int score,
                    bool sentence_excluded) {
  std::vector<std::string> syllables = SplitKey(
      key.data(), key.data() + key.size());
  if (syllables.empty()) return;

  Node* node = &root_;
  for (const std::string& syl : syllables) {
    auto& child = node->children[syl];
    if (!child) child = std::make_unique<Node>();
    node = child.get();
  }
  if (static_cast<int>(syllables.size()) > max_key_length_) {
    max_key_length_ = static_cast<int>(syllables.size());
  }

  // 已存在则更新分数，保持降序。
  auto& entries = node->entries;
  for (auto& e : entries) {
    if (e.word == word) {
      if (score > e.score) {
        e.score = score;
        e.sentence_excluded = e.sentence_excluded || sentence_excluded;
        std::stable_sort(entries.begin(), entries.end(),
                  [](const DictEntry& a, const DictEntry& b) {
                    return a.score > b.score;
                  });
      }
      e.sentence_excluded = e.sentence_excluded || sentence_excluded;
      return;
    }
  }
  entries.push_back({word, score, sentence_excluded});
  std::stable_sort(entries.begin(), entries.end(),
            [](const DictEntry& a, const DictEntry& b) {
              return a.score > b.score;
            });
  ++num_entries_;
}

bool Dict::HasEntry(const std::string& key, const std::string& word) const {
  std::vector<std::string> syllables = SplitKey(
      key.data(), key.data() + key.size());
  if (syllables.empty()) return false;
  const Node* node = &root_;
  for (const std::string& syl : syllables) {
    auto it = node->children.find(syl);
    if (it == node->children.end()) return false;
    node = it->second.get();
  }
  for (const auto& e : node->entries) {
    if (e.word == word) return true;
  }
  return false;
}

bool Dict::Load(const char* data, size_t size) {
  if (!data || size == 0) return false;

  const char* p = data;
  const char* end = data + size;
  while (p < end) {
    const char* line_end = static_cast<const char*>(
        std::memchr(p, '\n', end - p));
    if (!line_end) line_end = end;

    // 跳过注释与空行
    if (p == line_end || *p == '#') {
      p = line_end + 1;
      continue;
    }

    const char* tab = static_cast<const char*>(
        std::memchr(p, '\t', line_end - p));
    if (!tab) {
      p = line_end + 1;
      continue;  // 格式错误的行静默跳过
    }

    std::vector<std::string> syllables = SplitKey(p, tab);
    if (!syllables.empty()) {
      Node* node = &root_;
      for (const std::string& syl : syllables) {
        auto& child = node->children[syl];
        if (!child) child = std::make_unique<Node>();
        node = child.get();
      }
      if (static_cast<int>(syllables.size()) > max_key_length_) {
        max_key_length_ = static_cast<int>(syllables.size());
      }

      // 解析 词:分数,词:分数,...
      auto& entries = node->entries;
      const char* q = tab + 1;
      while (q < line_end) {
        const char* colon = static_cast<const char*>(
            std::memchr(q, ':', line_end - q));
        if (!colon) break;
        const char* comma = static_cast<const char*>(
            std::memchr(colon, ',', line_end - colon));
        if (!comma) comma = line_end;
        const bool excluded = comma > colon + 1 && comma[-1] == '!';
        const char* score_end = excluded ? comma - 1 : comma;
        int score = ParseScore(colon + 1, score_end);
        entries.push_back({std::string(q, colon - q), score, excluded});
        ++num_entries_;
        q = comma + 1;
      }
      // 文件内已按分数降序生成，但保险起见再排一次。
      std::stable_sort(entries.begin(), entries.end(),
                [](const DictEntry& a, const DictEntry& b) {
                  return a.score > b.score;
                });
    }
    p = line_end + 1;
  }
  return num_entries_ > 0;
}

bool Dict::LoadBinary(const char* data, size_t size) {
  if (!data || size < sizeof(kBinaryMagic) - 1 + 5 * sizeof(uint32_t) +
                         sizeof(uint64_t))
    return false;
  size_t offset = 0;
  if (std::memcmp(data, kBinaryMagic, sizeof(kBinaryMagic) - 1) != 0)
    return false;
  offset += sizeof(kBinaryMagic) - 1;
  uint32_t version = 0, node_count = 0, child_count = 0, entry_count = 0,
           blob_size = 0;
  uint64_t source_fingerprint = 0;
  if (!ReadU32(data, size, &offset, &version) || version != kBinaryVersion ||
      !ReadU32(data, size, &offset, &node_count) ||
      !ReadU32(data, size, &offset, &child_count) ||
      !ReadU32(data, size, &offset, &entry_count) ||
      !ReadU32(data, size, &offset, &blob_size) ||
      !ReadU64(data, size, &offset, &source_fingerprint))
    return false;
  (void)source_fingerprint;
  if (node_count == 0 || node_count > size / 16 || child_count > size / 12 ||
      entry_count > size / 16)
    return false;

  struct NodeRecord {
    uint32_t child_begin, child_count, entry_begin, entry_count;
  };
  struct ChildRecord {
    uint32_t key_offset, key_length, node_index;
  };
  struct EntryRecord {
    uint32_t word_offset, word_length;
    int32_t score;
    uint32_t flags;
  };
  std::vector<NodeRecord> nodes;
  std::vector<ChildRecord> children;
  std::vector<EntryRecord> entries;
  nodes.reserve(node_count);
  children.reserve(child_count);
  entries.reserve(entry_count);
  for (uint32_t i = 0; i < node_count; ++i) {
    NodeRecord record{};
    if (!ReadU32(data, size, &offset, &record.child_begin) ||
        !ReadU32(data, size, &offset, &record.child_count) ||
        !ReadU32(data, size, &offset, &record.entry_begin) ||
        !ReadU32(data, size, &offset, &record.entry_count))
      return false;
    nodes.push_back(record);
  }
  for (uint32_t i = 0; i < child_count; ++i) {
    ChildRecord record{};
    if (!ReadU32(data, size, &offset, &record.key_offset) ||
        !ReadU32(data, size, &offset, &record.key_length) ||
        !ReadU32(data, size, &offset, &record.node_index))
      return false;
    children.push_back(record);
  }
  for (uint32_t i = 0; i < entry_count; ++i) {
    EntryRecord record{};
    uint32_t score = 0;
    if (!ReadU32(data, size, &offset, &record.word_offset) ||
        !ReadU32(data, size, &offset, &record.word_length) ||
        !ReadU32(data, size, &offset, &score) ||
        !ReadU32(data, size, &offset, &record.flags))
      return false;
    record.score = static_cast<int32_t>(score);
    entries.push_back(record);
  }
  if (blob_size > size - offset) return false;
  const char* blob = data + offset;
  auto valid_range = [blob_size](uint32_t begin, uint32_t length) {
    return begin <= blob_size && length <= blob_size - begin;
  };
  for (const NodeRecord& node : nodes) {
    if (node.child_begin > child_count || node.child_count > child_count - node.child_begin ||
        node.entry_begin > entry_count || node.entry_count > entry_count - node.entry_begin)
      return false;
  }
  for (const ChildRecord& child : children) {
    if (!valid_range(child.key_offset, child.key_length) || child.node_index >= node_count)
      return false;
  }
  for (const EntryRecord& entry : entries) {
    if (!valid_range(entry.word_offset, entry.word_length) || entry.score < 0 ||
        entry.score > 1000)
      return false;
  }

  std::vector<bool> visited(node_count, false);
  std::function<bool(uint32_t, const std::string&)> append =
      [&](uint32_t node_index, const std::string& prefix) {
        if (visited[node_index]) return false;
        visited[node_index] = true;
        const NodeRecord& node = nodes[node_index];
        for (uint32_t i = 0; i < node.entry_count; ++i) {
          const EntryRecord& entry = entries[node.entry_begin + i];
          AddEntry(prefix,
                   std::string(blob + entry.word_offset, entry.word_length),
                   entry.score, (entry.flags & 1u) != 0);
        }
        for (uint32_t i = 0; i < node.child_count; ++i) {
          const ChildRecord& child = children[node.child_begin + i];
          std::string next = prefix;
          if (!next.empty()) next.push_back(' ');
          next.append(blob + child.key_offset, child.key_length);
          if (!append(child.node_index, next)) return false;
        }
        return true;
      };
  if (!append(0, std::string())) return false;
  return num_entries_ > 0;
}

std::string Dict::SerializeBinary(uint64_t source_fingerprint) const {
  struct NodeRecord {
    uint32_t child_begin = 0, child_count = 0, entry_begin = 0, entry_count = 0;
  };
  struct ChildRecord {
    uint32_t key_offset = 0, key_length = 0, node_index = 0;
  };
  struct EntryRecord {
    uint32_t word_offset = 0, word_length = 0;
    int32_t score = 0;
    uint32_t flags = 0;
  };
  std::vector<const Node*> nodes;
  std::function<void(const Node*)> collect = [&](const Node* node) {
    nodes.push_back(node);
    for (const auto& [key, child] : node->children) collect(child.get());
  };
  collect(&root_);

  ankerl::unordered_dense::map<const Node*, uint32_t> indexes;
  indexes.reserve(nodes.size());
  for (uint32_t i = 0; i < nodes.size(); ++i) indexes[nodes[i]] = i;
  std::vector<NodeRecord> node_records(nodes.size());
  std::vector<ChildRecord> child_records;
  std::vector<EntryRecord> entry_records;
  std::string blob;
  auto add_string = [&](const std::string& value) {
    uint32_t offset = static_cast<uint32_t>(blob.size());
    blob.append(value);
    return std::pair<uint32_t, uint32_t>{offset, static_cast<uint32_t>(value.size())};
  };
  for (uint32_t i = 0; i < nodes.size(); ++i) {
    const Node* node = nodes[i];
    node_records[i].child_begin = static_cast<uint32_t>(child_records.size());
    node_records[i].entry_begin = static_cast<uint32_t>(entry_records.size());
    for (const auto& [key, child] : node->children) {
      auto [key_offset, key_length] = add_string(key);
      child_records.push_back({key_offset, key_length, indexes.at(child.get())});
    }
    node_records[i].child_count = static_cast<uint32_t>(child_records.size()) -
                                  node_records[i].child_begin;
    for (const DictEntry& entry : node->entries) {
      auto [word_offset, word_length] = add_string(entry.word);
      entry_records.push_back({word_offset, word_length, entry.score,
                               entry.sentence_excluded ? 1u : 0u});
    }
    node_records[i].entry_count = static_cast<uint32_t>(entry_records.size()) -
                                  node_records[i].entry_begin;
  }
  std::string out;
  out.reserve((sizeof(kBinaryMagic) - 1) + 5 * 4 + 8 +
              node_records.size() * 16 + child_records.size() * 12 +
              entry_records.size() * 16 + blob.size());
  out.append(kBinaryMagic, sizeof(kBinaryMagic) - 1);
  AppendU32(&out, kBinaryVersion);
  AppendU32(&out, static_cast<uint32_t>(node_records.size()));
  AppendU32(&out, static_cast<uint32_t>(child_records.size()));
  AppendU32(&out, static_cast<uint32_t>(entry_records.size()));
  AppendU32(&out, static_cast<uint32_t>(blob.size()));
  AppendU64(&out, source_fingerprint);
  for (const NodeRecord& node : node_records) {
    AppendU32(&out, node.child_begin);
    AppendU32(&out, node.child_count);
    AppendU32(&out, node.entry_begin);
    AppendU32(&out, node.entry_count);
  }
  for (const ChildRecord& child : child_records) {
    AppendU32(&out, child.key_offset);
    AppendU32(&out, child.key_length);
    AppendU32(&out, child.node_index);
  }
  for (const EntryRecord& entry : entry_records) {
    AppendU32(&out, entry.word_offset);
    AppendU32(&out, entry.word_length);
    AppendU32(&out, static_cast<uint32_t>(entry.score));
    AppendU32(&out, entry.flags);
  }
  out.append(blob);
  return out;
}

}  // namespace naive_pinyin
