# macOS 输入法（手自笔录）

手自笔录是一个基于 InputMethodKit 的中文输入法。它在当前应用中直接完成拼音组字、候选选择、动态词和用户词频学习，使用与终端和网页相同的拼音引擎。macOS 版本不提供浮动编辑器，长文本请使用当前应用自己的编辑功能或独立的 `szvim`。

## 构建与安装

在仓库根目录运行：

```sh
make macos-settings  # 构建并单独打开设置
make macos-install   # 安装或更新 ~/Library/Input Methods/Shouzibilu.app
```

安装后在 **系统设置 → 键盘 → 输入法** 添加「手自笔录」，然后从菜单栏切换。也可以直接构建应用：

```sh
make macos
build/macos/Shouzibilu.app/Contents/MacOS/Shouzibilu --settings
```

设置窗口使用同一份用户配置。`--settings` 不会注册或切换输入源。

## 设置

设置窗口包含输入、工具和帮助三页。

- 输入页可以选择全拼或双拼、键盘布局、候选数量上限、每行候选数、候选翻页键、切换到输入法时的中英文状态、启动时英文、语言模型和动态词。
- 输入法菜单和设置工具页可以选择 `dictionaries/` 目录中的完整码表。默认项使用应用内置码表，导入的文本码表会自动生成 `.npdict` 缓存。
- 工具页可以查询候选、管理输入源、打开配置目录。
- 帮助页列出常用按键和命令行选项。

应用设置后，正在运行的输入法服务会重新加载配置。用户目录位于 `~/Library/Application Support/Shouzibilu/`，其中包含 `config.json`、`mappings.json`、用户词表和用户词频。

## 常规输入按键

| 按键 | 行为 |
|---|---|
| 字母 / `'` | 组码，`'` 分隔音节 |
| 空格 / Tab / `1` | 上屏高亮行第 1 列（候选窗显示为 `1`） |
| `2`–`9`、`0` | 选择高亮行的对应列，`0` 选择第 10 列 |
| ↑ / ↓ | 高亮行逐行移动，默认也可用 `,` / `.` |
| ← / → | 组词光标按音节边界移动 |
| Home / End | 组词光标到首 / 末音节边界 |
| PgUp / PgDn | 翻页，默认也可用 `[` / `]` |
| 组字时的 `-` | 默认保留整个英文单词。输入 `time-to-go` 后按回车或空格，原样上屏 |
| 回车 | 原文上屏 |
| Esc | 清除组字 |
| 退格 | 删除编码并中止当前学习会话 |
| Shift 单击 | 切换中英文 |
| Shift+字母 | 拼音组字时原文上屏已有输入，大写字母透给应用。带连字符的英文可继续输入大写字母和数字 |
| 标点 | 组字时顶上屏候选，再插入当前设置的标点风格。简体默认将 `$` 变为 `￥`、`^` 变为 `……`、`\` 变为 `、` |
| Cmd/Ctrl/Opt 组合键 | 交给当前应用 |

候选窗每页最多显示 4 行，默认每行 9 个候选。输入法会在连续分次上屏组成新词时学习 2–8 字词语，动态词和搜索不会改变词频。
输入法运行时会在菜单栏显示状态图标，中文模式显示「中」，英文模式显示「英」。

## 配置与词表

`config.json` 保存输入方案和引擎配置。常用字段如下：

```json
{
  "shuangpin": "xiaohe",
  "keyboard_layout": "dvorak-mod",
  "dictionary": "default",
  "activation_mode": "chinese",
  "punct": "zh",
  "paging_keys": ",.[]",
  "english": false,
  "no_lm": false,
  "max_candidates": 200,
  "candidate_columns": 9,
  "dynamic_comma": false,
  "fuzzy": [["z", "zh"], ["in", "ing"], ["an", "ang"]]
}
```

`activation_mode` 控制切换到手自笔录时的状态，可选 `chinese`、`english` 或 `previous`，默认是 `chinese`。

`punct` 控制中文状态下的标点风格，可选 `zh`（简体中文，默认）、`tw`（繁体中文引号）或 `en`（英文 ASCII 符号）。设置窗口也可以切换这三项。

在「输入 → 候选翻页键」里选择预设或自定义，保存到 `paging_keys`。默认 `,.[]` 用逗号、句点逐行移动，
用方括号翻页。选 `none` 让所有标点退出候选导航，↑ / ↓ 和 PgUp / PgDn 始终可用。要恢复旧版键位可选 `,.[]-=`。

自定义时按键盘布局转换后的字符填写，每两个符号依次向前、向后移动，如 `<>` 或 `[]-=`。
符号须为不重复的 ASCII 标点，单引号和分号保留给拼音。逗号和句点配成一组时每次移动一行，其他组合每次移动四行。
未绑定 `-` 时，带连字符的英文可以用方向键逐字符修改，Esc 取消。若要在中文后加连字符，先选字再按 `-`。

设置窗口的「模糊音（逐项选择）」可以分别开启常用声母和韵母规则，其他规则可在
同一行输入 `ian/iang,uan/uang`。规则也能直接编辑 `config.json` 的 `fuzzy` 数组，
每项是 `["from", "to"]`。输入规则对称生效。

`dictionary` 为 `default` 时使用内置万象 Lite 简体码表。将完整码表放入 `dictionaries/` 后，可以在输入法菜单的「码表」子菜单或设置窗口选择它。完整码表会替换内置码表。
根目录的 `*.dict.txt` 仍然只在默认码表模式下作为附加词表加载。拼句使用内置的万象 LTS 紧凑搭配模型，`user_freq.json` 保存调频和自造词。
文本码表首次加载后会在旁边生成 `.npdict` 缓存。输入法菜单中的「重新加载词库与配置」会重新读取这些文件。

## 验证

```sh
make test
make macos-test
make macos-settings-test
```

`make macos-test` 在不注册输入源的情况下测试原生组字、候选和设置。它不会打开浏览器，也不会写入用户配置。

## 分发到其它机器

```sh
make macos-dist
make macos-dmg
```

将生成的应用复制到目标机的 `~/Library/Input Methods/`，再运行：

```sh
~/Library/Input\ Methods/Shouzibilu.app/Contents/MacOS/Shouzibilu --install
~/Library/Input\ Methods/Shouzibilu.app/Contents/MacOS/Shouzibilu --enable-input-source
```

如果系统设置中暂时看不到输入源，请退出并重新打开系统设置，必要时重启 `TextInputMenuAgent` 和 `SystemUIServer`。

## 实现位置

| 文件 | 分工 |
|---|---|
| `Info.plist`、`Sources/main.mm`、`Sources/Installer.*` | InputMethodKit 声明、服务入口和输入源管理 |
| `Sources/AppDelegate.*`、`Sources/Engine.*` | 共用引擎、配置验证、重载和词频回写 |
| `Sources/Preferences.*`、`Sources/Keyboard.*`、`Layouts.S` | 设置窗口和物理键位 |
| `Sources/InputController.mm`、`Sources/CandidatePanel.*` | 会话生命周期、按键路由、常规组字和候选窗 |

构建使用根目录 Makefile 和 `clang++ -fobjc-arc`。macOS 的 Makefile 默认用 `xcrun` 选择 SDK。
