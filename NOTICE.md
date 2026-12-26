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

## Android 输入法

Android 接入参考了[水杉输入法 msime-android](https://github.com/metasequoiaime/msime-android/tree/2f7544cccee7d550fb95889067c0d714ae452083)
（Copyright 2025–2026 msime-android contributors，LGPL-2.1-or-later）的
输入会话生命周期、输入框类型、窗口边距和触摸取消处理。该项目的
[上游声明](https://github.com/metasequoiaime/msime-android/blob/2f7544cccee7d550fb95889067c0d714ae452083/NOTICE.md)
也列出了 [fcitx5-android](https://github.com/fcitx5-android/fcitx5-android)
（Copyright 2021–2026 Fcitx5 for Android Contributors，LGPL-2.1-or-later）。
本项目依据 Android 平台接口和仓库内的四向滑键设计独立实现服务、键盘与 JNI，
未复制或打包上述两个 Android 项目的代码、资源、引擎或词库。

Android 应用沿用本项目的 GPL-3.0-only 和上述万象数据许可。APK 内含 Android
NDK r28c 静态链接的 LLVM 运行库，许可与署名摘自 NDK 的 `NOTICE.toolchain`
（Apache-2.0 WITH LLVM-exception，见 `android/licenses/libc++.txt`）。
应用的「开源许可与数据来源」可离线查看本文件与随包许可。
源码仓库中的 Gradle Wrapper 由 Gradle 8.14.3 生成，见
`android/gradle/wrapper/LICENSE` 和 `android/gradle/wrapper/NOTICE`。

## Other bundled libraries

The dictionary loader also bundles fast_float, mio, yyjson and
ankerl::unordered_dense. Their source and license texts are kept under
`third_party/fast_float`, `third_party/mio`, `third_party/yyjson` and
`third_party/unordered_dense`. Each is distributed under its respective MIT
license.
