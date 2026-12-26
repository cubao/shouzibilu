// node npm/test.js [临时安装目录]。打包后从用户实际安装的入口再跑一遍。
"use strict";
const strict = require("node:assert/strict");
const path = require("node:path");
const { pathToFileURL } = require("node:url");
const installed = process.argv[2];
const load = installed
  ? require("node:module").createRequire(path.resolve(installed, "package.json"))
  : require;
const entry = installed ? "@cubao/naive-pinyin" : "./index.js";
const { createEngine, ziranma, imeEditor, attachVim } = load(entry);

if (installed) {
  const root = path.dirname(load.resolve(entry));
  const pkg = require(path.join(root, "package.json"));
  strict.equal(pkg.version, require("./package.json").version);
  strict.equal(pkg.repository.url, "git+https://github.com/cubao/shouzibilu.git");
  for (const file of [...pkg.files, "LICENSE"]) {
    strict.ok(require("node:fs").existsSync(path.join(root, file)), "缺少 " + file);
  }
}

function assert(cond, msg) {
  if (!cond) throw new Error("断言失败: " + msg);
  console.log("PASS ", msg);
}

(async () => {
  const engine = await createEngine({
    shuangpin: ziranma.shuangpin,
    fuzzy: [["z", "zh"]],
    max_candidates: 8,
  });

  const r1 = engine.query("nihkuijx");
  assert(r1.candidates[0].text === "你好世界",
         "双拼 nihkuijx -> " + r1.candidates[0].text);

  const r2 = engine.query("vshwrfmngshego");
  assert(r2.candidates[0].text === "中华人民共和国",
         "双拼长词 -> " + r2.candidates[0].text);

  const wx = engine.query("wjxdpnyn").candidates[0];
  strict.equal(wx.text, "万象拼音");
  strict.equal(wx.consumed, 8);
  strict.deepEqual(wx.segments, [{key: "wan xiang pin yin", word: "万象拼音"}]);
  const sentence = "wokybuzbgoll";
  assert(engine.query(sentence).candidates[0].text === "我快步走过来",
         "默认加载万象词典和搭配模型");

  // 调频: jinj = 济南(自然码)
  const before = engine.query("jinj").candidates;
  strict.equal(before[0].text, "济南");
  const other = before.find(c => c.text === "极难");
  engine.commit(other.segments);
  const after = engine.query("jinj").candidates;
  assert(after[0].text === other.text,
         `调频 ${other.text} 登顶`);

  // 自造词: thvixs = 唐志雄(自然码)
  engine.learnWord("tang zhi xiong", "唐志雄");
  const r3 = engine.query("thvixs");
  assert(r3.candidates[0].text === "唐志雄", "自造词进入候选");

  const dump = engine.dumpUser();
  assert(dump.some(e => e.word === "唐志雄" && e.pinyin === "tang zhi xiong"),
         `导出自造词 (共 ${dump.length} 条)`);

  // segment: 双拼恒 2 键一站 + 主切分路径
  const seg = engine.segment("wodedkdp");
  assert(JSON.stringify(seg.boundaries) === "[0,2,4,6,8]",
         "segment 双拼 DAG 边界");
  assert(JSON.stringify(seg.path) === "[0,2,4,6,8]",
         "segment 主切分路径");

  // imeEditor 导出（Node 下只加载不 attach，不碰 DOM）
  assert(imeEditor && typeof imeEditor.attach === "function" &&
         imeEditor.LAYOUTS.dvorak4tzx && imeEditor.DEFAULT_MAPPINGS[",check"],
         "imeEditor 导出可用");

  strict.deepEqual(imeEditor.LAYOUTS, require("../data/keyboard-layouts.json"),
    "终端内置布局已过期，请执行 make layouts");
  for (const id of ["qwerty", "dvorak", "dvorak-mod", "colemak"]) {
    const keys = Object.values(imeEditor.layoutTable(id)).flat();
    assert(new Set(keys).size === 95, id + " 包含全部可打印 ASCII 字符");
  }
  strict.equal(imeEditor.layoutTable("dvorak(mod)"), imeEditor.LAYOUTS.dvorak4tzx);
  strict.equal(imeEditor.layoutTable("colmak"), imeEditor.LAYOUTS.colemak);
  strict.deepEqual(imeEditor.layoutTable({KeyD: ["冬", "😀"]}).KeyQ, ["q", "Q"]);
  for (const value of [{}, {KeyA: ["a"]}, {bad: ["1", "2"]}, {Space: [" ", "x"]}])
    strict.throws(() => imeEditor.layoutTable(value));

  assert(typeof attachVim === "function", "attachVim 可用");
  const browser = await import(installed ? pathToFileURL(load.resolve(entry + "/browser")) : "./browser.mjs");
  assert(typeof browser.attachVim === "function" && typeof global.ImeEditor === "undefined",
         "服务端可导入浏览器入口，不修改 Node 全局对象");
  const editor = imeEditor.createSession(() => engine);
  let state;
  for (const key of "inihk ") state = editor.step({ key });
  assert(state.text === "你好" && state.learned, "WASM 插入及调频");
  editor.step({ key: "Escape" });
  editor.step({ key: "0" });
  state = editor.step({ key: "x" });
  assert(state.text === "好" && !state.composition, "普通模式不经过拼音");
  state = editor.step({ text: "😀X\n中Y\n𠀀Z", start: 0, key: "V" });
  assert(state.mode === "VISUAL LINE" && state.end === 4, "V 选择完整行及换行符");
  for (const key of ["Ctrl+V", "j", "j"]) state = editor.step({key});
  assert(state.mode === "VISUAL BLOCK" &&
    JSON.stringify(state.ranges) === "[[0,2],[4,5],[7,9]]", "块选 UTF-16 偏移");
  assert(editor.step({key: "x"}).text === "X\nY\nZ", "删除选中的列");
  for (const key of [...":set nu! noet", "Enter"]) state = editor.step({key});
  assert(!state.lineNumbers && !state.expandTab, "行号和 expandtab 设置");
  editor.step({key: "i"});
  editor.step({key: "Control"});
  state = editor.step({key: "Tab"});
  assert(state.text === "\tX\nY\nZ" && state.english, "单按 Control 和真 Tab");
  editor.step({key: "Escape"});
  editor.step({ text: "one longer three", start: 0 });
  for (const key of [..."ciwxyz", "Escape", "w", "."]) state = editor.step({key});
  assert(state.text === "xyz xyz three", "重复对新词应用 ciw");
  editor.step({ text: "一\n二\n三", start: 0 });
  for (const key of "Vj>>gv") state = editor.step({key});
  assert(state.mode === "VISUAL LINE" && state.start === 0 && state.end === "\t一\n\t二\n".length,
         "noet 缩进后 gv 重选完整行");
  editor.step({key: "Escape"});
  const longText = "中文".repeat(100000);
  state = editor.step({ text: longText, start: 0, key: "x" });
  assert(state.text === longText.slice(1), "长文档经堆传递，不占 ccall 栈");
  editor.destroy();
  const tied = engine.query("thpjkhue").candidates.slice(3, 6);
  assert(tied.map(c => c.text).join(" ") === "汤盘康摄 汤盘抗社 汤盘扛设" &&
         tied.every(c => c.score === tied[0].score), "同分词格路径的数字键与原生端一致");
  assert(!engine.loadLm(new Uint8Array()), "加载模型后传入空表会回退");
  strict.notEqual(engine.query(sentence).candidates[0].text, "我快步走过来");
  assert(engine.loadBundledLm(), "重新加载包内搭配模型");
  strict.equal(engine.query(sentence).candidates[0].text, "我快步走过来");
  engine.destroy();

  const microsoft = await createEngine({shuangpin: "microsoft"},
    new TextEncoder().encode("bei jing\t北京:800\nni\t你:900,尼:800,泥:700,逆:600,拟:500,妮:400,腻:300,匿:200,溺:100,霓:50\n"));
  const session = imeEditor.createSession(() => microsoft);
  for (const key of "ibzj; ") state = session.step({key});
  assert(state.text === "北京", "微软双拼分号韵母");
  for (const key of "ni],].]") state = session.step({key});
  assert(state.pages === 2 && state.page === 1, "候选翻到末页后停住");
  for (const key of "[,[") state = session.step({key});
  assert(state.page === 0, "候选翻到首页后停住");
  session.destroy();
  microsoft.destroy();

  const entries = Array.from({ length: 4000 }, (_, i) =>
    ({ pinyin: "ni hao", word: "词" + i, count: i + 1 }));
  const restored = await createEngine({ user_freq: entries },
    new TextEncoder().encode("ni hao\t你好:800\n"));
  assert(restored.dumpUser().length === entries.length, "支持大于调用栈的学习数据");
  restored.destroy();
  console.log("----\nnpm package test: OK");
})().catch(e => {
  console.error("FAILED:", e.message);
  process.exit(1);
});
