# 手自笔录 · 数据与代码署名

## 万象词库与搭配模型

数据来自 amzxyz 和 [rime-wanxiang-data 贡献者](https://github.com/amzxyz/rime-wanxiang-data)，
按 [Creative Commons Attribution 4.0 International](https://creativecommons.org/licenses/by/4.0/)
（CC BY 4.0）提供。参见上游[许可范围](https://github.com/amzxyz/rime-wanxiang-data/blob/20836e9d4fad502e2804e0a6b91c1072312b2bdc/LICENSE-SCOPE.md)。

- `naive_pinyin.dict.txt` 根据[万象 Lite 配置](https://github.com/amzxyz/rime-wanxiang/blob/1cfd0b0aef6f1be3cdf31b9240370135eb77ebc0/custom/wanxiang_lite.dict.yaml)
  选用[七张简体拼音表](https://github.com/amzxyz/rime-wanxiang-data/tree/20836e9d4fad502e2804e0a6b91c1072312b2bdc/dicts)
  （zi、jichu、cuoyin、duoyin、diming、mingren、yiren）。本项目去除声调、规范拼写，
  以词和读音去重、取最高权重，按对数转换分数并写成 v3 词典。
- `wanxiang.gram.bin` 由[万象 LTS](https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS)
  的简体语法模型 `wanxiang-lts-zh-hans.gram`（2026-12-22，GitHub 资源 920606382）转换。
  本项目筛选常用的跨词搭配和句尾记录，量化正向增量，改为按长度及首字索引的 WXGRAM1 表。

以上修改由手自笔录项目完成。再分发数据时请保留上述来源、署名、许可链接和修改说明。

## 程序代码

程序按 GPL-3.0-only 分发，见 LICENSE。词格解码和语气词评分最初移植自
[水杉输入法 msime](https://github.com/metasequoiaime/msime/tree/48939e0bf2341ceb47064ec1306c98088ca91ad8/crates/engine/src/lattice)
（GPL-3.0）。[双拼键位表](https://github.com/metasequoiaime/msime/blob/48939e0bf2341ceb47064ec1306c98088ca91ad8/crates/engine/src/shuangpin/profile.rs)
也取自同一版本，由本项目按现有音节表生成双键码。模态编辑核心由本项目实现。

## Other bundled libraries

The dictionary loader also bundles fast_float, mio, yyjson and
ankerl::unordered_dense. Their source and license texts are kept under
`third_party/fast_float`, `third_party/mio`, `third_party/yyjson` and
`third_party/unordered_dense`. Each is distributed under its respective MIT
license.
