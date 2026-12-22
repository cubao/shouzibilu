# 手自笔录 · 数据与代码署名

程序按 GPL-3.0 分发，见 LICENSE。拼音词格、语言模型读取与评分移植自
[水杉输入法 msime](https://github.com/metasequoiaime/msime/tree/48939e0bf2341ceb47064ec1306c98088ca91ad8/crates/engine/src/lattice)
（GPL-3.0）。[双拼键位表](https://github.com/metasequoiaime/msime/blob/48939e0bf2341ceb47064ec1306c98088ca91ad8/crates/engine/src/shuangpin/profile.rs)
也取自同一版本，由本项目按现有音节表生成双键码并保留旧自然码别名。模态编辑核心由本项目实现。

拼音词表由 [msime-dictionary dict-v2.1.21](https://github.com/metasequoiaime/msime-dictionary/releases/tag/dict-v2.1.21)
的 msime-pinyin.db 转换，筛选并量化权重，保留词库的自动拼句排除规则。
上游词表来源、作者、修改说明和各项许可见
[msime-dictionary NOTICE](https://github.com/metasequoiaime/msime-dictionary/blob/3e20ff03c88643a71a8e8fb70c79a82bd44236f3/NOTICE.md)。

语言模型源自[中文维基百科贡献者](https://dumps.wikimedia.org/zhwiki/20260901/)的正文，
原文另受 GFDL 约束。水杉将其统计为 MSNG 表。本项目对二元表保留绝对增量至少 1.0 的条目。
模型按 [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) 提供，
再分发请保留以上署名和修改说明。

## JSON for Modern C++

[nlohmann/json 3.12.0](https://github.com/nlohmann/json)

MIT License

Copyright (c) 2013-2026 Niels Lohmann

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Other bundled libraries

The dictionary loader also bundles fast_float, mio, yyjson and
ankerl::unordered_dense. Their source and license texts are kept under
`third_party/fast_float`, `third_party/mio`, `third_party/yyjson` and
`third_party/unordered_dense`. Each is distributed under its respective MIT
license.
