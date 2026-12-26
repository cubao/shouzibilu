# @cubao/naive-pinyin

给一个 `textarea` 加上 Vim 模态编辑和离线中文输入。编辑器与拼音引擎用 C++17 实现，
编译为 WebAssembly，同一套代码也用于手自笔录的独立终端程序 `szvim` 和 Python 包。

## 浏览器

```html
<textarea id="note" rows="12" cols="72"></textarea>
```

```js
import { attachVim } from "@cubao/naive-pinyin/browser";

const vim = await attachVim("#note");
vim.focus();
```

把系统输入源切到英文。按 `i` 输入 `nihao` 和空格，重复一次，按 Esc。
依次按 `0vl*` 可选中第一处「你好」并跳到第二处，`n N` 继续搜索。
插入和搜索时单按 Control、Shift 或 F2 切换中英文。`Ctrl+Space` 留给系统。预编辑和候选跟随光标。
用 `v` 选字符、`V` 选整行、`Ctrl+V` 选矩形。块选后 `I`、`A`、`c` 支持多行输入，Esc 应用到其余行。
插入时 `Ctrl+V` 仍然粘贴。Normal 和 Visual 中的命令直接交给编辑器。
有拼音未上屏时，第一次 Esc 取消拼音，再按 Esc 回到 Normal。
有候选时 `,` 和 `[` 翻上一页，`.` 和 `]` 翻下一页，首页和末页不循环。

用 `ciw` 替换一个词，输入文字后按 Esc。移到另一个词按 `.`，即可复用刚才的修改。
重复中文时直接插入上屏结果，不会再次调频。`Vj>` 缩进两行，接着 `gv` 恢复原来的行选区。

`attachVim` 接受选择器、已挂载的 `textarea`，或 `div`、`section`、`article`、`main` 容器。
传入容器时会在其中创建一个新文本框。编辑时文本框照常发出可冒泡的 `input` 事件。

```js
const view = await attachVim(document.querySelector("#container"), {
  shuangpin: "xiaohe",   // 小鹤双拼，默认全拼
  layout: "qwerty",      // dvorak、dvorak-mod、colemak 或自定义布局表
  keyMode: "physical",   // 按键位置，也可用 "letter" 按字符
  punctStyle: "zh",      // "tw" 或 "en"
  lineNumbers: true,     // :set nu! 切换
  expandTab: true,       // :set noet 写入真实 Tab，:set et 恢复空格
  onSettings({ lineNumbers, expandTab }) {
    console.log(lineNumbers, expandTab);
  },
  onMode(mode, english) {
    console.log(mode, english);
  },
});

view.textarea.addEventListener("input", () => {
  console.log(view.textarea.value);
});

// 组件卸载时
const learned = view.dumpUser();
view.destroy();
```

### 双拼和键盘布局

`attachVim` 和 Node 的 `createEngine` 都接受 `shuangpin` 方案名。
默认 `full` 为全拼，内置自然码 `ziranma`、小鹤 `xiaohe`、微软 `microsoft`、搜狗 `sogou`、
智能 ABC `smartabc`、拼音加加 `jiajia`、紫光 `ziguang`、国标 `guobiao` 和首道 `shoudao`。
微软、搜狗、紫光可用 `;` 输入 `ing`。直接传名称无需下载额外码表，旧选项 `ziranma: true` 仍可使用。
传入已有的 `engine` 时，方案由该引擎决定。

物理键模式默认使用 QWERTY。可传 `"dvorak"`、`"dvorak-mod"`（也叫 `"dvorak4tzx"`）、`"colemak"`，
或传入 `szvim --export-layout qwerty` 导出的 JSON 对象。未定义的键沿用 QWERTY。
每个物理键对应普通和 Shift 两个字符，修改会应用于 Vim 命令和输入。

```js
const layout = view.getLayoutTable();
view.setOption({layout: {...layout, KeyQ: ["i", "I"], KeyI: ["q", "Q"]}});
```

### 视图和配置

- `view.getSettings()` 读取两个开关，`view.setOption({expandTab: false})` 可随时更新。`ts` 和 `sw` 固定为 4，原 `indent` 选项已由 `expandTab` 取代。
- `view.getSelectionRanges()` 返回左闭右开的 UTF-16 区间数组，块选时每行一个区间。原生 textarea 的连续选区在块选时折叠到光标位置。
- `view.getMode()` 返回 `{mode, english, composing}`。`view.sendKey({key: "i"})` 可注入按键。
- 传 `config: {user_freq: learned}` 恢复学习记录。`config` 也支持 `fuzzy`、`user_words`、
  `max_candidates` 和 `shuangpin.map`。应用自行决定记录的存储位置。
  `fuzzy` 是逐项生效的规则数组，例如 `fuzzy: [["in", "ing"], ["an", "ang"]]`。
- `lm: false` 跳过万象搭配模型。模型缺失或无效时回到 unigram 解码。
  `vim: false` 保留输入法并关闭模态编辑，`status: false` 隐藏状态行。
- `mappings` 是动态词表，例如 `{",check": "✅"}`。在文首或空白后输入 `,check` 并按空格即可。
  `eval:` 开头的值会执行 JavaScript，请只接受可信配置。
- `destroy()` 释放监听器、浮层和编辑会话，恢复原文本框的样式与位置。容器中新建的文本框会被移除。
  传入 `engine` 可借用同版本的引擎，调用方负责在所有视图销毁后释放它。

### 静态资源

原生 ES 模块可直接从 HTTP 静态目录导入 `./browser.mjs`，保持包内文件的相对位置。
打包器如果没有复制 `new URL(..., import.meta.url)` 引用的文件，
把以下文件放到站点的同一静态目录，并将 `assetsBase` 设为以斜杠结尾的 URL。

| 文件 | 用途 |
|---|---|
| `naive_pinyin.wasm` | 编辑器和输入引擎 |
| `naive_pinyin.dict.txt` | 万象 Lite 简体拼音词典，约 47.0 MiB |
| `wanxiang.gram.bin` | 万象搭配模型，约 12.0 MiB，`lm: false` 时无需加载 |
| `ziranma.json` | 仅 `ziranma: true` 时加载 |

```js
const vim = await attachVim("#note", { assetsBase: "/static/ime/" });
```

## Node

`createEngine()` 默认载入包内的万象 Lite 词典和搭配模型。拼音无需声调或辅助码。
传入自定义词典时只加载指定词典。

```js
const { createEngine, imeEditor } = require("@cubao/naive-pinyin");

async function example() {
  const engine = await createEngine({
    shuangpin: "ziranma",
    fuzzy: [["z", "zh"], ["in", "ing"]],
    max_candidates: 10,
  });
  console.log(engine.query("wjxdpnyn").candidates[0].text); // 万象拼音
  console.log(engine.query("nihkuijx").candidates[0].text); // 你好世界
  console.log(engine.segment("wodedkdp").boundaries);      // [0,2,4,6,8]
  engine.commit(engine.query("jinj").candidates[0].segments);
  engine.learnWord("tang zhi xiong", "唐志雄");

  const session = imeEditor.createSession(() => engine);
  for (const key of "inihk ") {
    const state = session.step({ key });
    if (state.text !== undefined) console.log(state.text);
  }
  const learned = engine.dumpUser();
  session.destroy();
  engine.destroy();
  return learned;
}
example();
```

`query` 的每个候选含 `text`、`consumed`、`score` 和 `segments`。
`segment` 返回的 `boundaries` 是所有可达切分位置，`path` 用于显示主切分。
`session.step` 采用 DOM 的 UTF-16 下标，只有正文变化时返回 `text`。`state.ranges`、
`state.lineNumbers` 和 `state.expandTab` 与浏览器视图读取的选区和开关一致。
`session.step({key: "Control"})` 表示一次完整的单按，`{key: "Ctrl+V"}` 表示块选组合键。

## 已有引擎与触屏键盘

低层的 `imeEditor.attach(textarea, { getEngine: () => engine })` 需要同版本的 WASM 引擎。
编辑会话直接借用引擎上下文。仅实现 `query` 和 `segment` 的旧式 JS 适配器需要切换到 `createEngine`。
`virtual-keyboard.js` 仍可选用。用原生浏览器模块时，在页面中加载包内同名脚本后即可调用

```js
const keyboard = window.VirtualKeyboard.attach(vim, vim.textarea, {
  coarse: matchMedia("(pointer: coarse)").matches,
});
keyboard.setEnabled(true);
// 卸载时先 keyboard.destroy()，再 vim.destroy()
```

虚拟键盘使用同一套编辑逻辑，支持粘滞 Shift / Ctrl、中英文切换、长按箭头到行首尾和拖动光标。

## 许可与署名

[手自笔录源码和按键表](https://github.com/cubao/shouzibilu)。
代码按 GPL-3.0-only 分发，见包内 LICENSE 和 NOTICE.md。
词典与搭配模型来自 amzxyz 和 [rime-wanxiang-data 贡献者](https://github.com/amzxyz/rime-wanxiang-data)，
按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 提供。
本项目按万象 Lite 的简体表去调、去重、转换词频，并对万象 LTS 模型筛选和量化。
再分发时请保留包内 NOTICE.md 中的来源、署名与修改说明。
