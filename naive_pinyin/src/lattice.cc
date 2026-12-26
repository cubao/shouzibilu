// 词格及语气词评分移植自 metasequoiaime/msime (GPL-3.0)
// crates/engine/src/lattice/decode.rs @ 48939e0bf2。见 LICENSE。
#include "lattice.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <ankerl/unordered_dense.h>
#include <utility>

// 与 WASM 一样分别舍入乘法和加法。原生 FMA 的末位差会打破同分路径
// 的稳定顺序，使两端同一个数字键选中不同的词。
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

namespace naive_pinyin {

namespace {

struct Hyp {
  double score = 0;
  int extra = 0;  // 相对最短切分多出的音节数
  const Hyp* prev = nullptr;
  const WordEdge* edge = nullptr;
  const DictEntry* entry = nullptr;

  std::string_view word() const {
    return entry ? std::string_view(entry->word) : std::string_view{};
  }
};

struct Extension {
  const WordEdge* edge;
  const DictEntry* entry;
  int extra;
  double base;
};

// 语气词表里的每个字都是 3 字节的 UTF-8 汉字。
bool Particle(const std::string& word, const char* chars) {
  return word.size() == 3 && std::string_view(chars).find(word) != std::string_view::npos;
}

bool RepeatedInterjection(const std::string& word) {
  if (word.size() < 6 || word.size() % 3 != 0 ||
      !Particle(word.substr(0, 3), "啊呃哦嗯呀哇噢唉哎喔诶额谔")) return false;
  return word.compare(3, word.size() - 3, word, 0, word.size() - 3) == 0;
}

// 词格边的对数域基础分（decode.rs edge_log_prob）：
// 单字 = char_span×(s/1000) + char_floor，
// 多字 = phrase_bonus×(音节数−1) + phrase_span×(s/1000)，每词扣一份奖励。
double EdgeLogProb(const WordEdge& e, const DictEntry& entry,
                   const LatticeOptions& opts) {
  const int n_syl = e.syllables;
  if (n_syl <= 1 || RepeatedInterjection(entry.word)) {
    return opts.unigram_char_span * (entry.score / 1000.0) +
           opts.unigram_char_floor;
  }
  return opts.phrase_bonus * (n_syl - 1) +
         opts.unigram_phrase_span * (entry.score / 1000.0);
}

// 从每个位置出发先求词典可以覆盖的最远位置，再求到达它的最少
// 音节数。ng 等只在词组里出现的音节不能单独延长一条路径。
struct Suffix {
  int end = 0;
  int syllables = 0;
};

bool Allowed(const WordEdge& edge, const DictEntry& entry, int n) {
  return !entry.sentence_excluded || (edge.start == 0 && edge.end == n);
}

std::vector<Suffix> BestSuffixes(const Segmentation& seg,
                                 const std::vector<std::vector<WordEdge>>& edges) {
  const int n = seg.length;
  std::vector<Suffix> suffix(n + 1);
  suffix[n] = {n, 0};
  for (int i = n - 1; i >= 0; --i) {
    Suffix& best = suffix[i];
    best = seg.boundary[i] ? suffix[i + 1] : Suffix{i, 0};
    for (const WordEdge& edge : edges[i]) {
      const auto& entries = *edge.entries;
      if (std::none_of(entries.begin(), entries.end(),
                       [&](const auto& entry) { return Allowed(edge, entry, n); }))
        continue;
      Suffix next = suffix[edge.end];
      next.syllables += edge.syllables;
      if (next.end > best.end ||
          (next.end == best.end && next.syllables < best.syllables))
        best = next;
    }
  }
  return suffix;
}

}  // namespace

std::vector<MatchCandidate> LatticeDecode(
    const Segmentation& seg,
    const std::vector<std::vector<WordEdge>>& edges,
    const Matcher& matcher, const Grammar& grammar, const LatticeOptions& opts) {
  if (seg.length <= 0 || grammar.empty()) return {};
  const auto suffix = BestSuffixes(seg, edges);
  const int m = suffix[0].end;
  if (!m) return {};

  // 最短切分共享 beam。fan|gan 和 fang|an 直接按词频和上下文比较。
  // 多切音节会额外获得长度奖励，单独保留少量备选，避免压过主切分。
  using Beam = std::vector<Hyp>;
  std::vector<Beam> main(m + 1), alternate(m + 1);
  main[0].emplace_back();
  auto rank = [](const Hyp& a, const Hyp& b) {
    if (a.extra != b.extra) return a.extra < b.extra;
    return a.score > b.score;
  };
  auto prune = [&](Beam& beam, int limit) {
    if (static_cast<int>(beam.size()) > limit) {
      std::stable_sort(beam.begin(), beam.end(), rank);
      // 后续列只引用剪枝后留下的路径，及时释放其余空间。
      Beam(beam.begin(), beam.begin() + limit).swap(beam);
    }
  };
  std::vector<Extension> extensions;
  for (int i = 0; i < m; ++i) {
    auto& beam = main[i];
    if (beam.empty() && alternate[i].empty()) continue;
    prune(beam, opts.beam);
    prune(alternate[i], opts.max_alternates);
    beam.insert(beam.end(), alternate[i].begin(), alternate[i].end());
    // 自此本列不再改动，后继可直接引用本列的 Hyp。撇号不更新历史。
    if (seg.boundary[i]) {
      for (const auto& path : beam)
        (path.extra ? alternate : main)[i + 1].push_back(path);
      continue;
    }
    extensions.clear();
    for (const WordEdge& edge : edges[i]) {
      const Suffix& rest = suffix[edge.end];
      if (rest.end != m) continue;
      const int extra = edge.syllables + rest.syllables - suffix[i].syllables;
      if (extra && !opts.max_alternates) continue;
      int taken = 0;
      for (const DictEntry& entry : *edge.entries) {
        if (taken == opts.max_entries_per_edge) break;
        if (!Allowed(edge, entry, seg.length)) continue;
        ++taken;
        double base = EdgeLogProb(edge, entry, opts);
        const int boost = matcher.UserBoost(edge, entry);
        if (boost > 0)
          base += opts.personal_weight * std::min(opts.personal_max, 0.005 * boost);
        if (edge.end == seg.length && i && Particle(entry.word, "啊呀吧呢吗啦嘛哦哇呗咯喽"))
          base += 3.0;
        if (opts.opens_sentence && i == 0 && Particle(entry.word, "吧呢吗啦嘛呗咯喽"))
          base -= 3.0;
        extensions.push_back({&edge, &entry, extra, base});
      }
    }
    for (const Hyp& h : beam) {
      const auto previous = h.prev ? h.prev->word() : std::string_view{};
      for (const Extension& x : extensions) {
        const int end = x.edge->end;
        const int extra = h.extra + x.extra;
        double score = h.score + x.base + opts.grammar_weight *
            grammar.Score(previous, h.word(), x.entry->word, end == seg.length);
        // 去除不同分段累加的浮点尾差，确保原生端和 WASM 同分同序。
        score = std::round(score * 1e8) / 1e8;
        (extra ? alternate : main)[end].push_back({score, extra, &h, x.edge, x.entry});
      }
    }
  }

  std::stable_sort(main[m].begin(), main[m].end(), rank);
  std::stable_sort(alternate[m].begin(), alternate[m].end(), rank);
  std::vector<MatchCandidate> result;
  ankerl::unordered_dense::set<std::string> seen;
  auto append = [&](const Beam& beam, size_t start, size_t limit) {
    size_t i = start;
    for (; i < beam.size() && result.size() < limit; ++i) {
      if (!beam[i].entry) continue;
      MatchCandidate candidate;
      candidate.consumed = m;
      candidate.score = beam[i].score;
      for (const Hyp* step = &beam[i]; step->entry; step = step->prev)
        candidate.segments.emplace_back(step->edge->key, step->entry->word);
      std::reverse(candidate.segments.begin(), candidate.segments.end());
      for (const auto& part : candidate.segments) candidate.text += part.second;
      if (seen.insert(candidate.text).second) result.push_back(std::move(candidate));
    }
    return i;
  };
  const size_t primary = append(main[m], 0, std::max(1, opts.nbest - opts.max_alternates));
  append(alternate[m], 0, std::min<size_t>(opts.nbest, result.size() + opts.max_alternates));
  append(main[m], primary, opts.nbest);
  return result;
}

}  // namespace naive_pinyin
