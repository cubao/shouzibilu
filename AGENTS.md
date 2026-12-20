# AGENTS.md — 给 AI 代理/新协作者的项目速览

手自笔录 (shǒuzìbǐlù)：C++17 拼音引擎 `naive_pinyin`（词格 beam 解码 +
bigram 语言模型）与共享模态编辑核心 `editor/`，提供独立终端 `szvim`、
Python 包 `shouzibilu`、网页（`index.html`）和 npm 包（`@cubao/naive-pinyin`）。
macOS 系统输入法（`macos/`）的常规输入复用候选引擎，Vim 浮窗还复用编辑核心。

## 关键事实（改代码前先读）

- **许可证：GPL-3.0**（见 `LICENSE`）。候选引擎 v2（词格解码、评分系数、
  MSNG 表格式）移植自 [msime](https://github.com/metasequoiaime/msime)
  （GPL-3.0），落点文件头有逐个署名：`naive_pinyin/src/lattice*.{h,cc}`、
  `ngram.{h,cc}`、`lattice_options.h`。别把这些改成宽松许可。
- **词表来自 msime 官方词典** `msime-pinyin.db`（dict-v2.1.21，~71 MiB SQLite，
  sha256 见 `tools/msime-dict.sha256`；`make msime-dict-download` 下载）。
  `data/naive_pinyin.dict.txt` 是转换产物（`tools/build_dict_msime.py`），
  已入库。**不要**引入 rime-ice/jieba/tencent 词源——那条管线已废弃。
  转换公式 `score = round(1000·ln(weight)/18.4)` 与引擎词格评分同量纲
  （对应 msime unigram_z=1e6、phrase_length_bonus=20），改动要两边同步。
  v3 词典分数末尾的 `!` 仅排除自动拼句，精确词条仍可直接选择。
- **语言模型**：msime 以中文维基百科语料统计的 MSNG v1 表（bigram/trigram，
  FNV-1a 64 键 + f32 增量，值域 ±3）。仓库内置 bigram 紧凑档
  `data/naive_pinyin.bigram.bin`（|增量|≥1.0 子集，6.4MB）；
  `make lm-download` 取全量档。再分发须保留维基百科署名（CC-BY-SA 4.0），
  见 README「数据来源与许可」。
- **协议是契约**：`np_query` 返回的 JSON（text/consumed/score/segments）
  被 web/npm/macOS 三端消费；改字段要三端同步。C API 新函数记得加进
  Makefile 的 `EXPORTED_FUNCTIONS`。
- **无 LM 时行为 = 旧版**：bigram 未加载或校验失败，引擎自动退回
  unigram DP。这是「用户不受影响」的兜底，别破坏。

- **双拼和布局**　九套双拼键位取自水杉，见 `naive_pinyin/src/shuangpin.cc` 和
  `NOTICE.md`。CLI 帮助和网页的方案与键面提示读同一份定义。`make ziranma`
  更新 npm 旧接口和 macOS 使用的兼容码表。修改 `ime-editor.js` 中的键盘布局后，
  用 `make layouts` 更新终端和 macOS 内嵌的 `data/keyboard-layouts.json`。
- **Python 打包**　wheel 中 `shouzibilu/bin/szvim` 是独立程序。
  `_editor.py` 通过内存映射读取其中的词典和模型。调整 `terminal/resources.S`
  里的资源头时须同步检查安装后的 Python 编辑器。
- **按键只在 C++ 分流**：Normal 和 Visual 不进输入法。Insert 与 Search
  共用预编辑逻辑，只有 Insert 学习。浏览器和 WASM 边界使用 UTF-16 下标，
  编辑器核心与 Python 使用 Unicode 码点，终端渲染使用显示列宽。
- **macOS 浮窗**　`Editor::SetEditObserver` 通知每次替换和撤销，`EditPlan`
  跟踪原文位置和换行。`TextTarget.mm` 负责核对 IMK 客户端、选区和原文，
  用绝对 UTF-16 范围从后往前写回。禁止在写入失败后盲目重试或覆盖全文。

## 常用命令

```sh
make test          # native 单元测试（日常开发主用）
make vim vim-test  # 独立终端程序与伪终端测试
make pip-test      # 构建并安装本地 wheel，在隔离环境验证 Python 与终端
make regression    # 排序回归，含无 LM 和有 LM 两组
make dict          # 由 data/msime-pinyin.db 重建词典（先 msime-dict-download）
make wasm && make smoke   # wasm 构建 + node 冒烟
make npm-dry-run   # 打包并离线安装自测，演练本地发布
make e2e           # Chromium 测试网页、虚拟键盘、npm 挂载（缺依赖会 SKIP）
make macos         # macOS 输入法（make macos-install 安装）
make macos-test    # AppKit、WebKit、设置和按键路由测试，不安装输入法
```

注意：Makefile 在 macOS 默认通过 xcrun 选择 SDK。手动构建 native 要 `export SDKROOT=$(xcrun -sdk macosx --show-sdk-path)`
（CommandLineTools 27.0 SDK 的 tbd 与当前 clang 不兼容）。

## 发布清单

1. PyPI 和 npm 分别在 `pyproject.toml` 和 `npm/package.json` 升版本。
   合入远端 `dev` 后用 `make check_releases` 演练。正式发布用
   `make release_to_pypi` 或 `make release_to_npm`，详见 README「发布」。
   npm 也可在登录官方源后用 `make npm-publish` 从本地发布，同一版本只选一条路径。
2. `make wasm`（会顺带把版本戳 `tools/stamp_build.py` 写进 index.html 的
   BUILD_INFO，页面右上方展示构建日期+commit，用户可辨认缓存新旧）。
3. wasm 产物（`wasm/naive_pinyin.{js,mjs,wasm}`）与词典/模型紧凑档都是
   **入库的**（GitHub Pages 直接部署仓库根），改了必须一并提交。
