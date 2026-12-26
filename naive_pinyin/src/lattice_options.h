// 词格解码参数（独立轻量头：config.h 与 lattice.h 共用，避免相互包含）。
#pragma once

namespace naive_pinyin {

// 评分公式移植自 msime（metasequoiaime/msime，GPL-3.0）
// crates/engine/src/lattice/decode.rs（其系数承自 libpinyin/sunpinyin 一脉
// 的公开设计并在 msime 实测扫参校准）。
struct LatticeOptions {
  bool enabled = true;  // false 时即使加载了 LM 也走无语言模型的 unigram DP

  bool opens_sentence = false;  // 编辑器根据光标前的文字判断句首
  int beam = 32;      // 每列保留的假设数
  int nbest = 6;      // 解出的整句路径数
  int max_entries_per_edge = 12;  // 每条词边摊进词格的词条上限（按分取前几）
  int max_alternates = 1;  // 较长切分每列保留的路径数，也是其在 n-best 中的上限

  double grammar_weight = 0.25;  // 万象跨词搭配加分
  double phrase_bonus = 20.0;    // 多字词每个额外音节的奖励

  // 万象的单字、词组已分别处理频率，转换时共用 18.4 的 ln 跨度。
  // 单字仅略微降权。过大的单字惩罚会使罕见整词压过常用字组合。
  double unigram_char_span = 18.4;
  double unigram_char_floor = -2.0;
  double unigram_phrase_span = 18.4;

  // 用户调频在 ln 域的加成：min(personal_max, 0.005 × boost) × personal_weight。
  // boost 是 0..600 的 score 域加分（UserFreq），0.005 使满档 ≈ 3.0 → 封顶 2.5。
  double personal_weight = 1.0;
  double personal_max = 2.5;
};

}  // namespace naive_pinyin
