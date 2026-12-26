# AGENTS.md — 给 AI 代理/新协作者的项目速览

手自笔录 (shǒuzìbǐlù)：C++17 拼音引擎 `naive_pinyin`（词格 beam 解码 +
万象搭配模型）与共享模态编辑核心 `editor/`，提供独立终端 `szvim`、
Python 包 `shouzibilu`、网页（`index.html`）和 npm 包（`@cubao/naive-pinyin`）。
macOS 系统输入法（`macos/`）的常规输入复用候选引擎。独立终端 `szvim` 和网页编辑器复用 `editor/` 编辑核心。

## 关键事实（改代码前先读）

- **许可证**　项目代码为 GPL-3.0-only。词格解码和九套双拼键位最初取自
  [msime](https://github.com/metasequoiaime/msime)（GPL-3.0），
  见 `naive_pinyin/src/lattice*`、`shuangpin.cc` 和 `NOTICE.md`，须保留代码署名。
- **内置数据只用万象**　`make dict` 一次重建两份入库成品，普通构建无需下载。
  `tools/build_dict_wanxiang.py` 按万象 Lite 的默认顺序读取七张简体词表，
  优先使用同级 `../rime-wanxiang-data/`，固定提交及 SHA-256 见转换脚本和
  `tools/wanxiang-dict.sha256`。下载缓存放在 `build/wanxiang-data/`。
  词表和模型由 amzxyz 与万象数据仓库贡献者按 CC BY 4.0 提供，更新时同步
  `NOTICE.md` 的来源和修改说明。
- **词典**　`data/naive_pinyin.dict.txt` 是去调、规范 ü 写法、按读音合并的 v3 词典。
  同键同词取最大权重，分数为 `round(1000 × ln(max(1, weight)) / 18.4)`，上限 1000。
  对数跨度须与 `lattice_options.h` 保持一致。分数后的 `!` 仅排除自动拼句，
  仍可直接选词。新增拼写要检查全拼、双拼键位冲突与调频用的实际读音。
- **语言模型**　`tools/pack_grammar.cc` 将万象简体 LTS 的 2–6 字搭配和句尾记录
  裁剪、量化为 `data/wanxiang.gram.bin`。格式在 `naive_pinyin/src/grammar.h`，
  修改时同步导出器、加载器和测试。模型未加载或校验失败时仍使用同一词典走 unigram DP。
- **协议是契约**：`np_query` 返回的 JSON（text/consumed/score/segments）
  被 web/npm/macOS 三端消费；改字段要三端同步。C API 新函数记得加进
  Makefile 的 `EXPORTED_FUNCTIONS`。
- **双拼和布局**　九套双拼方案由 `naive_pinyin/src/shuangpin.cc` 定义。
  CLI 帮助和网页的方案与键面提示读同一份定义。`make ziranma`
  更新 npm 和 macOS 使用的自然码表。修改 `ime-editor.js` 中的键盘布局后，
  用 `make layouts` 更新终端和 macOS 内嵌的 `data/keyboard-layouts.json`。
- **Python 打包**　wheel 中 `shouzibilu/bin/szvim` 是独立程序。
  `_editor.py` 通过内存映射读取其中的词典和模型。调整 `terminal/resources.S`
  里的资源头时须同步检查安装后的 Python 编辑器。
- **按键只在 C++ 分流**：Normal 和 Visual 不进输入法。Insert 与 Search
  共用预编辑逻辑，只有 Insert 学习。浏览器和 WASM 边界使用 UTF-16 下标，
  编辑器核心与 Python 使用 Unicode 码点，终端渲染使用显示列宽。

## 常用命令

```sh
make test          # native 单元测试（日常开发主用）
make vim vim-test  # 独立终端程序与伪终端测试
make pip-test      # 构建并安装本地 wheel，在隔离环境验证 Python 与终端
make regression    # 排序回归，含无 LM 和有 LM 两组
make dict          # 重建万象 Lite 词典和万象 LTS 紧凑搭配模型
make wasm && make smoke   # wasm 构建 + node 冒烟
make npm-dry-run   # 打包并离线安装自测，演练本地发布
make e2e           # Chromium 测试网页、虚拟键盘、npm 挂载（缺依赖会 SKIP）
make macos         # macOS 输入法（make macos-install 安装）
make macos-test    # AppKit、设置和按键路由测试，不安装输入法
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
