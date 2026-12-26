// 词格（lattice）beam 解码：音节 DAG × 词典词条 → N-best 整句路径。
//
// 算法移植自 msime（metasequoiaime/msime，GPL-3.0）
// crates/engine/src/lattice/decode.rs（其设计参照 libpinyin PinyinLookup2
// 与 sunpinyin lattice 的公开结构）：
//   - 逐列扩展，每列按分数剪枝到 beam
//   - 每条转移叠加万象跨词搭配加分和语气词位置分
//   - 每条路径带上两词的历史，用于匹配 2–6 字搭配
//
// 评分量纲：词典 score（0..1000，自然对数归一）经 LatticeOptions 线性映射
// 到 ln 域；无模型时不应进入本文件（Matcher 保持 unigram DP）。
#pragma once

#include <vector>

#include "lattice_options.h"
#include "matcher.h"
#include "grammar.h"
#include "syllable.h"

namespace naive_pinyin {

// 解出最多 opts.nbest 条到达最大可达位置 m 的完整路径，
// 最少音节的切分优先，按分数排序并去重。consumed 均为 m，语义与 unigram DP 一致
// （完整消耗优先，否则最长可消耗前缀）。
std::vector<MatchCandidate> LatticeDecode(
    const Segmentation& seg,
    const std::vector<std::vector<WordEdge>>& edges,
    const Matcher& matcher, const Grammar& grammar, const LatticeOptions& opts);

}  // namespace naive_pinyin
