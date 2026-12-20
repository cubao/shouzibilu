# macOS 输入法（手自笔录）

用手自笔录时，平时直接在当前应用打字。需要改写一段话时，按 **Control + Shift + V**
打开 Vim 浮窗，修改草稿，再按 **Control + Return** 保存回原处。输入法菜单里也能打开浮窗和设置。

常规输入和浮窗共用 `naive_pinyin` 词典与用户词频。浮窗使用和终端、网页相同的
[C++ 编辑核心](../editor/)，支持拼音预编辑、查找、文本对象、可视块和撤销。
AppKit 绘制浮窗和候选，无需另装 Vim 或加载网页。

## 构建与安装

在仓库根目录运行 `make macos-settings` 即可构建并打开设置窗口，先试设置和候选查询。
也可以直接从命令行启动，关闭窗口后退出。

```sh
make macos
build/macos/Shouzibilu.app/Contents/MacOS/Shouzibilu --settings
make macos-install  # 安装或更新 ~/Library/Input Methods/Shouzibilu.app 并注册、启用
```

安装后在 **系统设置 → 键盘 → 输入法** 添加「手自笔录」，然后从菜单栏切换。
已安装旧版时先保存浮窗草稿，安装命令会退出正在运行的旧版。
设置可以从输入法菜单的「手自笔录设置…」打开。`--settings` 使用同一份用户配置，
单独打开它不会注册或切换输入源。

## 设置

| 页面 | 可以做什么 | 对应命令行选项 |
|---|---|---|
| 输入 | 全拼或九种双拼，含自然码、小鹤、微软等 | `--full`、`--shuangpin`、`--ziranma` |
| 输入 | 跟随系统、QWERTY、Dvorak、Dvorak (Mod)、Colemak 或载入自定义 JSON，支持导出内置布局 | `--keyboard-layout`（含别名）、`--export-layout` |
| 输入 | 启动时用英文、二元语言模型、候选数上限、每行候选、逗号动态词 | `--english`、`--no-lm` 及输入法选项 |
| Vim 编辑 | 打开快捷键、初始范围、行号和 Tab 展开 | 浮窗选项，后两项也可在会话中用 `:set` 调整 |
| 工具 | 用已应用的配置查询候选 JSON、打开配置目录 | `--query` |
| 工具 | 注册、启用、选中、停用输入源，退出服务 | `--install` / `--register-input-source`、`--enable-input-source`、`--select-input-source`、`--disable-input-source`、`--quit` |
| 帮助 | 常用按键和命令行用法 | `--help` |

默认全拼、跟随系统键盘布局。指定布局后，按物理键位映射拼音、英文和 Vim 命令，
粘贴内容保持原样。自定义键位表与 [szvim 格式](../README.md#选择双拼和键盘布局) 相同，
只需列出相对 QWERTY 的改动。载入后请保留原文件，设置里记录的是路径。

**设置 → 输入 → 每行候选** 控制常规输入的列数，可选 1–10 个，默认 9 个。
点「应用设置」后开始下一次组字即可看到变化。「候选数量上限」控制一次查询返回的总数。
Vim 浮窗和 szvim 仍然每页显示 9 个候选。

点「应用设置」后会先验证配置、加载引擎，再原子写入配置文件。正在运行的服务会重读设置，
新浮窗采用新的初始编辑选项。已有的自定义双拼码表会显示为「沿用 config.json 的双拼配置」，
切换拼音方案才会替换它。手工配置的模糊音、用户词和其他高级参数会保留。
文件有语法错误或在窗口打开期间被改动时，先检查文件，再关闭并重新打开设置。

```sh
# 不经过 IMK 直接查候选，按当前设置中的方案输入编码
build/macos/Shouzibilu.app/Contents/MacOS/Shouzibilu --query nihao  # 全拼
build/macos/Shouzibilu.app/Contents/MacOS/Shouzibilu --query nihk   # 自然码
```

## Vim 浮窗

焦点留在原输入框，浮窗接管系统交给输入法的按键。打开前请先确认或取消常规输入的组字。
浮窗不会发送模拟按键，也不会自动使用剪贴板。系统或应用可能先处理自己的快捷键，
这时可从输入法菜单打开，或在设置里改用 Control 加反引号、F6 或仅菜单。
使用 Dvorak 等布局时按该布局上的 `V`。在 Chrome 中建议用 `Ctrl+N` 和 `Ctrl+P`
切换范围，网页可能会先收到 `Tab` 并将焦点移到下一个输入框。

| 操作 | 用法 |
|---|---|
| 进入和退出插入 | `i` 在当前字符前插入，`a` 在后面插入，`A` 追加到行尾。Esc 先取消组字，再退到普通模式 |
| 改写与查找 | `hjkl`、`diw`、`v`、`V`、`Ctrl+V`、`u`、`/` 等沿用 [szvim 按键](../README.md#按键速查) |
| 拼音 | 按 `i` 插入或按 `/` 搜索后，单独按下再放开 Shift 或 Control，或按 F2 切换中英文。空格或 `1–9` 选词。搜索不学习 |
| 切换范围 | 普通模式下 `Ctrl+N` 下一个、`Ctrl+P` 上一个，也可点右上角的范围按钮。应用转交 Tab 时可用 `Tab` 和 `Shift+Tab` |
| 写回并关闭 | 点保存、按 `Control + Return` 或在普通模式输入 `:w`、`:wq`、`:x` 后回车。先确认或取消未完成的拼音 |
| 退出 | `:q` 在有改动时提醒，`:q!` 直接放弃。有改动时点两次「取消」也可放弃 |
| 剪贴板 | 「复制草稿」复制当前范围，有范围外改动时复制整个已载入的草稿。「粘贴」按纯文本插入 |

**自动范围** 优先使用已有选区。没有选区时，单行输入框显示当前行，短的多行纯文本
（至多 4,096 个 UTF-16 单元）显示全文。检测到多种样式、粗体、链接、长文或只能读取
局部时，从当前行开始。每次最多请求光标附近 16,384 个 UTF-16 单元。无法确认全文时，
多行按钮标为「附近多行」。范围取决于应用开放的文本和样式，浮窗不会读取网页 DOM。
Chrome 有时只提供光标两侧的一小段文字，也可能不报告全文长度。即使文本框很短，
此时也会优先显示当前行或选区。切到「附近多行」可以查看已读到的上下文。

**切换范围会保留改动。** 从多行切到当前行时，使用浮窗光标所在的行。切换会重置当前
视图的撤销记录、寄存器和搜索状态。若其他范围也有改动，按钮显示「保存全部」。
书写中可以先在一行里改几个字，再切到多行调整上下文，最后一次保存全部修改。

### 富文本与写回限制

在「前面**加粗文字**后面」的「前」字上打开浮窗，按 `llla`，插入「了」后保存。
能按范围写回的应用只收到「粗」和「文」之间的一次插入，预期是「前面**加粗了文字**后面」。
相同的字连续出现时，编辑器记录的实际位置能区分要改的是哪一个字。
浮窗用统一字号显示文字，能预览应用提供的粗体、斜体、链接、下划线和删除线。
链接只作标记，不能在浮窗中打开。

| 应用提供的能力 | 浮窗行为 |
|---|---|
| 能读取正文、指定替换范围 | 只提交变化片段，按位置从后向前写回，每次都读回核对文字 |
| 只能读取已知的选区 | 仅编辑这段文字，保存时一次替换整个选区，样式取决于应用 |
| 只有可确认的空光标 | 从空草稿开始，在原光标处插入 |
| 不能确认选区、读取原文失败且存在选区、选区过长 | 只能编辑和复制草稿，不自动覆盖选区 |
| 系统开启安全键盘输入 | 拒绝打开浮窗 |

- 保存前检查当前客户端、选区和已载入的原文。原位置或文字变动会阻止写入。
  切出应用时浮窗隐藏。同一输入会话中，重新打开时会核对未保存的草稿，无法确认原位置就只允许复制。
  草稿只存内存，关闭输入会话或退出服务会丢失。插入时确认拼音候选会更新词频，放弃草稿不会撤销学习。
- 局部插入尽量沿用相邻文字的样式。等字数改写按原格式分段，不等长替换以起始字符的格式为准。
  保存时以完整组合字符为单位提交，保留未编辑的换行。涉及附件占位符的替换或超过 128 处改动会停止。
- Chrome 可能忽略空字符串替换。纯删除时，必要时会连同一个相邻字符一起替换并保留该字符。
  应用延迟返回文字时，浮窗会短暂等候并重复读取，每处修改只发送一次。删空输入框时，
  即使网页已清空，应用也可能仍返回旧文字。看到「应用未确认」时请先核对网页，
  如果已经清空，可用 `:q!` 关闭浮窗。
- [文本输入的替换接口](https://developer.apple.com/documentation/appkit/nstextinputclient/inserttext%28_%3Areplacementrange%3A%29)
  无法保证应用采用传入的样式，也不提供多处修改的原子事务。某些编辑器会忽略范围、改变换行、延迟更新
  或过滤格式。写后不符时会停止后续修改并保留草稿，**已经发出的修改可能已生效**。
  请核对原文，必要时用应用自身的撤销，再复制草稿。仅选区和光标插入模式只发送一次，无法完整验证结果。

### 验证

```sh
make test           # 核心编辑、位置跟踪、随机编辑和撤销
make macos-test     # 临时配置、真实 NSTextView 和本地 WKWebView，无需注册输入法
make macos-settings-test  # 在有桌面的登录会话中短暂打开设置，检查窗口和前台状态
open macos/Tests/fields.html  # 安装后，在浏览器中手动验证输入框、多行和粗体
```

`make macos-test` 用适配器把原生控件接到输入法的读写接口。实际应用向 IMK 提供的能力
可能不同。可用[本地测试页](Tests/fields.html)逐项试用，富文本下方会显示当前 HTML。
修改图标生成程序后运行 `make macos-icons`，一并更新菜单栏模板和应用图标。

**用已安装的输入法测试 Chrome**　需要已安装的 Google Chrome、Node.js 和 Playwright。
选中手自笔录，使用跟随系统的键盘布局、中文输入、默认快捷键和自动范围。驱动程序需要
发送键盘事件的权限，这项权限仅供测试。运行时请让临时的 Chrome 窗口保持在前台。

```sh
npm install --prefix build/macos/e2e --no-save playwright
E2E_PLAYWRIGHT="$PWD/build/macos/e2e/node_modules" make macos-chrome-test
```

测试只打开本地页面，使用独立临时浏览器配置，检查单行、多行、选区、加粗文字、空框、
长文局部编辑、切换中英文和放弃修改。测试结束后关闭该窗口并删除临时配置。
如果测试进程已有辅助功能权限，在命令前加上 `SZB_CHROME_MENU=1` 还会从输入法菜单
打开浮窗，反向切换范围并点「保存」。日常使用输入法无需为此授予权限。

## 安装到其它机器

两种分发包任选其一（`make` 都会在构建机自动编译 + ad-hoc 签名）：

```sh
make macos-dist   # 产出 build/macos/Shouzibilu-macos.tar.gz（命令行友好）
make macos-dmg    # 产出 build/macos/Shouzibilu-macos.dmg（普通用户友好：
                  # 目标机双击挂载即见 app，约 tar.gz/app 一半大小）
```

拷到目标机（AirDrop / U 盘 / scp 均可），然后在**目标机**上装到输入法
目录 `~/Library/Input Methods`——app 不会自装（双击只是启动 IMK 主循环），
且 dmg 里刻意不放 /Applications 软链接（拖过去完成不了安装）：

```sh
mkdir -p ~/Library/Input\ Methods
# tar.gz 路线：解包；dmg 路线：双击挂载后把 Shouzibilu.app 拖/拷进去
tar -xzf Shouzibilu-macos.tar.gz -C ~/Library/Input\ Methods/
# 若是经浏览器/聊天软件下载的（带隔离属性），先去掉：
xattr -dr com.apple.quarantine ~/Library/Input\ Methods/Shouzibilu.app
# 注册 + 启用
~/Library/Input\ Methods/Shouzibilu.app/Contents/MacOS/Shouzibilu --install
~/Library/Input\ Methods/Shouzibilu.app/Contents/MacOS/Shouzibilu --enable-input-source
```

然后在 系统设置 → 键盘 → 输入法 里添加/选中「手自笔录」（看不到就看
文末排障）。ad-hoc 签名在本机构建本机跑没问题；目标机若双击报
“无法验证开发者”，不要用双击启动——输入法是系统拉起的，不影响；
仍有疑虑可在 系统设置 → 隐私与安全性 里放行。

用户数据迁移（可选）：把本机 `~/Library/Application Support/Shouzibilu/`
整个拷到目标机同路径（`config.json` 双拼、`mappings.json` 动态词、
`user_freq.json` 调频与自造词、`*.dict.txt` 用户词表都在里面）。

## 常规输入按键

| 按键 | 行为 |
|---|---|
| 字母 / `'` | 组码（`'` 为音节分隔符） |
| 空格 / Tab / `1` | 上屏高亮行第 1 列 |
| `2`–`9`、`0` | 选择高亮行的对应列，`0` 选择第 10 列。该列没有候选时忽略 |
| ↑ / ↓ / `,` / `.` | 高亮行逐行移动（整行蓝底，窗口自动滚动） |
| ← / → | 组词光标按音节边界移动（查询只取光标前缀，供逐字/词确认） |
| Home / End | 组词光标到首 / 末音节边界 |
| PgUp / PgDn / `-` `=` `[` `]` | 翻页（±4 行） |
| 回车 | 原文上屏；Esc 清除；退格删码（并中止学习会话） |
| Shift 单击 | 切换中/英文 |
| Shift+字母 | 原文上屏已有输入，大写字母透给应用 |
| 空缓冲 `,` | 上屏「，」（动态词触发默认关闭，见下） |
| 标点 `，。？！；：（）【】《》` | 组字时顶上屏高亮行首列，再插对应中文标点 |
| Cmd/Ctrl/Opt 组合键 | 除打开 Vim 的快捷键外，交给应用 |

候选窗每页最多显示 4 行，默认每行 9 个，随光标移动。
光标行距屏幕底边不足一个面板高时自动翻转到行上方。

## 学习新词（与 web 版同语义）

连续**分次上屏**拼出的词会自动学习：比如词库没有「手自笔录」，打全码后
先选「手」、余码续组再选「自」、再选「笔录」——组字完成时整词
`np_learn_word("shou zi bi lu", "手自笔录")`，下次打全码直接出。

规则（`ime-editor.js` 的 sessionAccum/finishSession 同款）：

- 同一段组字里**上屏 ≥ 2 次**、拼出 **2-8 字**才学习（一次上屏 = 词库
  已有，只做调频）。
- 回车原文上屏 / 上屏动态词 / Esc / 退格会中止学习会话。
- 逐字/逐词确认：用 ← → 把组词光标左移到目标边界（候选随即只按
  光标前的码查询），选字后继续，与 web 版操作一致。
- 学习结果写入 `user_freq.json`（15 秒定时回写），重启后经
  `config.user_freq` 回灌词典，不丢。
- 想手动加词：在配置目录放 `*.dict.txt`（格式同
  `data/naive_pinyin.dict.txt`），菜单「重新加载词库与配置」生效。

## 动态词（`,` 开头触发，默认关闭）

空缓冲按 `,` 默认直接上屏「，」。可在设置中勾选「用逗号触发动态词」，或在 `config.json`
里加 `"dynamic_comma": true`，菜单「重新加载词库与配置」生效。
启用后空缓冲按 `,` 进入动态词模式：`,check` → ✅。精确匹配优先，
其余按 key 字典序；空格上屏首选，无匹配时输出「，」+已输字母。

映射表：`~/Library/Application Support/Shouzibilu/mappings.json`
（首次启动从内置默认表 `macos/mappings.json` 拷贝，可手动改）。
`eval:` 仅内置支持 `date` / `time` / `datetime` / `uuid` 四项
（web 版的任意 JS eval 在原生端不可用，其它 eval 项忽略）。

## 配置与词表（与 web/npm 版同格式）

用户目录 `~/Library/Application Support/Shouzibilu/`（输入法菜单
「打开配置目录」直达）：

- `config.json` 保存设置和额外的引擎配置。下面的例子选用小鹤双拼和 Dvorak (Mod) 键盘。
  ```json
  {
    "shuangpin": "xiaohe",
    "keyboard_layout": "dvorak-mod",
    "english": false,
    "no_lm": false,
    "max_candidates": 200,
    "candidate_columns": 9,
    "dynamic_comma": false,
    "vim_shortcut": "⌃⇧V",
    "vim_scope": "auto",
    "line_numbers": true,
    "expand_tab": true
  }
  ```
  `vim_scope` 还可选 `line` 或 `document`。`shuangpin` 可使用 [内置方案名](../README.md#选择双拼和键盘布局)
  或旧版的 `{"map": {"ni": "ni", "hk": "hao"}}` 结构。
- `bigram.bin` 可选，用来替代内置的紧凑语言模型。模型关闭或校验失败时沿用 unigram。
- `mappings.json` — 动态词映射表（见上）。
- `*.dict.txt` — 可选，追加用户词表，格式同 `data/naive_pinyin.dict.txt`
  （`拼 音 键<TAB>词:分,词:分`），后加载可提频。
- `user_freq.json` — 动态调频 + 自造词叠加层，自动维护。

改动后用输入法菜单的「重新加载词库与配置」生效。

## 导出用户词频统计

输入法菜单「导出用户词频统计…」：把 `np_dump_user` 全量（每次上屏的
segment 都计数，含自造词）写成 TSV（count 降序，表头
`count word pinyin`）到配置目录 `exports/user_freq_<时间戳>.tsv`，
并在 Finder 中定位。原始数据就是同目录的 `user_freq.json`（JSON）。


## 排障

**安装后菜单/系统设置里看不到「手自笔录」**：macOS 26 对新注册输入法的
目录有缓存。依次试：

1. 完全退出系统设置（Cmd+Q）重开，在 键盘 → 输入法 → + → 「简体中文」分组里找。
2. `killall TextInputMenuAgent; killall SystemUIServer` 后再看。
3. 重启 Mac（最可靠的刷新方式）。
4. 仍不行且同机的鼠须管能在添加窗口看到 → 是签名差异（ad-hoc 不被
   GUI 收录）：Xcode → Settings → Accounts 登录 Apple ID（免费即可）→
   Manage Certificates → + Apple Development，得到签名身份后重签：
   `codesign --force --deep --sign "Apple Development: 名字 (TEAMID)" ~/Library/Input\ Methods/Shouzibilu.app`。

**系统拒绝选中输入源**　如果 `--select-input-source` 返回错误（如 -50），请在系统设置里手动添加并切换。管理命令失败时会返回非零退出码。

**只能打字母、候选窗不出现**（2026-07 实测，两个叠加的坑）：

1. IMK 的事件分发选择器是 `handleEvent:client:`（IMKServerInput 协议；
   Apple 文档里的 `handle(_:client:)` 是它的 Swift 名）。只实现
   `handle:client:` 等于没有输入入口，IMK 退回 keybinding 通道
   （`NSKeyBindingManager interpretKeyEvents:`）：字母经默认
   `insertText:` 原样进应用。与 Squirrel 二进制核对过，它实现的也是
   `handleEvent:client:`。
2. keybinding 通道下订阅 `NSEventMaskFlagsChanged` 会让
   NSKeyBindingManager 对 FlagsChanged 事件调
   `charactersIgnoringModifiers`，断言抛 `NSInternalInconsistencyException`
   并毒化会话（Ctrl+Space 切入输入法后按键全废）。实现
   `handleEvent:client:` 后事件直送控制器，无此问题。

**候选窗有框无字**：`IMKCandidates` 默认文字纯黑，在深色 HUD 面板上
隐形；且 macOS 26 上设 `NSForegroundColorAttributeName` 等属性也救不
回来 → 弃用，自绘（`CandidatePanel.mm`）。

**输入法菜单项点了没反应**：菜单 action 挂 `NSApp.delegate` 在输入法
菜单路径下不触发，要挂在 `IMKInputController` 自身（Squirrel 亦然）；
打开目录用 `selectFile:inFileViewerRootedAtPath:` 而非 `openURL:`。

**运行日志**：`log stream --predicate 'process == "Shouzibilu"' --info`

## 实现位置

| 文件 | 分工 |
|---|---|
| `Info.plist`、`Sources/main.mm`、`Sources/Installer.*` | TIS 声明、IMKServer、独立设置入口和输入源管理 |
| `Sources/AppDelegate.*`、`Sources/Engine.*` | 共用引擎、配置验证和重载、词频回写 |
| `Sources/Preferences.*`、`Sources/Keyboard.*`、`Layouts.S` | 设置窗口、物理键位、共用终端布局表 |
| `Sources/InputController.mm`、`Sources/CandidatePanel.*` | IMK 会话生命周期、按键分流、常规组字和候选 |
| `Sources/VimSession.*`、`Sources/VimPanel.*`、`Sources/BufferView.*` | 范围、草稿、浮窗与可见行绘制 |
| `../editor/edit_plan.h`、`Sources/TextTarget.*` | 记录替换与撤销、生成局部改动片段、转换 UTF-16 范围、应用与核对修改 |

构建使用根 Makefile 和 `clang++ -fobjc-arc`。输入源管理参考鼠须管 Squirrel 的
`sources/InputSource.swift` 和 `sources/Main.swift`。
