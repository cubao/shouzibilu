# 手自笔录 (shǒuzìbǐlù)

> 家贫，无从致书以观，每假借于藏书之家，手自笔录，计日以还。
> —— 明·宋濂《送东阳马生序》

**szvim** 是一个内置中文输入法的精简模态编辑器。按 `i` 写中文，单按 Control 或 Shift 切换英文，
按 Esc 回到 Normal，直接用 `hjkl`、`diw`、`f`、`r` 等命令。
即便还在中文状态，Normal 和 Visual 的按键也不会触发拼音或中文标点。

终端、Python、网页、[macOS 输入法](macos/README.md) 和 [Android 输入法](android/README.md)
共用 C++17 输入逻辑与 `naive_pinyin` 引擎。
内置万象 Lite 简体词库和万象搭配模型，支持全拼和九种双拼，离线可用。输入拼音时无需声调或辅助码。

## 编译独立编辑器

在 macOS 或 Linux 上，安装 C++17 编译器和 Make 后，在仓库根目录运行

```sh
make -j4 vim
./build/native/szvim note.txt
```

可以把 `build/native/szvim` 单独复制到 PATH 里的任意目录。它约 60 MiB，含词典和模型，
运行时无需 Vim、Python、Node、SQLite 或仓库目录。也可用 CMake 构建。

```sh
cmake -S . -B build/cmake
cmake --build build/cmake --parallel
./build/cmake/szvim --ziranma note.txt
```

### 第一次使用

1. 把系统输入源切到英文，打开一个新文件。启动时处于 Normal。
2. 按 `i`，输入 `nihao`，按空格。再输入一次 `nihao` 和空格，正文里会有「你好你好」。
3. 按 Esc，依次按 `0vl*`。`0` 到行首，`vl` 选中「你好」，`*` 跳到下一处。用 `n` 和 `N` 来回查找。
4. 按 `A` 到行尾插入，单按 Control 切到英文，写几个字母。按 Esc，输入 `:wq` 并回车保存退出。

**切换中英文**　终端里先把系统输入源切到英文，让 szvim 收到原始按键。按 `i` 进入 Insert
或按 `/` 进入 Search，单独按下再放开 Control 或 Shift，也可以按 `F2`。Normal 和 Visual
直接处理 Vim 命令。`Ctrl+Space` 留给系统输入源。拼音和候选在光标附近显示，靠近底部时向上展开。

### 普通编辑模式

`szvim --novim [file]` 关闭 Vim 模式，启动后直接编辑文本。Home、End、方向键、退格、Delete、Enter
和粘贴仍按普通编辑器方式工作，中文输入和双拼仍然可用。`Ctrl/Cmd+S` 保存，`Ctrl/Cmd+X` 在文件已保存时退出。
有未保存修改时第一次按 `Ctrl/Cmd+X` 会提示，连续再按一次才放弃修改退出。终端需要把 Command 快捷键转发给程序，Control 快捷键在所有终端中可用。

- 支持 [kitty 键盘协议](https://sw.kovidgoyal.net/kitty/keyboard-protocol/) 的终端会发送修饰键的按下和释放。szvim 退出时恢复协议状态。
- 在本机 macOS 的 Terminal.app 中，前台编辑器等待插入或搜索按键时会读取
  [Quartz 修饰键状态和事件计数](https://developer.apple.com/documentation/coregraphics/cgeventsource)，
  用于排除组合键。它不获取其他按键的内容。失焦或 SSH 会话中暂停，Terminal.app 内的 tmux 和 screen 会保留这条路径。
- 如果终端或中间层只传字符，或单按没有反应，用 `F2`。

| 命令或选项 | 作用 |
|---|---|
| `szvim [file]` | 新建或打开一个 UTF-8 文本文件，默认中文全拼 |
| `szvim --novim [file]` | 普通编辑模式，关闭 Vim 命令 |
| `--shuangpin 方案` | 选择双拼。`--ziranma` 是自然码的快捷选项，`--full` 切回全拼 |
| `--punct STYLE` | 中文状态下的标点风格，`zh`（默认）、`tw`（繁体引号）或 `en`（英文符号） |
| `--paging-keys KEYS` | 候选翻页键，默认 `,.[]`。用 `none` 只保留 PageUp / PageDown |
| `--keyboard-layout 布局或路径` | 默认 `qwerty`，也可写 `--layout` 或 `--keyboardlayout` |
| `--export-layout 布局 [文件]` | 导出内置键位表，省略文件时写到标准输出 |
| `--english` | 第一次进入 Insert 时使用英文 |
| `--no-lm` | 跳过万象搭配模型，只按词频分段解码 |
| `--fuzzy PAIRS` | 开启模糊音规则，例如 `in/ing,an/ang`，可重复传入 |
| `--no-fuzzy` | 清除环境变量和此前参数提供的全部模糊音规则 |
| `:w` / `:w 新路径` | 保存 / 另存并切换到新路径，拒绝覆盖另一个已有文件 |
| `:q` / `:q!` | 退出 / 丢弃修改退出 |
| `:wq` / `:x` | 保存后退出 |
| `:Te` / `:Le` | 在新 tab 打开当前文档所在目录 |
| `gt` / `gT` | 循环切换 tab |

打开目录后，`Enter` 可以展开目录或打开文件。目录视图支持 `n` 新建文件、`r`
重命名和 `d` 删除空目录或文件，也可以用 `h`/`l` 收起或展开目录。`:` 提供
`:new`、`:rename`、`:delete` 和 `:q` 命令。

终端用临时文件写完再替换，保留已有文件的 LF 或 CRLF 风格和末尾换行习惯。
若磁盘内容已改变，会要求另存。混合 LF/CRLF、非 UTF-8 和二进制文件不支持。
终端只在当前会话中学习选词。使用支持 bracketed paste 的终端粘贴时，文字直接插入。

### 选择双拼和键盘布局

运行 `szvim --help` 可列出全部方案和参数。双拼、布局、标点风格和翻页键各自按 **命令行参数 → 环境变量 → 默认值** 取值。
终端默认全拼和 QWERTY。比如想平时用自然码和修改版 Dvorak，偶尔切换小鹤或全拼，可以这样启动。

```sh
export SHOUZIBILU_SHUANGPIN=ziranma
export SHOUZIBILU_KEYBOARDLAYOUT=dvorak-mod
export SHOUZIBILU_PUNCT_STYLE=zh
# 规则之间用逗号、空格或分号分隔（含空格时请加引号），规则两侧可用 /、=、: 或 |
export SHOUZIBILU_FUZZY='z/zh,c/ch,in/ing,an/ang'
szvim note.txt
szvim --shuangpin xiaohe note.txt
szvim --full --layout qwerty Makefile
```

`--fuzzy in/ing,an/ang` 可在命令行开启规则，也可以重复传入。命令行参数覆盖
`SHOUZIBILU_FUZZY`，`--no-fuzzy` 清除全部规则。模糊音规则对称生效，输入和词典
中的两种拼音都可以互相匹配。

中文标点按 US 键位处理。简体默认会把 `$`、`^`、`\` 分别写成 `￥`、`……`、`、`，
并处理常用中文标点键。`--punct en` 保留 ASCII 符号，`--punct tw` 使用繁体中文引号。

| `--shuangpin` | 方案 | 输入「你好世界」 |
|---|---|---|
| `full` | 全拼 | `nihaoshijie` |
| `ziranma` | 自然码 | `nihkuijx` |
| `xiaohe` | 小鹤 | `nihcuijp` |
| `microsoft` | 微软 | `nihkuijx` |
| `sogou` | 搜狗 | `nihkuijx` |
| `smartabc` | 智能 ABC | `nihkvijx` |
| `jiajia` | 拼音加加 | `nihdiijm` |
| `ziguang` | 紫光 | `nihqiijd` |
| `guobiao` | 国标 | `nihcuijt` |
| `shoudao` | 首道 | `nihdeijr` |

微软、搜狗、紫光用 `;` 输入韵母 `ing`，例如微软双拼 `bzj;` 是「北京」。
只有当前音节能和 `;` 拼成有效编码时才把它当韵母，其他位置仍可输入分号。

键盘布局可选 `qwerty`、`dvorak`、`dvorak-mod`（原 `dvorak4tzx`）和 `colemak`（也接受 `colmak`）。
终端按收到的美式 QWERTY 字符重映射，影响普通命令、输入、搜索和 `:wq` 等命令行操作。
**如果系统已在用所需布局，终端保留 `qwerty` 即可**，避免二次转换。
网页的「物理键」使用 `e.code` 读取物理位置，「字母」使用系统产生的 `e.key`。

```sh
szvim --export-layout dvorak-mod my-keys.json
# 编辑 my-keys.json 后，按路径加载
szvim --layout ./my-keys.json note.txt
export SHOUZIBILU_KEYBOARDLAYOUT="$PWD/my-keys.json"
```

四种内置布局都能导出。直接指定输出文件会拒绝覆盖已有文件。网页的布局菜单也能导入、导出这份 JSON。
键名是物理键位，每对字符依次为普通键和 Shift 键。只写一部分键时，其余沿用 QWERTY。
例如下面的文件交换 `Q` 和 `I`，按物理 `Q` 就会进入 Insert。空格键的两个字符须相同。

```json
{"KeyQ": ["i", "I"], "KeyI": ["q", "Q"]}
```

### 候选翻页键与英文连字符

默认在中文状态下直接输入 `time-to-go`，按回车或空格即可原样上屏。输入第一个 `-` 后，整个单词保留在预编辑区，
左右键可以逐字符修改，Esc 取消。要在中文后加连字符，先选字，再按 `-`。

```sh
export SHOUZIBILU_PAGING_KEYS='[]'   # 平时只用方括号和 PageUp / PageDown
szvim --paging-keys none note.txt   # 本次只用 PageUp / PageDown
szvim --paging-keys '-=' note.txt   # 有候选时用减号、等号翻页
```

按布局转换后的字符填写，每两个符号依次表示上一页、下一页。可以组合多对，如 `,.[]` 或 `[]<>`。
只接受不重复的 ASCII 标点，保留拼音分隔符 `'` 和双拼用的 `;`。翻页键只在有候选时生效。
若将 `-` 设为翻页键，输入带连字符的英文前可先切换到英文模式。

## 按键速查

### Normal 与 Visual

| 操作 | 按键 |
|---|---|
| 进入插入模式 | `i a I A o O` |
| 移动 | `h j k l`、方向键、`0 ^ $`、`gg G`、`w b e`（每个汉字一词） |
| 行内查找和配对 | `f F t T` 后接字符，`%` 跳到配对括号或引号 |
| 操作符 | `d c y > <` 加移动或文本对象，`dd cc yy >> <<` 操作整行 |
| 文本对象 | `iw aw`、引号、括号，含中文弯引号、（）【】《》「」。例如 `ci"`、`da(` |
| 删除、粘贴、撤销 | `x p P u`，一次插入含组词作为一组撤销 |
| 重复修改 | `.` 在新位置重复上次修改，包括 `ciw` 到 Esc 之间已上屏的内容 |
| 合并和替换 | `J` 补空格合并下一行，`gJ` 直接合并，`r` 加字符替换，`r` 加回车拆行 |
| 选择 | `v` 按字符、`V` 按整行、`Ctrl+V` 按矩形块。`o` 交换两端，重复当前选择键或按 Esc 退出 |
| 重选 | `gv` 恢复上次选区及其模式。在 Visual 中按 `gv` 交换当前和上次选区 |
| 选区操作 | `d x` 删除、`c` 修改、`y` 复制、`p P` 粘贴、`r` 替换、`> <` 缩进。块选还可用 `I A` 批量插入 |
| 选区搜索 | Visual 下 `*` 按原文搜索，含中文、跨行和 `.*` 等字面字符。自动回绕，`n N` 继续 |
| 输入搜索 | `/` 向前、`?` 反向，支持拼音选词和英文直输。实时跳转、高亮，回车接受，Esc 取消 |
| 取消 | Esc、`Ctrl+[`、`Ctrl+C` 等效。Normal 下清除高亮，仍可用 `n N` 找回 |

**重复**　在 `one longer last` 的第一个词上按 `ciw`，用拼音输入「你好」，按 Esc。再按 `w.w.`，
结果是 `你好 你好 你好`。每次 `.` 都重新找当前位置的词，复用已上屏的文字，不再选词或调频。每次可用 `u` 单独撤销。

**行选**　`Vjd` 删除当前行及下一行。`Vky` 复制当前行及上一行，再用 `p` 粘到当前行下方。
`Vjj>` 缩进三行，`gv` 重新选中这三行，再按 `>` 或 `<` 调整。连按 `Vjj>>gv` 也可以重选。

**块选**　`Ctrl+V` 后用 `hjkl` 框选，`I` 在各行左边插入，`A` 在右边追加。也可用 `$A`
追加到各行末尾。先在第一行输入中文或英文，上屏后按 Esc 应用到其余行，`u` 一次撤销整次修改。
块选按显示列计算，汉字按完整字符处理。选区边界落在 Tab 内时，编辑会把接触到的 Tab 拆成空格，
保留选区以外的列。块选后按 `r#`，每个选中的显示列填一个 `#`，包括 Tab 占用的列。
网页插入模式保留 `Ctrl+V` 的粘贴行为。

范围刻意保持精简，支持单缓冲区和字面搜索。没有宏、计数、正则、
语法高亮或 Tree-sitter。核心按 Unicode 码点移动，扩展汉字和单码点 emoji 不会被拆成两个代理单元。
组合音标、ZWJ 表情等多码点字形可能需要多次移动。

### 行号与缩进

Normal 下输入命令后按回车。网页也可以点工具栏的「行号」和「展开 Tab」。
网页记住这两个开关，终端设置只影响当前会话。终端状态栏 `行:列` 的行号右对齐、列号左对齐，分别至少占三格。

| 命令 | 效果 |
|---|---|
| `:set nu!` 或 `:set number!` | 切换行号，默认开启。`:set nu` 开，`:set nonu` 关 |
| `:set noet` 或 `:set noexpandtab` | Tab 和缩进写入制表符，适合 Makefile 的命令行 |
| `:set et` 或 `:set expandtab` | 恢复默认，Tab 用空格补到下一个 4 列制表位 |
| `:set et!` | 切换是否展开 Tab |
| `:set` | 显示当前设置。`tabstop` 和 `shiftwidth` 固定为 4 |

修改开关只影响接下来的按键，不改写文件中已有的 Tab 或空格。

### Insert 与 Search

- 小写字母输入拼音，`'` 分隔音节。空格选首项，`1–9` 选当前页候选。回车将拼音原样写入。
- 预编辑时 `← → Home End` 在音节边界间移动，只查光标前的前缀。选完前缀可以接着选余下的字。
  Insert 会学习选词和分段组成的新词，搜索不会改变词频。
- 有候选时，默认用 `,` 或 `[` 上一页，`.` 或 `]` 下一页，PageUp / PageDown 始终可用。到首页或末页后停住。
  未绑定的 `-` 保留英文原文，其他普通标点先提交首选。拼音组字时 Shift 加字母提交首选并写入大写字母。
- 单按 Control、Shift 或 `F2` 切换中英文。Esc 先清掉未提交的拼音，再按一次回到 Normal。
- Insert 中在文首或空白后输入 `,check` 再按空格可写入 ✅。普通逗号后跟空格不会打开动态词。

## macOS 系统输入法

常规模式直接在当前应用输入。设置里可以调整拼音方案、键盘布局、码表、启动语言、语言模型、动态词和候选布局。
「输入 → 候选翻页键」默认用 `, .` 逐行、`[ ]` 翻页，保留 `-` 输入 `time-to-go` 等英文单词。
「输入 → 每行候选」控制常规输入每行显示的数量，可选 1–10 个，默认 9 个。长文本可以使用当前应用自己的编辑功能，或运行独立的 `szvim`。

```sh
make macos-settings  # 构建并单独打开设置，无需安装
make macos-install  # 安装或更新用户目录中的输入法，再从系统设置添加并切换
```

输入法只处理当前应用交给它的组字和候选事件，不读取或改写应用中的其它文本。详见[输入法说明](macos/README.md)。

## Android 系统输入法

手机上使用[四向滑键](docs/mobile-keyboard/README.md)。点按键组查看放大镜，斜滑到四角选键，松手输入。
方向键独立，按住连续移动。默认自然码，支持全拼和九种双拼。

```sh
make android       # 生成可侧载的 dist/shouzibilu-android.apk
make android-test  # 在开发机对比移动端与桌面端候选
```

安装后打开「手自笔录」，按提示启用、切换并试写。详见[构建与试用说明](android/README.md)。

## Python 和 pip

在虚拟环境中安装本地源码。构建时用 scikit-build-core 和 nanobind，Python 3.9 及以上。

```sh
python3 -m pip install .
python3 -m shouzibilu                              # 查看入口说明
python3 -m shouzibilu.szvim --help                 # 查看全部编辑器参数
python3 -m shouzibilu.szvim --shuangpin xiaohe note.txt
szvim note.txt                                     # 与 .szvim 相同
python3 -m shouzibilu.install --print-path         # 仅显示包内二进制的位置
python3 -m shouzibilu.install                      # 复制到 ~/.local/bin/szvim
python3 -m shouzibilu.install --dir ./bin          # 或指定目录
```

wheel 编译并携带完整的 `szvim` 和 Python 扩展。pip 安装后即可使用 `szvim`。
若要在虚拟环境之外使用，可运行 `shouzibilu.install` 复制单文件程序。它不会修改 PATH，已有同名文件时需显式加 `--force`。
旧用法 `python3 -m shouzibilu --ziranma note.txt` 仍可启动编辑器。

包也提供无界面的编辑器，适合脚本与按键回放。

```python
from shouzibilu import Editor

e = Editor()
for key in "inihao nihao ":
    e.key(key)
e.key("Escape")
for key in "0vl*":
    e.key(key)
assert (e.text, e.highlight, e.cursor) == ("你好你好", "你好", 2)
saved = e.dump_user()
```

`Editor(text="", *, shuangpin=None, ziranma=False, lm=True, config=None)` 接受初始正文与引擎配置。
例如 `Editor(shuangpin="xiaohe")`。`ziranma=True` 保留兼容。脚本直接传入逻辑按键，没有物理键重映射。
`key` 一次接收一个字符或命名按键（如 `"Control"`、`"Ctrl+V"`、`"ArrowLeft"`），`paste` 直接写入字符串。
`selection` 为左闭右开的码点区间。块选时它折叠在光标处，`ranges` 给出每行的选区。
`line_numbers` 与 `expand_tab` 返回当前开关，`command` 和 `message` 是正在输入的命令与反馈。
`query`、`segment` 分别给出候选与音节边界。`candidates` 是当前页，`page` 从 0 开始，`pages` 是总页数。
下次创建时传入 `config={"user_freq": saved}` 可恢复学习记录。

## 网页和 npm

直接体验可运行 `make demo`，在浏览器打开 [localhost:8000](http://localhost:8000/)。
网页默认全拼，`nihao` 加空格输入「你好」。双拼、模糊音、标点和候选翻页键可以切换。模糊音既有总开关，也可在「逐项设置」中分别启用 `in/ing`、`an/ang` 等规则。
布局默认 QWERTY，支持上面列出的全部布局和自定义 JSON。虚拟键盘按当前双拼方案显示声母和韵母提示。
页面底部可展开触屏虚拟键盘。词典和语言模型首次下载后会进入浏览器缓存，正文、学习数据、设置和动态词草稿保存在当前站点的 localStorage。

在自己的应用中，使用 `@cubao/naive-pinyin/browser` 入口。先运行 `make npm`，
再在应用项目中 `npm install /path/to/shouzibilu/npm`，或安装本地打好的 tgz。

```js
import { attachVim } from "@cubao/naive-pinyin/browser";

const vim = await attachVim("#editor");  // <textarea id="editor"></textarea>
vim.focus();
// 卸载组件时调用 vim.destroy()
```

也可传入容器 DOM 节点，读取 `vim.textarea.value` 获取正文。默认全拼，双拼可用 `{ shuangpin: "xiaohe", layout: "dvorak-mod" }`。旧选项 `{ ziranma: true }` 仍可用。
打包工具若不处理 `new URL(..., import.meta.url)`，需复制静态资源并设置 `assetsBase`。
原有 Node `createEngine`、`imeEditor.attach` 与虚拟键盘继续可用。
完整示例、静态文件清单和生命周期见 [npm/README.md](npm/README.md)。

## 代码与构建

| 路径 | 分工 |
|---|---|
| `editor/` | 模式、移动与文本对象、选区和搜索、撤销、组词和选词。`bridge.cc` 负责 DOM 的 UTF-16 偏移转换 |
| `naive_pinyin/` | C++17 拼音引擎，含词典、全拼与双拼、模糊音、词格、语言模型和调频 |
| `terminal/` | POSIX 终端、按键协议、屏幕、文件保存和嵌入资源 |
| `python/` | Python API、扩展模块和命令行入口 |
| `ime-editor.js`、`virtual-keyboard.js` | 浏览器按键、候选窗、光标与选区、行号、触屏键盘 |
| `index.html`、`wasm/`、`data/` | GitHub Pages 从仓库根目录直接部署，含编译产物和紧凑数据 |
| `macos/` | InputMethodKit 系统输入法、原生设置和候选窗，见 [安装说明](macos/README.md) |
| `third_party/` | 直接引入的 fast_float、mio、yyjson 和 unordered_dense 源码 |
| `tests/`、`tools/` | 原生、伪终端、浏览器与包测试，离线数据转换和质量评测 |

原生与 Python 直接使用 C++ 类型。WebAssembly 导出 `np_editor_create/step/destroy`，
每个视图只维护一个编辑会话。单次事件借用当前输入引擎，切换方案时保留正文、寄存器与撤销历史。
原有 `np_query` 仍返回 `text/consumed/score/segments`。
C 接口和生命周期见 [c_api.h](naive_pinyin/include/naive_pinyin/c_api.h)。

```sh
make test                 # 原生单元测试
make vim-test             # 真实进程和伪终端，含读写、修饰键、块选和退出恢复
make vim-dist             # 把单文件程序及许可打包到 dist/
make regression           # 同时跑无 LM 和有 LM 的排序回归
make cli
./build/native/cli --lm data/wanxiang.gram.bin data/naive_pinyin.dict.txt '{}' wanxiangpinyin "xi'an"

# szvim 运行时选择一份完整码表，首次加载后会自动生成 .npdict 缓存
szvim --dict ./my.dict.txt notes.txt

make layouts              # 修改 ime-editor.js 布局后，同步终端和 macOS 用的键位表
make ziranma              # 从 C++ 双拼定义更新自然码 JSON
make wasm smoke           # 需 em++，构建并用 Node 验证
make npm-test             # 组装 npm/ 并验证引擎和编辑会话
make npm-pack             # 自测通过后在 dist/ 生成 .tgz
make e2e                  # Playwright + Chromium，缺依赖时会跳过
E2E_BROWSER=webkit make e2e   # 同一组测试也能用 firefox 或 webkit
make pip-test             # uv 构建 sdist、wheel，并在隔离环境安装测试
make macos                # 只构建 macOS 系统输入法
make macos-test           # 原生输入、设置和候选窗测试，不安装输入法
```

macOS 的 Makefile 默认用 `xcrun` 选择 SDK。若用其他构建工具遇到链接错误，
可先 `export SDKROOT=$(xcrun --sdk macosx --show-sdk-path)`。
未安装 emsdk 时，`make demo` 和 `make npm` 可直接使用仓库内的 WASM。

## 发布

两个包独立发版。GitHub Actions 只在手动选择远端 `dev`、勾选 `publish` 且构建和测试均通过后上传。
推送分支、打标签、提 PR 都不会发布。请先把工作流和要发布的版本合入 `dev`。

### 首次配置

在 [GitHub Environments](https://github.com/cubao/shouzibilu/settings/environments)
为 `pypi` 和 `npm` 分别选择 **Selected branches and tags**，只添加分支 `dev`。
两个发布任务均通过 OIDC 取得短期凭证，无需在 GitHub 保存包仓库令牌。

| Trusted Publisher 字段 | PyPI | npm |
|---|---|---|
| 项目或包 | `shouzibilu` | `@cubao/naive-pinyin` |
| Owner / Organization | `cubao` | `cubao` |
| Repository | `shouzibilu` | `shouzibilu` |
| Workflow 文件名 | `wheels.yml` | `npm.yml` |
| Environment | `pypi` | `npm` |

- PyPI 首次发布前在 [Trusted Publisher Management](https://pypi.org/manage/account/publishing/)
  添加 GitHub pending publisher。已有项目在项目的 Publishing 页面配置。
- 在 [npm 包设置](https://www.npmjs.com/package/@cubao/naive-pinyin/access) 的 Trusted Publisher
  选择 GitHub Actions，允许 `npm publish`。也可按 [npm 文档](https://docs.npmjs.com/cli/v11/commands/npm-trust/)
  用有写权限且已启用双因素认证的账号执行以下命令。

```sh
npm trust github @cubao/naive-pinyin --repo=cubao/shouzibilu \
  --file=npm.yml --env=npm --allow-publish --registry=https://registry.npmjs.org
```

### 每次发版

先更新对应的版本号，Python 在 `pyproject.toml`，npm 在 `npm/package.json`。
发布 npm 前确认仓库内的 WASM 已更新。登录 GitHub CLI 后可用以下命令，
也可在 [Wheels](https://github.com/cubao/shouzibilu/actions/workflows/wheels.yml)
或 [npm](https://github.com/cubao/shouzibilu/actions/workflows/npm.yml) 页面点 **Run workflow**。

```sh
make check_releases    # 两个工作流都只构建和测试，产物保留 7 天
make release_to_pypi   # 只发布 Python 包
make release_to_npm    # 只发布 npm 包
```

Wheels 从同一个源码包构建 Linux 和 macOS 的 x86-64、ARM64 wheel，覆盖 CPython 3.9–3.15。
每个 wheel 都会安装到隔离环境，运行 Python API 和 `szvim` 伪终端测试。PR 每个平台只测 3.12。
重跑同一次发布可补齐缺失文件，PyPI 已有的文件会跳过。代码变化后须换新版本。

npm 先离线安装并测试实际的 `.tgz`，再上传同一文件。也可以选择本地发版，
先用 `make npm-dry-run` 演练，用 `npm whoami --registry=https://registry.npmjs.org`
检查登录状态，必要时运行 `npm login --registry=https://registry.npmjs.org`。
确认版本后运行 `make npm-publish`。同一个版本只需发布一次。

## 万象 Lite 词库与排序

所有客户端共用一份简体词库和一份搭配模型。全拼输入 `wanxiangpinyin`，自然码输入
`wjxdpnyn`，都会得到“万象拼音”。拼音键无声调和辅助码，ü 写作 `v`。
全拼 `luewei` 和 `lvewei` 都能输入“略微”，调频统一记在 `lve wei` 下。

- `data/naive_pinyin.dict.txt` 来自[万象 Lite 的默认列表](https://github.com/amzxyz/rime-wanxiang/blob/1cfd0b0aef6f1be3cdf31b9240370135eb77ebc0/custom/wanxiang_lite.dict.yaml)。
  按顺序读取[字表、基础、错音、多音、地名、名人和艺人](https://github.com/amzxyz/rime-wanxiang-data/tree/20836e9d4fad502e2804e0a6b91c1072312b2bdc/dicts)七张表，
  合并去调后相同的读音和词，取最高权重。同音词按原始权重降序排列，权重相同时保留源表顺序。
  共有 1,493,612 个拼音键、1,753,379 个词条，约 47.0 MiB。
- `data/wanxiang.gram.bin` 从[万象简体 LTS 模型](https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS)
  `wanxiang-lts-zh-hans.gram` 提取。按长度筛选 2–6 字的搭配和句尾记录，保留 1,899,142 项，
  增量以 1/8 为单位量化，共约 12.0 MiB。运行时直接查询这份紧凑表，无需安装 Rime。

词典 v3 的分数为 `round(1000 × ln(max(1, weight)) / 18.4)`，上限 1000。
缺失、异常或零权重的词条保留为 0 分。用户词典的分数后可加 `!`，仅排除自动拼句，仍能直接选词。
完整命中词典的候选优先，之后是词格整句和前缀词。词格先找词典能覆盖的最长输入，
同等覆盖下优先比较音节数最少的切分，结合词频、最近两个词与新词的搭配以及调频打分。
模型缺失或校验失败时自动用同一份词典做 unigram 分段解码。

### 重建数据

普通构建使用仓库内的成品。需要重建时，在项目根目录执行 `make dict`，会同时生成上述两个文件。
转换器优先读取 `../rime-wanxiang-data/dicts/`。没有同级仓库时自动下载固定提交的七张表。
LTS 模型首次重建时下载，原始文件缓存在 `build/wanxiang-data/`。
[词表清单](tools/wanxiang-dict.sha256)和[转换脚本](tools/build_dict_wanxiang.py)记录源文件的 SHA-256。
核验与转换全部成功后才替换成品。更新数据后运行 `make regression` 和 `make wasm smoke`。

### 公开样例复测

取[历史评测集 48939e0](https://github.com/metasequoiaime/msime/tree/48939e0bf2341ceb47064ec1306c98088ca91ad8/resources/eval)，
使用各版本内置词典与模型，全拼、无用户学习记录。候选须消耗全部输入并与目标文本完全相同。

| 测试集 | 条数 | f45769d 首选 | 万象首选 | f45769d 前五 | 万象前五 |
| --- | ---: | ---: | ---: | ---: | ---: |
| quanpin-words-v2 | 23,295 | 77.73% | 76.93% | 98.45% | 98.08% |
| sentences-neutral-v1 | 1,105 | 53.94% | 65.16% | 82.90% | 90.59% |
| sentences-particles-v1 | 103 | 88.35% | 91.26% | 97.09% | 100.00% |

两组整句的命中率提高，单词组略降。单词首选变化主要来自同音词的权重差异。
用含 `input` 和 `gold` 两列的 TSV 可以复测，样例文件由评测者提供。

```sh
make cli
python3 tools/evaluate.py /path/to/eval/quanpin-words-v2.tsv \
  /path/to/eval/sentences-neutral-v1.tsv /path/to/eval/sentences-particles-v1.tsv
```

## 数据来源与许可

万象词库和搭配模型由 amzxyz 与 [rime-wanxiang-data 贡献者](https://github.com/amzxyz/rime-wanxiang-data)
提供，按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 分发。
再分发时请保留 [NOTICE.md](NOTICE.md) 中的来源、署名与修改说明。
项目代码按 [GPL-3.0-only](LICENSE) 分发。词格解码与双拼键位的历史代码来源也列于 NOTICE.md。

感谢 [librime](https://github.com/rime/librime) 提供音节切分与整句匹配的设计参考，
yyjson 提供 JSON 解析与序列化。
终端前端参考了 [BusyBox vi](https://github.com/mirror/busybox/blob/master/editors/vi.c)
的单文件编辑思路，编辑逻辑由本项目独立实现。
