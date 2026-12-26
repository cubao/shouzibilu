// e2e 冒烟：手自笔录 ime-editor（Playwright，默认 Chromium）
//
// 运行：
//   make e2e                                  # 自起静态服务 + 跑全部用例
//   或手动：
//   python3 tools/serve.py 8971 &
//   E2E_PLAYWRIGHT=/path/to/node_modules node tests/e2e_browser.js
//
// 环境变量：
//   E2E_PLAYWRIGHT  playwright 所在 node_modules 路径（默认尝试全局 require）
//   E2E_BROWSER     chromium（默认） / firefox / webkit
//   E2E_CHROMIUM    Chromium 可执行文件路径（默认 ~/Library/Caches/ms-playwright 下探测）
//   E2E_PORT        静态服务端口（默认 8971，由脚本自起）
//   E2E_PACKAGE     已解包 npm 目录的站内 URL（默认 /npm/）

const fs = require("fs");
const path = require("path");
const { spawn } = require("child_process");

function loadPlaywright() {
  const candidates = [];
  if (process.env.E2E_PLAYWRIGHT) candidates.push(process.env.E2E_PLAYWRIGHT + "/playwright");
  candidates.push("playwright");
  for (const c of candidates) {
    try { return require(c); } catch (e) { /* next */ }
  }
  return null;
}

function findChromium() {
  if (process.env.E2E_CHROMIUM) return process.env.E2E_CHROMIUM;
  const base = path.join(process.env.HOME, "Library/Caches/ms-playwright");
  try {
    for (const dir of fs.readdirSync(base).sort().reverse()) {
      const p = path.join(base, dir, "chrome-mac/Chromium.app/Contents/MacOS/Chromium");
      if (fs.existsSync(p)) return p;
      const binary = "Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing";
      for (const folder of ["chrome-mac-arm64", "chrome-mac-x64"]) {
        const candidate = path.join(base, dir, folder, binary);
        if (fs.existsSync(candidate)) return candidate;
      }
    }
  } catch (e) { /* fall through */ }
  return null;
}

const playwright = (() => {
  const pw = loadPlaywright();
  if (!pw) {
    console.log("SKIP: 找不到 playwright（设 E2E_PLAYWRIGHT 指向其 node_modules）");
    process.exit(0);
  }
  return pw;
})();

let failures = 0;
function check(name, cond, extra = "") {
  console.log((cond ? "PASS  " : "FAIL  ") + name + (cond ? "" : "  " + extra));
  if (!cond) failures++;
}

const PORT = process.env.E2E_PORT || 8971;

(async () => {
  const name = process.env.E2E_BROWSER || "chromium";
  const browserType = playwright[name];
  const executablePath = (name === "chromium" && findChromium()) || browserType.executablePath();
  if (!executablePath || !fs.existsSync(executablePath)) {
    console.log("SKIP: 找不到浏览器 " + name);
    process.exit(0);
  }

  // 自起静态服务（仓库根）
  const repoRoot = path.join(__dirname, "..");
  const server = spawn("python3", [path.join(repoRoot, "tools/serve.py"), String(PORT)],
                       { stdio: "ignore" });
  process.once("exit", () => server.kill());
  await new Promise((r) => setTimeout(r, 800));

  const env = Object.assign({}, process.env);
  delete env.http_proxy; delete env.https_proxy;
  delete env.HTTP_PROXY; delete env.HTTPS_PROXY;
  const browser = await browserType.launch({ env, executablePath });
  const page = await browser.newPage();
  // Test the offline layout without waiting on a third-party font CDN.
  await page.route("https://**", route => route.abort());
  page.on("pageerror", (e) => { console.log("PAGE ERROR:", e.message); failures++; });

  await page.goto(`http://localhost:${PORT}/`, { waitUntil: "load" });
  const waitForData = () => page.waitForFunction(() =>
    /万象 Lite 词典.*语言模型/.test(document.getElementById("status").textContent));
  await waitForData();

  const badge = () => page.textContent("#mode");
  const value = () => page.inputValue("#editor");
  const setDoc = (v2, p) => page.evaluate(([v3, p3]) => {
    const ed = document.getElementById("editor");
    ed.value = v3; ed.selectionStart = ed.selectionEnd = p3; ed.focus();
    ed.dispatchEvent(new Event("input"));   // 触发 undo/高亮/行号刷新
  }, [v2, p]);
  const popupVisible = () => page.isVisible(".ime-popup");
  const popupText = () => page.textContent(".ime-popup").catch(() => "");
  // 找候选文字对应的序号（1-9），找不到返回 null
  const candIndex = async (text) => {
    return page.evaluate((t) => {
      const spans = document.querySelectorAll(".ime-popup .ime-cand");
      for (const s of spans) {
        const m = s.textContent.trim().match(/^(\d)\s*(.+)$/);
        if (m && m[2].startsWith(t)) return parseInt(m[1], 10);
      }
      return null;
    }, text);
  };

  check("首次打开默认全拼、QWERTY 且关闭 vim",
    await page.inputValue("#scheme") === "full" &&
    await page.inputValue("#layout") === "qwerty" &&
    !(await page.isChecked("#vim")));
  const initialSettings = await page.evaluate(() =>
    JSON.parse(localStorage.getItem("shouzibilu.settings") || "null"));
  check("网页设置写入 localStorage", initialSettings?.scheme === "full" &&
    initialSettings?.layout === "qwerty" && initialSettings?.vim === false);
  const profiles = await page.locator("#scheme option").evaluateAll(opts => opts.map(o => o.value));
  check("全拼和九种双拼方案", profiles.length === 10 && profiles.includes("full") &&
    profiles.includes("xiaohe") && profiles.includes("microsoft"), profiles.join(","));
  await page.click("#editor");

  // ---------- 0. 首访默认文字 / 控件 tooltip ----------
  check("首次打开显示介绍文字",
        (await value()).includes("手自笔录 · 网页里的中文输入法"));
  const hasTitles = await page.evaluate(() =>
    ["keyMode", "layout", "scheme", "vim", "lineNumbers", "expandTab", "fuzzy", "punct", "paging",
     "exportBtn", "importBtn", "clearBtn", "resetBtn"]
      .every((id) => {
        const el = document.getElementById(id);
        return el && (el.title || (el.closest("label") || {}).title);
      }));
  check("控件都有悬停说明", hasTitles);
  check("模糊音支持逐项配置", await page.locator(".fuzzy-pair").count() === 12 &&
    await page.locator("#fuzzyDetails summary").getAttribute("title") !== null);

  const initialSize = page.viewportSize();
  await page.setViewportSize({width: 390, height: 844});
  check("窄屏标签跟随控件换行", await page.evaluate(() =>
    document.body.scrollWidth <= innerWidth &&
    [...document.querySelectorAll(".bar select, .bar input[type=checkbox]")].every(control => {
      const label = control.closest("label");
      return label && label.clientHeight <= 36 && label.getBoundingClientRect().right <= innerWidth;
    })));
  const toolbarPositions = () => page.evaluate(() =>
    [".ime-wrap", "#fuzzy", "#paging"].map(selector => {
      const {x, y} = document.querySelector(selector).getBoundingClientRect();
      return [x, y];
    }));
  await page.check("#vim");
  const normalPositions = await toolbarPositions();
  await page.keyboard.press("Control+v");
  check("窄屏切到块选时工具栏和正文位置稳定", await badge() === "VISUAL BLOCK" &&
    JSON.stringify(normalPositions) === JSON.stringify(await toolbarPositions()));
  await page.keyboard.press("Escape");
  await page.uncheck("#vim");
  await page.setViewportSize(initialSize);
  await page.evaluate(() => {   // 清场进入后续测试
    const ed = document.getElementById("editor");
    ed.value = ""; ed.dispatchEvent(new Event("input"));
  });

  // ---------- 1. vim 模式基础 ----------
  check("启动默认普通编辑模式", (await badge()) === "中");
  check("关闭 vim 时保留原生光标", await page.evaluate(() => {
    const ed = document.getElementById("editor");
    return getComputedStyle(ed).caretColor !== "transparent";
  }));
  await setDoc("", 0);
  await page.keyboard.type("wanxiangpinyin ");
  check("万象 Lite 全拼词条上屏", await value() === "万象拼音", await value());
  await setDoc("", 0);
  await page.keyboard.type("wokuaibuzouguolai ");
  check("万象搭配模型参与整句排序", await value() === "我快步走过来", await value());
  await setDoc("", 0);
  await page.keyboard.type("time-to-go");
  check("连字符保留整个英文预编辑", await value() === "" &&
    await popupText() === "time-to-go", await popupText());
  await page.keyboard.press("Enter");
  check("带连字符的英文原样上屏", await value() === "time-to-go", await value());
  await setDoc("", 0);
  await page.keyboard.press("Shift+Digit4");
  await page.keyboard.press("Shift+Digit6");
  await page.keyboard.press("Backslash");
  check("简体中文补齐 $ ^ \\ 标点", await value() === "￥……、", await value());
  await page.selectOption("#punct", "en");
  await setDoc("", 0);
  await page.keyboard.press("Shift+Digit4");
  await page.keyboard.press("Shift+Digit6");
  await page.keyboard.press("Backslash");
  check("英文标点保留 ASCII", await value() === "$^\\", await value());
  await page.selectOption("#punct", "zh");
  await setDoc("", 0);
  await page.selectOption("#scheme", "ziranma");
  await page.check("#vim");
  check("打开 vim 后进入 NORMAL", (await badge()) === "NORMAL");
  await page.keyboard.press("i");
  check("i 进入 INSERT(中)", (await badge()) === "中");

  // ---------- 2. 组词光标学词全流程（wo de dk dp → 我的刀盾）----------
  await page.keyboard.type("wodedkdp");
  check("preedit 分词显示", (await popupText()).includes("wo de dk dp"));
  await page.keyboard.press("ArrowLeft");
  await page.keyboard.press("ArrowLeft");
  const idxWode = await candIndex("我的");
  check("光标移到 wode 后候选含「我的」", idxWode !== null);
  await page.keyboard.press(String(idxWode || 1));
  check("提交我的后缓冲剩 dk dp", (await popupText()).includes("dk dp"));
  await page.keyboard.press("ArrowLeft");
  const idxDao = await candIndex("刀");
  check("光标移到 dk 后候选含「刀」", idxDao !== null);
  await page.keyboard.press(String(idxDao));
  const idxDun = await candIndex("盾");
  check("缓冲 dp 候选含「盾」", idxDun !== null);
  await page.keyboard.press(String(idxDun));
  check("编辑器内容 = 我的刀盾", (await value()) === "我的刀盾", await value());
  await page.waitForTimeout(700);   // 学习数据防抖保存
  const learned = await page.evaluate(() => {
    const d = JSON.parse(localStorage.getItem("naive_pinyin.user_freq") || "[]");
    return d.some((e) => e.word === "我的刀盾" && e.pinyin === "wo de dao dun");
  });
  check("学会「我的刀盾」(存全拼 key wo de dao dun)", learned);
  // 学完后整词应直接成为首选
  await page.keyboard.type("wodedkdp");
  check("学完后整词浮到首选", (await candIndex("我的刀盾")) === 1,
        await popupText());
  await page.keyboard.press("Escape");

  // ---------- 3. 动态词 ----------
  await page.keyboard.press("Enter");   // 逗号前需空白/换行（或文首）才可触发动态词
  await page.keyboard.type(",check");
  const t1 = await popupText();
  check(",check 出候选 ✅", t1.includes("✅"), t1);
  await page.keyboard.press(" ");   // 精确匹配上屏
  check("✅ 上屏", (await value()) === "我的刀盾\n✅", await value());
  await page.keyboard.press(" ");       // 补个空格再触发
  await page.keyboard.type(",date");
  const t2 = await popupText();
  check(",date eval 出日期", /\d{4}-\d{2}-\d{2}/.test(t2), t2);
  await page.keyboard.press("Escape");
  check("Esc 清缓冲关弹窗", !(await popupVisible()));

  // ---------- 4. 光标处插入（原 bug：总插到末尾）----------
  await page.evaluate(() => {
    const ed = document.getElementById("editor");
    ed.value = "你好世界"; ed.selectionStart = ed.selectionEnd = 2; ed.focus();
  });
  await page.keyboard.type("12");
  check("数字插在光标处", (await value()) === "你好12世界", await value());

  // ---------- 5. vim 普通模式操作 ----------
  await page.keyboard.press("Escape");
  check("Esc 回 NORMAL", (await badge()) === "NORMAL");
  await page.keyboard.press("0");
  await page.keyboard.press("x");   // 删「你」
  check("x 删字", (await value()) === "好12世界", await value());
  await page.keyboard.press("u");
  check("u 撤销", (await value()) === "你好12世界", await value());
  await page.keyboard.press("d");
  await page.keyboard.press("d");   // dd
  check("dd 删行", (await value()) === "", await value());
  await page.keyboard.press("u");
  check("u 恢复行", (await value()) === "你好12世界", await value());

  // w/b/e：每汉字一词
  await page.keyboard.press("0");
  await page.keyboard.press("w");
  const cur1 = await page.evaluate(() => document.getElementById("editor").selectionStart);
  check("w 每汉字一词 (0->1)", cur1 === 1, String(cur1));

  // ---------- 6. % 配对跳 ----------
  await page.evaluate(() => {
    const ed = document.getElementById("editor");
    ed.value = "a(b(c)d)e"; ed.selectionStart = ed.selectionEnd = 1; ed.focus();
  });
  await page.keyboard.press("Shift+Digit5");   // % （playwright 直按 % 不带 shift 态）
  const cur2 = await page.evaluate(() => document.getElementById("editor").selectionStart);
  check("% 跳到配对外括号", cur2 === 7, String(cur2));

  // ---------- 7. 搜索（含中文 IME 搜索）----------
  await page.evaluate(() => {
    const ed = document.getElementById("editor");
    ed.value = "你好世界你好"; ed.selectionStart = ed.selectionEnd = 0; ed.focus();
  });
  await page.keyboard.press("/");
  check("/ 进 SEARCH", (await badge()) === "SEARCH");
  await page.keyboard.type("uijx");   // 自然码：世界
  await page.keyboard.press(" ");     // 首候选上屏到搜索串
  await page.keyboard.press("Enter");
  const cur3 = await page.evaluate(() => document.getElementById("editor").selectionStart);
  check("中文搜索「世界」跳转", cur3 === 2, String(cur3));
  check("搜索后回 NORMAL", (await badge()) === "NORMAL");

  // ---------- 8. dvorak4tzx 物理键映射 ----------
  await page.selectOption("#layout", "dvorak4tzx");
  await page.keyboard.press("Escape");   // 保险：确保 NORMAL（无缓冲时才是）
  check("当前 NORMAL", (await badge()) === "NORMAL");
  await page.keyboard.press("f");        // 物理 KeyF → dvorak4tzx 'i'
  check("物理 KeyF = i 进入 INSERT", (await badge()) === "中");
  await page.keyboard.press("h");        // 物理 KeyH → 'd'... 插入字母 d 进缓冲
  const t3 = await popupText();
  check("物理 KeyH = d 进缓冲", t3.includes("d"), t3);
  await page.keyboard.press("Escape");

  // ---------- 8.5 修复回归：dgg / cc / 动态词 Enter / yy+p / text object / f,t / >>,<< ----------
  await page.selectOption("#layout", "qwerty");   // 第 8 节切过 dvorak4tzx，切回来
  const curPos = () => page.evaluate(() => document.getElementById("editor").selectionStart);

  await page.keyboard.press("Escape");
  await setDoc("aaa\nbbb\nccc", 6);   // 光标在 bbb 行
  await page.keyboard.press("d");
  await page.keyboard.press("g");
  await page.keyboard.press("g");       // dgg
  check("dgg 删到文首", (await value()) === "ccc", await value());
  await page.keyboard.press("u");
  check("u 恢复 dgg", (await value()) === "aaa\nbbb\nccc", await value());

  await setDoc("hello\nworld", 2);
  await page.keyboard.press("c");
  await page.keyboard.press("c");       // cc
  check("cc 清行留行进 INSERT", (await value()) === "\nworld" && (await badge()) === "中",
        (await value()) + "|" + await badge());
  await page.keyboard.press("Escape");

  await setDoc("", 0);
  await page.keyboard.press("i");
  await page.keyboard.type(",check");
  await page.keyboard.press("Enter");   // 动态词 Enter = 上屏
  check("动态词 Enter 上屏", (await value()) === "✅", await value());
  await page.keyboard.press("Escape");

  await setDoc("abc", 1);
  await page.keyboard.press("y");
  await page.keyboard.press("y");       // yy
  await page.keyboard.press("p");       // p
  check("yy + p 行式复制粘贴", (await value()) === "abc\nabc", await value());

  await setDoc("你好世界", 1);
  await page.keyboard.press("d");
  await page.keyboard.press("i");
  await page.keyboard.press("w");       // diw（汉字=一词）
  check("diw 删单汉字", (await value()) === "你世界", await value());

  await setDoc("abcdef", 0);
  await page.keyboard.press("f");
  await page.keyboard.press("c");       // fc
  check("f 找字符", (await curPos()) === 2, String(await curPos()));
  await setDoc("abcdef", 0);
  await page.keyboard.press("t");
  await page.keyboard.press("c");       // tc
  check("t 停在字符前", (await curPos()) === 1, String(await curPos()));
  await setDoc("abcdef", 0);
  await page.keyboard.press("d");
  await page.keyboard.press("f");
  await page.keyboard.press("c");       // dfc
  check("dfc 删到字符(含)", (await value()) === "def", await value());

  await setDoc("ab", 0);
  await page.keyboard.press("Shift+Period");
  await page.keyboard.press("Shift+Period");   // >> （playwright 直按 > 不带 shift 态）
  check(">> 缩进 4 空格", (await value()) === "    ab", await value());
  await page.keyboard.press("Shift+Comma");
  await page.keyboard.press("Shift+Comma");    // <<
  check("<< 反缩进", (await value()) === "ab", await value());

  // J / gJ：合并行
  await setDoc("aa\nbb\ncc", 0);
  await page.keyboard.press("Shift+j");   // J：下一行并上来，补一个空格
  check("J 合并行（补空格）", (await value()) === "aa bb\ncc", await value());
  check("J 后光标在拼接处", (await curPos()) === 2, String(await curPos()));
  await setDoc("aa\n  bb", 0);
  await page.keyboard.press("Shift+j");
  check("J 去下一行前导空白", (await value()) === "aa bb", await value());
  await setDoc("aa\nbb", 4);
  await page.keyboard.press("Shift+j");   // 末行无下一行
  check("末行 J 无操作", (await value()) === "aa\nbb", await value());
  await setDoc("aa\nbb\ncc", 0);
  await page.keyboard.press("g");
  await page.keyboard.press("Shift+j");   // gJ：不补空格
  check("gJ 合并行（不补空格）", (await value()) === "aabb\ncc", await value());
  await page.keyboard.press("u");
  check("u 撤销 gJ", (await value()) === "aa\nbb\ncc", await value());

  // 搜索往返后 undo 仍正常（快照标记复位）
  await setDoc("你好世界你好", 0);
  await page.keyboard.press("/");
  await page.keyboard.type("uijx");
  await page.keyboard.press(" ");
  await page.keyboard.press("Enter");
  await page.keyboard.press("i");
  await page.keyboard.type("12");
  await page.keyboard.press("Escape");
  await page.keyboard.press("u");
  check("搜索后 undo 正常", (await value()) === "你好世界你好", await value());

  // ---------- 9. 翻页键与 , 不冲突 ----------
  await page.selectOption("#layout", "qwerty");
  await page.keyboard.press("Escape");
  await page.keyboard.press("i");
  await page.keyboard.type("ni");
  const page1 = await popupText();
  await page.keyboard.press(".");        // 拼音缓冲内 . 翻下一页
  const page2 = await popupText();
  check("拼音内 . 翻页", page1 !== page2 && page2.includes("2/"), page2);
  await page.keyboard.type("[,[");
  check("[ 和 , 在首页停住", await popupText() === page1);
  await page.keyboard.press("]");
  check("] 和 . 切到同一页", await popupText() === page2);
  await page.keyboard.type("]]]]]]]");
  const lastPage = await popupText();
  const total = page1.match(/1\/(\d+)页/)?.[1];
  await page.keyboard.type(".]");
  check("末页继续翻页保持选项", total && lastPage.includes(total + "/" + total + "页") &&
    await popupText() === lastPage, lastPage);
  check("预编辑光标左侧留白", await page.locator(".ime-caret").evaluate(el =>
    parseFloat(getComputedStyle(el).marginLeft) > 0));
  await page.keyboard.press("Escape");
  await page.keyboard.press("Escape");

  await setDoc("one longer last", 0);
  await page.keyboard.type("ciwnihk ");
  await page.keyboard.press("Escape");
  await page.keyboard.type("w.w.");
  check("ciw 中文上屏后用 . 改写不同长度的词", await value() === "你好 你好 你好", await value());
  await page.keyboard.press("u");
  check("每次 . 可单独撤销", await value() === "你好 你好 last");
  await setDoc("a\n二\nz", 0);
  for (const k of ["Shift+v", "j", "Shift+Period", "Shift+Period", "g", "v"])
    await page.keyboard.press(k);
  check("Vj>>gv 缩进后恢复行选区", await badge() === "VISUAL LINE" &&
    await page.locator("#editor").evaluate(ed =>
      ed.value.slice(ed.selectionStart, ed.selectionEnd) === "    a\n    二\n"), await value());
  await page.keyboard.press("Shift+Comma");
  check("gv 可继续反缩进", await value() === "a\n二\nz", await value());

  await setDoc("", 0);
  await page.selectOption("#scheme", "microsoft");
  await page.keyboard.type("ibzj; ");
  check("微软双拼支持 ; 作为 ing", await value() === "北京", await value());
  const hintFor = ch => page.evaluate(key => {
    const cap = [...document.querySelectorAll(".vkb-cap")].find(el => el.textContent === key);
    return cap?.parentNode.querySelector(".vkb-fin")?.textContent;
  }, ch);
  check("微软双拼键面提示 ; 对应 ing", (await hintFor(";"))?.includes("ing"));
  await page.selectOption("#scheme", "xiaohe");
  await page.keyboard.type("nihcuijp ");
  check("小鹤双拼与键面同步", await value() === "北京你好世界" &&
    (await hintFor("c"))?.includes("ao"), await value());
  await page.keyboard.type("nb]]]]]");
  const xiaoheEnd = await popupText();
  await page.keyboard.type(".]");
  check("小鹤双拼在 6/6 停住", xiaoheEnd.includes("6/6页") && await popupText() === xiaoheEnd, xiaoheEnd);
  await page.keyboard.press("[");
  const rare = page.locator(".ime-cand").filter({ hasText: /𠽝|U\+20F5D/ });
  if (await rare.count() === 1) await rare.click();
  check("缺字提示不改变候选原文", (await value()).endsWith("𠽝"), await value());
  await page.keyboard.press("Escape");
  await page.selectOption("#scheme", "ziranma");

  await setDoc("", 0);
  await page.selectOption("#layout", "colemak");
  await page.keyboard.press("l");
  check("Colemak 物理 KeyL 为 i", await badge() === "中", await badge());
  await page.keyboard.press("Escape");
  const downloaded = page.waitForEvent("download");
  await page.selectOption("#layout", "save");
  const file = await downloaded;
  const layout = JSON.parse(fs.readFileSync(await file.path(), "utf8"));
  check("网页导出与终端内置布局相同", await page.inputValue("#layout") === "colemak" &&
    JSON.stringify(layout) === JSON.stringify(require("../data/keyboard-layouts.json").colemak));
  const chooser = page.waitForEvent("filechooser");
  await page.selectOption("#layout", "load");
  await (await chooser).setFiles({name: "keys.json", mimeType: "application/json",
    buffer: Buffer.from(JSON.stringify({KeyQ:["i", "I"], KeyI:["q", "Q"]}))});
  await page.waitForFunction(() => document.querySelector("#layout").value === "custom");
  await page.keyboard.type("qnqhk ");
  check("导入部分布局后 Vim 和双拼都用新键位", await value() === "你好", await value());
  await page.keyboard.press("Escape");
  await page.selectOption("#layout", "qwerty");

  // ---------- 10. 逗号新语义：字面逗号 + 空白/换行/文首后紧跟字母才进动态词 ----------
  const dynCandCount = () => page.evaluate(() =>
    document.querySelectorAll(".ime-popup .ime-cand").length);

  await setDoc("", 0);
  await page.keyboard.press("Escape");
  await page.keyboard.press("i");
  await page.keyboard.type(",");
  check(", 立即上屏字面逗号、无模式", (await value()) === "，" && !(await popupVisible()),
        await value());
  await page.keyboard.press(" ");
  check(", + 空格 = 逗号+空格（空格不丢）", (await value()) === "， ", await value());
  await setDoc("", 0);
  await page.keyboard.type(",5");
  check(", + 数字 = 字面逗号+数字", (await value()) === "，5", await value());
  await setDoc("", 0);
  await page.keyboard.type(",check");
  check(", + 字母：删逗号进动态词菜单", (await dynCandCount()) > 0);
  await page.keyboard.press(" ");
  check("动态词上屏（前面无逗号残留）", (await value()) === "✅", await value());
  // 动态词退格到裸逗号再退出：回到无模式
  await page.keyboard.press("Enter");   // 逗号前需空白/换行
  await page.keyboard.type(",date");
  check(",date 菜单在", (await dynCandCount()) > 0);
  await page.keyboard.press("Escape");
  check("Esc 退出动态词", !(await popupVisible()));

  // EN 模式：正常打英文完全无感；,check 照样生效
  await setDoc("", 0);
  await page.keyboard.press("Shift");   // EN
  await page.keyboard.type("hello, world");
  check("EN hello, world 无干扰", (await value()) === "hello, world", await value());
  await setDoc("", 0);
  await page.keyboard.type(",check");
  check("EN ,check 出菜单", (await dynCandCount()) > 0);
  await page.keyboard.press(" ");
  check("EN ,check 上屏", (await value()) === "✅", await value());
  await page.keyboard.press("Shift");   // 切回中文

  // 逗号触发白名单：仅文首/空格/tab/换行后的 , 才转动态词（CN 逗号+拼音不再误触发）
  const dynOnly = () => page.evaluate(() =>
    document.querySelectorAll(".ime-popup .ime-cand[data-dyn]").length);

  await setDoc("你好", 2);
  await page.keyboard.type(",ni");
  check("CN 汉字后逗号+拼音不触发动态词",
        (await dynOnly()) === 0 && (await value()) === "你好，",
        (await value()) + "|dyn=" + (await dynOnly()));
  await page.keyboard.press("Escape");   // 清拼音缓冲

  await page.keyboard.press("Shift");   // EN
  await setDoc("hello", 5);
  await page.keyboard.type(",check");
  check("EN 字母后逗号不触发（hello,check 原样）",
        (await value()) === "hello,check" && (await dynOnly()) === 0, await value());
  await page.keyboard.press("Shift");   // 切回中文

  await setDoc("a ", 2);   // 空格后
  await page.keyboard.type(",check");
  check("空格后 ,check 触发", (await dynOnly()) > 0);
  await page.keyboard.press(" ");
  check("空格后动态词上屏", (await value()) === "a ✅", await value());

  await setDoc("a\n", 2);   // 换行后
  await page.keyboard.type(",check");
  check("换行后 ,check 触发", (await dynOnly()) > 0);
  await page.keyboard.press("Escape");

  await setDoc("a\t", 2);   // tab 后
  await page.keyboard.type(",check");
  check("tab 后 ,check 触发", (await dynOnly()) > 0);
  await page.keyboard.press("Escape");

  // ---------- 10.5 布局撑满 / 光标可见 / 行号 ----------
  const wrapInfo = await page.evaluate(() => {
    const w = document.querySelector(".ime-wrap");
    const ed = document.getElementById("editor");
    return { wrap: !!w, edH: ed.clientHeight, g: !!document.querySelector(".ime-gutter") };
  });
  check("编辑器撑满 (wrap+gutter 存在, 高度>240)",
        wrapInfo.wrap && wrapInfo.g && wrapInfo.edH > 240, JSON.stringify(wrapInfo));

  // 光标可见性：50 行文档，G 到底后 scrollTop > 0，gg 回顶后 ≈0
  await page.keyboard.press("Escape");
  await setDoc(Array.from({length: 50}, (_, i) => "第" + (i + 1) + "行").join("\n"), 0);
  await page.keyboard.press("g");
  await page.keyboard.press("g");   // gg 到顶
  const st1 = await page.evaluate(() => document.getElementById("editor").scrollTop);
  await page.keyboard.press("Shift+g");   // G 到底
  const st2 = await page.evaluate(() => document.getElementById("editor").scrollTop);
  check("G 后滚动到底部可见光标", st2 > st1, `${st1} -> ${st2}`);
  await page.keyboard.press("g");
  await page.keyboard.press("g");   // gg 回顶
  const st3 = await page.evaluate(() => document.getElementById("editor").scrollTop);
  check("gg 后滚回顶部", st3 < st2 && st3 < 50, String(st3));

  // 行号：数量与逻辑行一致、滚动同步
  const gInfo = await page.evaluate(() => {
    const g = document.querySelector(".ime-gutter");
    return { rows: g.children.length, last: g.lastElementChild.textContent,
             st: g.scrollTop, edSt: document.getElementById("editor").scrollTop };
  });
  check("行号数量 = 逻辑行数", gInfo.rows === 50 && gInfo.last === "50",
        JSON.stringify(gInfo));
  await page.keyboard.press("Shift+g");
  const gSync = await page.evaluate(() => {
    const g = document.querySelector(".ime-gutter");
    return Math.abs(g.scrollTop - document.getElementById("editor").scrollTop);
  });
  check("行号滚动同步", gSync < 2, String(gSync));
  await setDoc("", 0);
  await page.keyboard.press("Escape"); await page.keyboard.press("i");
  await page.keyboard.press("Escape");

  // block 光标
  check("NORMAL 显示 block 光标", await page.isVisible(".ime-block-caret"));
  const cc = await page.evaluate(() => document.getElementById("editor").style.caretColor);
  check("NORMAL 隐藏原生细光标", cc === "transparent", cc);
  await page.keyboard.press("i");
  check("INSERT 隐藏 block 光标", !(await page.isVisible(".ime-block-caret")));
  await page.keyboard.press("Escape");

  // >> 后光标在首个非空白
  await setDoc("ab", 0);
  await page.keyboard.press("Shift+Period");
  await page.keyboard.press("Shift+Period");
  check(">> 后光标在 ^ 处", (await curPos()) === 4, String(await curPos()));
  await setDoc("", 0);

  // ---------- 11. 搜索修复：en/cn 遵循 / 候选列表 / 实时高亮 / Esc 取消与清除 ----------
  const hlCount = () => page.evaluate(() =>
    document.querySelectorAll(".ime-backdrop mark").length);

  // EN 模式搜索 = 字面输入，不出候选
  await setDoc("bar foo bar", 0);
  await page.keyboard.press("i");
  await page.keyboard.press("Shift");   // EN
  await page.keyboard.press("Escape");  // NORMAL（english 标记保持）
  await page.keyboard.press("/");
  await page.keyboard.type("bar");
  check("EN 搜索无候选菜单", (await dynCandCount()) === 0);
  check("EN 搜索实时高亮", (await hlCount()) === 2, String(await hlCount()));
  check("incsearch 已跳转", (await curPos()) === 0, String(await curPos()));
  await page.keyboard.press("Enter");
  check("EN 搜索接受后回 NORMAL", (await badge()) === "NORMAL");
  check("接受后高亮保留", (await hlCount()) === 2);
  await page.keyboard.press("n");
  check("n 跳到下一个", (await curPos()) === 8, String(await curPos()));
  await page.keyboard.press("Escape");
  check("NORMAL Esc 清高亮", (await hlCount()) === 0);
  await page.keyboard.press("i");
  await page.keyboard.press("Shift");   // 切回中文
  await page.keyboard.press("Escape");  // NORMAL

  // CN 搜索出候选列表 + Esc 取消还原
  await setDoc("你好世界你好", 0);
  await page.keyboard.press("/");
  await page.keyboard.type("uijx");
  check("CN 搜索出候选列表", (await dynCandCount()) > 0);
  const idxSj = await candIndex("世界");
  check("CN 搜索候选含世界", idxSj !== null);
  await page.keyboard.press(String(idxSj || 1));
  check("候选入搜索串后高亮", (await hlCount()) === 1, String(await hlCount()));
  await page.keyboard.press("Escape");
  check("Esc 取消还原光标", (await curPos()) === 0, String(await curPos()));
  check("Esc 取消清高亮", (await hlCount()) === 0);
  check("Esc 取消回 NORMAL", (await badge()) === "NORMAL");

  // ? 反向搜索
  await setDoc("ab ab ab", 8);
  await page.keyboard.press("Shift+Slash");   // ? （playwright 直按 ? 不带 shift 态）
  await page.keyboard.press("Shift");   // 搜索内 Shift 切 EN（跟随 en/cn 状态）
  await page.keyboard.type("ab");
  check("? 反向 incsearch", (await curPos()) === 6, String(await curPos()));
  await page.keyboard.press("Enter");
  check("? 接受", (await badge()) === "NORMAL");
  await page.keyboard.press("Escape");  // 清高亮
  await setDoc("", 0);
  // EN 标记复位（ Shift 在搜索里切了一次，现在是 EN；切回中文）
  await page.keyboard.press("i");
  await page.keyboard.press("Shift");
  await page.keyboard.press("Escape");

  // ---------- 12. A / I / r / block 光标 blend / 持久化 ----------
  // A：行尾插入
  await setDoc("hello\nworld", 1);
  await page.keyboard.press("Shift+A");
  check("A 跳行尾进 INSERT", (await curPos()) === 5 && (await badge()) === "中",
        (await curPos()) + "|" + await badge());
  await page.keyboard.press("Escape");

  // I：首个非空白插入
  await setDoc("  hello", 5);
  await page.keyboard.press("Shift+I");
  check("I 跳 ^ 进 INSERT", (await curPos()) === 2 && (await badge()) === "中",
        (await curPos()) + "|" + await badge());
  await page.keyboard.press("Escape");

  // r<char>：替换单字符，留 NORMAL
  await setDoc("abc", 1);
  await page.keyboard.press("r");
  await page.keyboard.press("x");
  check("r 替换单字符", (await value()) === "axc" && (await badge()) === "NORMAL",
        (await value()) + "|" + await badge());
  check("r 后光标不动", (await curPos()) === 1, String(await curPos()));
  await page.keyboard.press("u");
  check("u 撤销 r", (await value()) === "abc", await value());

  // r<Enter>：拆行
  await setDoc("abc", 1);
  await page.keyboard.press("r");
  await page.keyboard.press("Enter");
  check("r<Enter> 拆行", (await value()) === "a\nc", await value());

  // r 在换行符上：拒绝
  await setDoc("a\nb", 1);
  await page.keyboard.press("r");
  await page.keyboard.press("x");
  check("r 在 \\n 上无操作", (await value()) === "a\nb", await value());

  const blend = await page.evaluate(() => {
    const b = document.querySelector(".ime-block-caret");
    return { bm: b.style.mixBlendMode, text: b.textContent };
  });
  check("block 光标是 difference 混合、无文本重绘",
        blend.bm === "difference" && blend.text === "");

  // Visual: UTF-16 与码点边界、反选、字面搜索及按键隔离
  await setDoc("😀中.* a 😀中.*", 0);
  await page.keyboard.type("vlll");
  check("vlll 选中完整字符", await badge() === "VISUAL" &&
    await page.evaluate(() => {
      const t = document.getElementById("editor");
      return t.value.slice(t.selectionStart, t.selectionEnd) === "😀中.*";
    }));
  await page.keyboard.press("Shift+Digit8");
  check("Visual * 按字面跳到下一处", await badge() === "NORMAL" &&
        await curPos() === 8 && await hlCount() === 2, String(await curPos()));
  await page.keyboard.type("n");
  check("n 绕回第一个选区", await curPos() === 0);
  await page.keyboard.press("Shift+n");
  check("N 回到第二个选区", await curPos() === 8);
  await page.keyboard.type("lvh");
  await page.keyboard.press("Shift+Digit8");
  check("反选后 *", await curPos() === 0 && await hlCount() === 2);
  await page.keyboard.press("Shift");
  await page.keyboard.type("lr");
  await page.keyboard.press("Shift+z");
  check("Normal 替换走字面量，Shift 不切换语言", await value() === "😀Z.* a 😀中.*" && !(await popupVisible()), await value());
  await page.keyboard.type("i");
  check("i 仍为中文", await badge() === "中");
  await page.keyboard.press("Shift+z");
  check("Shift+字母不切换", await badge() === "中" && (await value()).startsWith("😀ZZ"), await value());
  await page.keyboard.press("Control+Space");
  check("Ctrl+Space 留给系统，不切换输入状态", await badge() === "中");
  await page.keyboard.press("Control");
  check("单按 Control 切 EN", await badge() === "EN");
  await page.keyboard.press("Shift");
  await page.keyboard.press("Escape");

  // 修饰键单按只在插入、搜索生效。组合键/失焦都应取消待判定的单按。
  const combo = async (key, code) => page.evaluate(([key, code]) => {
    const t = document.querySelector("#editor");
    return t.dispatchEvent(new KeyboardEvent("keydown", {key, code, ctrlKey: true, cancelable: true}));
  }, [key, code]);
  await page.keyboard.press("Control");
  await page.keyboard.press("i");
  check("Normal 单按 Control 不改变下次插入语言", await badge() === "中");
  check("Ctrl+Space 和 Insert 的 Ctrl+V 不 preventDefault",
    await combo(" ", "Space") && await combo("v", "KeyV"));
  await page.keyboard.press("Control+Shift");
  await page.keyboard.down("Control");
  await page.evaluate(() => document.querySelector("#editor").blur());
  await page.keyboard.up("Control");
  await page.focus("#editor");
  check("组合键和失焦放开 Control 不切换", await badge() === "中");
  await page.keyboard.press("F2");
  check("F2 共用回退键", await badge() === "EN");
  await page.keyboard.press("Control");
  await page.keyboard.press("Escape");
  await page.keyboard.press("/");
  await page.keyboard.press("Control");
  await page.keyboard.type("foo");
  check("搜索时可用 Control 切英文", (await popupText()).includes("/foo"));
  await page.keyboard.press("Control");
  await page.keyboard.press("Escape");

  await setDoc("a\nbcd\n\n末行", 3);
  await page.keyboard.press("Shift+v");
  await page.keyboard.press("j");
  check("Vj 选择整行，包含空行", await badge() === "VISUAL LINE" && await page.evaluate(() => {
    const ed = document.getElementById("editor");
    return ed.value.slice(ed.selectionStart, ed.selectionEnd) === "bcd\n\n";
  }));
  await page.keyboard.type("od");
  check("V 交换方向后整行删除", await value() === "a\n末行", await value());
  await page.keyboard.press("u");
  check("行选一次撤销", await value() === "a\nbcd\n\n末行");

  await setDoc("😀a!\n中b!\n𠀀c!", 0);
  await page.keyboard.press("Control+v");
  await page.keyboard.type("jj");
  const block = () => page.locator(".ime-backdrop .ime-selection").allTextContents();
  check("Ctrl+V 块选，UTF-16 代理对不拆分", await badge() === "VISUAL BLOCK" &&
    (await block()).join("") === "😀中𠀀", JSON.stringify(await block()));
  check("块选使用分行高亮，textarea 原生选区折叠", await page.evaluate(() => {
    const ed = document.getElementById("editor");
    return ed.selectionStart === ed.selectionEnd && ed.selectionStart === ed.value.indexOf("𠀀");
  }));
  await page.keyboard.press("x");
  check("矩形删除并移除高亮", await value() === "a!\nb!\nc!" &&
    (await block()).length === 0, await value());
  await page.keyboard.type("uggl");
  await page.keyboard.press("Control+v");
  await page.keyboard.type("jj");
  await page.keyboard.press("Shift+i");
  await page.keyboard.type("nihk ");
  await page.keyboard.press("Escape");
  check("块选 I 上屏中文、Esc 应用至所有行", await value() === "😀你好a!\n中你好b!\n𠀀你好c!", await value());
  await page.keyboard.press("u");
  check("整块插入只撤销一次", await value() === "😀a!\n中b!\n𠀀c!");
  await page.keyboard.press("Control+v");
  await page.keyboard.press("Shift+v");
  check("块选可切换到行选", await badge() === "VISUAL LINE" && !(await block()).length);
  await page.keyboard.press("Shift+v");
  check("再次 V 退出行选", await badge() === "NORMAL");

  const ex = async (cmd) => {
    await page.keyboard.press("Shift+Semicolon");
    // Physical mode reads Shift and e.code. Type shifted punctuation with the actual modifier.
    for (const ch of cmd) await page.keyboard.press(ch === "!" ? "Shift+Digit1" : ch);
    await page.keyboard.press("Enter");
  };
  check("行号、expandtab 默认开启", await page.isChecked("#lineNumbers") &&
        await page.isChecked("#expandTab") && await page.isVisible(".ime-gutter"));
  await setDoc("Makefile:", 0);
  await ex("set nu! noet");
  check("命令关行号和展开 Tab，同步工具栏", !(await page.isChecked("#lineNumbers")) &&
        !(await page.isChecked("#expandTab")) && !(await page.isVisible(".ime-gutter")));
  await page.keyboard.press("o");
  await page.keyboard.press("Tab");
  check(":set noet 生成 Makefile 所需的制表符", await value() === "Makefile:\n\t", JSON.stringify(await value()));
  await page.keyboard.press("Escape");
  await ex("set ts=8");
  check("ts 不可修改", (await popupText()).includes("ts=4 sw=4") && await page.evaluate(() =>
    getComputedStyle(document.querySelector("#editor")).tabSize === "4"));
  await page.check("#lineNumbers");
  await page.check("#expandTab");
  await ex("set");
  check("工具栏修改反映到 :set，行号已恢复", (await popupText()).includes("number expandtab ts=4 sw=4") &&
    await page.isVisible(".ime-gutter") && await page.locator(".ime-gutter > div").count() === 2);
  await setDoc("中x", 0);
  await page.keyboard.press("Shift+a");
  await page.keyboard.press("Tab");
  check("中文和英文混排时 Tab 补到第 4 列", await value() === "中x ", await value());
  await page.keyboard.press("Escape");

  await setDoc("abcd\n\tZ\n1234", 1);
  await page.keyboard.press("Control+v");
  await page.keyboard.type("jj");
  check("穿过 Tab 的块选保留左右空白", await page.evaluate(() => {
    const row = document.querySelectorAll(".ime-selection")[1];
    return row && row.style.getPropertyValue("--trim-left") === "1ch" &&
      row.style.getPropertyValue("--trim-right") === "2ch";
  }));
  await page.keyboard.press("d");
  check("矩形删除仅移除一个 Tab 显示列", await value() === "acd\n   Z\n134", await value());
  await page.keyboard.press("u");
  check("撤销恢复真实 Tab", await value() === "abcd\n\tZ\n1234");
  await page.keyboard.type("gg0");
  await page.keyboard.press("Control+v");
  await page.keyboard.type("llljjr");
  await page.keyboard.press("Shift+Digit3");
  check("块替换按显示列填满整个 Tab", await value() === "####\n####Z\n####", await value());

  await setDoc("abcd\n1\nxyz", 0);
  await page.keyboard.press("Control+v");
  await page.keyboard.type("jl");
  check("块选可在短行末尾多选一列，不包含换行", (await block()).join("|") === "ab|1");
  await page.keyboard.press("Escape");

  await setDoc("abc\n123\nXYZ", 1);
  await page.keyboard.press("Control+v");
  await page.keyboard.type("jj");
  const pasteText = text => page.evaluate(str => {
    const event = new Event("paste", {bubbles: true, cancelable: true});
    Object.defineProperty(event, "clipboardData", {value: {getData: () => str}});
    return !document.querySelector("#editor").dispatchEvent(event);
  }, text);
  check("多行粘贴到矩形选区，按行分配", await pasteText("一\r\n二\r\n三\r\n") &&
    await value() === "a一c\n1二3\nX三Z", await value());
  await page.keyboard.type("ugg");
  await page.keyboard.press("Shift+v");
  await page.keyboard.press("j");
  check("整行粘贴保留下一行", await pasteText("替换") && await value() === "替换\nXYZ");
  await page.keyboard.press("u");
  check("整行粘贴一次撤销", await value() === "abc\n123\nXYZ");

  // 量实际的候选框位置，与编辑区、滚动、可用视口核对。
  const popupBox = () => page.evaluate(() => {
    const a = document.querySelector("#editor");
    const t = a.getBoundingClientRect(), p = document.querySelector(".ime-popup").getBoundingClientRect();
    const style = getComputedStyle(a);
    const lh = parseFloat(style.lineHeight);
    return {x: p.left, y: p.top, bottom: p.bottom, right: p.right, h: p.height, lh,
      firstX: t.left + parseFloat(style.paddingLeft), firstY: t.top + parseFloat(style.paddingTop),
      lastY: t.bottom - parseFloat(style.paddingBottom), w: innerWidth, viewportH: innerHeight};
  });
  await setDoc("", 0);
  await page.keyboard.type("ini");
  const firstPopup = await popupBox();
  check("首行候选紧贴光标下方", Math.abs(firstPopup.x - firstPopup.firstX) < 3 &&
    Math.abs(firstPopup.y - firstPopup.firstY - firstPopup.lh) < 6, JSON.stringify(firstPopup));
  await page.keyboard.press("Escape");
  await page.keyboard.press("Escape");
  await setDoc("abcdef\n".repeat(50) + "x".repeat(190), 0);
  await page.keyboard.press("Shift+g");
  await page.keyboard.press("Shift+a");
  await page.keyboard.type("ni");
  const lastPopup = await popupBox();
  check("滚动折行后仍在光标附近，右边不越界", lastPopup.h > 0 &&
    lastPopup.right <= lastPopup.w && lastPopup.bottom <= lastPopup.viewportH &&
    Math.min(Math.abs(lastPopup.bottom - lastPopup.lastY + lastPopup.lh),
             Math.abs(lastPopup.y - lastPopup.lastY)) < 8, JSON.stringify(lastPopup));
  await page.keyboard.press("Escape");
  await page.keyboard.press("Escape");
  await setDoc("", 0);


  // ---------- 12.5 虚拟键盘（桌面“开”档，合成 pointer 事件=点按）----------
  await page.selectOption("#layout", "qwerty");
  await page.selectOption("#vkb", "on");
  check("开档显示上拉手柄", await page.isVisible(".vkb-handle"));
  await page.click(".vkb-handle");
  check("点手柄展开键盘", await page.isVisible(".vkb-panel"));
  await page.waitForTimeout(120);   // onToggle 在 rAF 里应用
  const bodyPad = await page.evaluate(() =>
    parseFloat(getComputedStyle(document.body).paddingBottom));
  check("展开后 body 收底（编辑器贴住键盘）", bodyPad > 100, String(bodyPad));
  const abut = await page.evaluate(() => {
    const t = document.getElementById("editor").getBoundingClientRect();
    const p = document.querySelector(".vkb-panel").getBoundingClientRect();
    return Math.abs(t.bottom - p.top);
  });
  check("textarea 底部与键盘贴合", abut < 3, String(abut));
  const chromeHidden = await page.evaluate(() => ({
    cls: document.body.classList.contains("vkb-open"),
    bar: getComputedStyle(document.querySelector(".bar")).display,
    h1: getComputedStyle(document.querySelector("h1")).display,
  }));
  check("展开时只留编辑区（标题/工具栏隐藏）",
    chromeHidden.cls && chromeHidden.bar === "none" && chromeHidden.h1 === "none",
    JSON.stringify(chromeHidden));
  check("桌面开档不设 readonly", await page.evaluate(() =>
    !document.getElementById("editor").readOnly));
  const kbAlign = await page.evaluate(() => {
    const b = document.querySelector(".vkb-body").getBoundingClientRect();
    const t = document.getElementById("editor").getBoundingClientRect();
    return { dw: Math.abs(b.width - t.width), dl: Math.abs(b.left - t.left) };
  });
  check("键盘与 textarea 等宽且左缘对齐", kbAlign.dw < 2 && kbAlign.dl < 2,
        JSON.stringify(kbAlign));

  // 按键按 .vkb-cap 标签文本匹配（中/EN、空格等无 cap 的退到 key 文本）
  const vkTap = (t) => page.evaluate((t2) => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key")) {
      const cap = k.querySelector(".vkb-cap");
      if ((cap ? cap.textContent : k.textContent) === t2) {
        k.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
        k.dispatchEvent(new PointerEvent("pointerup", { bubbles: true }));
        return true;
      }
    }
    return false;
  }, t);

  // 双拼韵母标注（默认自然码 + qwerty：c 键带 iao）
  check("字母键标注韵母（浅绿小字）", await page.evaluate(() =>
    [...document.querySelectorAll(".vkb-fin")].some((el) => el.textContent.includes("iao"))));
  check("v/i/u 键标 zh/ch/sh", await page.evaluate(() =>
    [...document.querySelectorAll(".vkb-sp")].length === 3));

  await vkTap("i");
  check("vkb i 进入 INSERT(中)", (await badge()) === "中");
  await vkTap("中");
  check("中/EN 键切到 EN", (await badge()) === "EN");
  const langLabel = await page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key"))
      if (k.textContent === "EN" || k.textContent === "中") return k.textContent;
    return null;
  });
  check("中/EN 键面跟着显示 EN", langLabel === "EN", String(langLabel));

  // 物理 Shift 切中英 → 虚拟键盘键面同步
  const langFace = () => page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key"))
      if (k.textContent === "EN" || k.textContent === "中") return k.textContent;
    return null;
  });
  await page.keyboard.press("Shift");   // EN → 中（物理键）
  check("物理 Shift 切中，键面同步显示 中",
        (await badge()) === "中" && (await langFace()) === "中", String(await langFace()));
  await page.keyboard.press("Shift");   // 切回 EN（后续 hello 用例依赖）
  check("物理 Shift 切回 EN，键面同步显示 EN",
        (await badge()) === "EN" && (await langFace()) === "EN", String(await langFace()));

  await setDoc("", 0);
  for (const ch of "hello") await vkTap(ch);
  check("EN 点字上屏（模拟浏览器默认行为）", (await value()) === "hello", await value());

  // sticky Shift：武装→键面大写→发键出大写→自动解除
  const armed1 = await page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key")) {
      const cap = k.querySelector(".vkb-cap");
      if ((cap ? cap.textContent : k.textContent) === "⇧") {
        k.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
        return k.classList.contains("vkb-armed");
      }
    }
    return null;
  });
  check("Shift 武装高亮", armed1 === true, String(armed1));
  const labelUp = await page.evaluate(() =>
    [...document.querySelectorAll(".vkb-body .vkb-key .vkb-cap")]
      .some((c) => c.textContent === "Q"));
  check("武装后键面变大写", labelUp === true, String(labelUp));
  await vkTap("W");
  check("武装后字母出大写", (await value()) === "helloW", await value());
  const armed2 = await page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key")) {
      const cap = k.querySelector(".vkb-cap");
      if ((cap ? cap.textContent : k.textContent) === "⇧") return k.classList.contains("vkb-armed");
    }
    return null;
  });
  check("发键后武装自动解除", armed2 === false, String(armed2));

  // 第0排符号直按（无需 Shift）
  await vkTap("!");
  check("第0排 ! 直按上屏", (await value()) === "helloW!", await value());

  await vkTap("⌫");
  check("⌫ 删除（模拟默认行为）", (await value()) === "helloW", await value());

  // 中文：点拼音码 → 候选 → 数字键选词
  await vkTap("EN");
  check("切回中文", (await badge()) === "中");
  await setDoc("", 0);
  await vkTap("n"); await vkTap("i"); await vkTap("h"); await vkTap("k");   // 自然码 你好
  check("点拼音码出候选", await popupVisible());
  const idxNi = await candIndex("你好");
  check("候选含你好", idxNi !== null);
  await vkTap(String(idxNi || 1));
  check("数字键选词上屏", (await value()) === "你好", await value());

  await vkTap("ESC");
  check("ESC 回 NORMAL", (await badge()) === "NORMAL");
  await setDoc(" a\n".repeat(45) + "末行", 0);
  await page.keyboard.press("Shift+g");
  await vkTap("i");
  await vkTap("n");
  await vkTap("i");
  const panelTop = await page.locator(".vkb-panel").evaluate(el => el.getBoundingClientRect().top);
  const flipped = await popupBox();
  check("触屏键盘展开时，末行候选翻到光标上方", await popupVisible() &&
    flipped.bottom < panelTop && Math.abs(flipped.bottom - flipped.lastY + flipped.lh) < 8,
    JSON.stringify({panelTop, flipped}));
  await vkTap("ESC");
  await vkTap("ESC");
  await setDoc("abc\ndef", 0);
  await vkTap("Ctrl");
  await vkTap("v");
  await vkTap("j");
  check("触屏 Ctrl + v 进入块选", await badge() === "VISUAL BLOCK" && (await block()).join("") === "ad");
  await vkTap("ESC");
  await setDoc("abcd", 2);
  await vkTap("←");
  check("← 左移", (await curPos()) === 1, String(await curPos()));

  // 长按 ← = Home（超过 500ms 阈值；INSERT 下走模拟默认行为）
  await setDoc("abcdef", 4);
  await vkTap("i");   // INSERT
  await page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key")) {
      const cap = k.querySelector(".vkb-cap");
      if ((cap ? cap.textContent : k.textContent) === "←")
        k.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
    }
  });
  await page.waitForTimeout(650);
  await page.evaluate(() => {
    for (const k of document.querySelectorAll(".vkb-body .vkb-key")) {
      const cap = k.querySelector(".vkb-cap");
      if ((cap ? cap.textContent : k.textContent) === "←")
        k.dispatchEvent(new PointerEvent("pointerup", { bubbles: true }));
    }
  });
  check("长按 ← = Home", (await curPos()) === 0, String(await curPos()));

  // 小红点：真鼠标长按拖动（pointer capture 需要活动指针）
  await setDoc("aaaaaaaa\nbbbbbbbb", 0);   // 仍是 INSERT
  const dotBox = await page.locator(".vkb-dot").boundingBox();
  const dcx = dotBox.x + dotBox.width / 2, dcy = dotBox.y + dotBox.height / 2;
  await page.mouse.move(dcx, dcy);
  await page.mouse.down();
  await page.waitForTimeout(450);   // 超过 350ms 激活阈值
  check("长按红点激活放大镜", await page.isVisible(".vkb-loupe"));
  await page.mouse.move(dcx + 60, dcy + 10, { steps: 6 });
  const fadedMid = await page.evaluate(() =>
    document.querySelector(".vkb-panel").classList.contains("vkb-faded"));
  check("拖动时键盘淡出", fadedMid);
  await page.mouse.up();
  check("拖动后光标右移", (await curPos()) > 0, String(await curPos()));
  check("松手放大镜关闭、键盘恢复", !(await page.isVisible(".vkb-loupe")) &&
    !(await page.evaluate(() => document.querySelector(".vkb-panel").classList.contains("vkb-faded"))));

  // ▽ 收起
  await vkTap("▽");
  check("▽ 收起键盘、手柄复现",
    !(await page.isVisible(".vkb-panel")) && await page.isVisible(".vkb-handle"));
  const afterClose = await page.evaluate(() => ({
    pad: parseFloat(getComputedStyle(document.body).paddingBottom) || 0,
    cls: document.body.classList.contains("vkb-open"),
    bar: getComputedStyle(document.querySelector(".bar")).display,
  }));
  check("收起后收底还原、工具栏复现",
    afterClose.pad <= 24 && !afterClose.cls && afterClose.bar !== "none",   // 24px = 样式表原值
    JSON.stringify(afterClose));
  await page.keyboard.press("Escape");
  await setDoc("", 0);

  // 持久化：写内容 + 改映射草稿 → pagehide → 重载恢复
  await ex("set nonu noet");
  await setDoc("持久化测试内容", 0);
  await page.evaluate(() => {
    document.getElementById("mappings").value = '{",draft-test": "✍"}';
    window.dispatchEvent(new Event("pagehide"));
  });
  const dataRequests = [];
  await page.route("**/data/*", route => {
    dataRequests.push(route.request().url());
    return route.continue();
  });
  await page.reload({ waitUntil: "load" });
  await waitForData();
  check("重载复用万象词典与搭配模型缓存", !dataRequests.length, dataRequests.join(", "));
  await page.unroute("**/data/*");
  check("重载后编辑器内容恢复", (await value()) === "持久化测试内容", await value());
  check("网页保留 number 和 expandtab 偏好", !(await page.isVisible(".ime-gutter")) &&
    !(await page.isChecked("#lineNumbers")) && !(await page.isChecked("#expandTab")));
  const taVal = await page.inputValue("#mappings");
  check("重载后映射草稿恢复", taVal.includes("draft-test"), taVal);
  await setDoc("", 0);
  await page.evaluate(() => window.dispatchEvent(new Event("pagehide")));

  // ---------- 13. 重置按钮恢复默认文字 ----------
  await setDoc("被覆盖的内容", 0);
  await page.evaluate(() => window.dispatchEvent(new Event("pagehide")));
  await page.reload({ waitUntil: "load" });
  await waitForData();
  check("重置前内容已持久化", (await value()) === "被覆盖的内容", await value());
  page.once("dialog", (d) => d.accept());
  await page.click("#resetBtn");
  check("重置恢复介绍文字",
        (await value()).includes("手自笔录 · 网页里的中文输入法"));
  check("重置后立即持久化", await page.evaluate(() =>
    localStorage.getItem("shouzibilu.content").includes("手自笔录")));

  // 包入口直接在空白页使用，不能依赖 demo 的全局变量、CSS 或引擎。
  const pkg = process.env.E2E_PACKAGE || "/npm/";
  await page.goto("http://localhost:" + PORT + pkg);
  await page.setContent('<main><textarea id="source" style="color: blue"></textarea></main><div id="mount"></div>');
  await page.evaluate(async () => {
    const { attachVim } = await import("./browser.mjs");
    window.installVim = attachVim;
    window.changes = 0;
    document.querySelector("main").addEventListener("input", () => window.changes++);
    window.attached = await attachVim("#source");
    window.attached.focus();
  });
  await page.keyboard.type("inihao ");
  check("npm 浏览器入口全拼", await page.inputValue("#source") === "你好" &&
        await page.textContent(".ime-status") === "INSERT · 中");
  check("npm input 事件和学习数据", await page.evaluate(() =>
    window.changes === 1 && window.attached.dumpUser().some(item => item.word === "你好")));
  await page.keyboard.type("wokuaibuzouguolai");
  check("npm 浏览器入口加载万象搭配模型", await candIndex("我快步走过来") === 1, await popupText());
  await page.keyboard.press("Escape");
  await page.keyboard.press("Escape");
  await page.keyboard.type("0x");
  check("npm 普通模式 x", await page.inputValue("#source") === "好");
  await page.keyboard.press("Control+v");
  check("npm 可读出块选范围", await page.evaluate(() =>
    JSON.stringify(window.attached.getSelectionRanges()) === "[[0,1]]" &&
    document.querySelector(".ime-status").textContent === "VISUAL BLOCK"));
  await page.keyboard.press("Escape");
  await page.evaluate(() => window.attached.setOption({ lineNumbers: false, expandTab: false }));
  await page.keyboard.press("i");
  await page.keyboard.press("Tab");
  check("npm 关闭行号并写入真实 Tab", await page.inputValue("#source") === "\t好" &&
    !(await page.isVisible(".ime-gutter")) && await page.evaluate(() => !window.attached.getSettings().expandTab));
  check("npm destroy 恢复 DOM、样式，重复调用安全", await page.evaluate(() => {
    window.attached.destroy();
    window.attached.destroy();
    return document.querySelector("main > textarea").getAttribute("style") === "color: blue" &&
      !document.querySelector(".ime-wrap,.ime-popup,.ime-status");
  }));
  await page.click("#source");
  await page.keyboard.press("End");
  await page.keyboard.type("x");
  check("npm 解绑后恢复原生输入", await page.inputValue("#source") === "\t好x");
  // The app bundle and static assets live at different paths. Requiring
  // the requested URL catches a second fetch relative to the JS module.
  const assetRequests = [];
  await page.route("**/static-assets/*", route => {
    const name = new URL(route.request().url()).pathname.split("/").pop();
    assetRequests.push(name);
    if (name === "wanxiang.gram.bin") return route.abort();
    return route.continue({url: new URL(pkg + name, page.url()).href});
  });
  await page.evaluate(async () => {
    window.attached = await window.installVim(document.getElementById("mount"), { ziranma: true, assetsBase: "/static-assets/" });
    window.attached.focus();
  });
  await page.keyboard.type("inihk");
  await page.locator(".ime-cand").first().click();
  check("npm 容器挂载、无 LM 双拼点选", await page.inputValue("#mount textarea") === "你好");
  check("npm 跨目录加载静态资源和 WASM",
        ["naive_pinyin.wasm", "naive_pinyin.dict.txt", "wanxiang.gram.bin", "ziranma.json"]
          .every(name => assetRequests.includes(name)), assetRequests.join(","));
  await page.evaluate(() => window.attached.destroy());
  check("npm 容器清理", await page.locator("#mount textarea").count() === 0);

  assetRequests.length = 0;
  await page.evaluate(async () => {
    window.attached = await window.installVim("#mount", {
      shuangpin: "xiaohe", layout: "dvorak-mod", assetsBase: "/static-assets/", lm: false,
    });
    window.attached.focus();
  });
  await page.keyboard.type("f;fvi ");
  check("npm 命名双拼 + Dvorak (mod) 无需额外码表", await page.inputValue("#mount textarea") === "你好" &&
    !assetRequests.includes("ziranma.json"), await page.inputValue("#mount textarea"));
  await page.evaluate(() => window.attached.destroy());

  check("npm 回调初始化失败时清理 DOM", await page.evaluate(async () => {
    try {
      await window.installVim("#source", {
        lm: false,
        onMode() { throw Error("test initialization error"); },
      });
      return false;
    } catch (e) {
      return e.message === "test initialization error" &&
        !!document.querySelector("main > textarea") &&
        !document.querySelector(".ime-wrap,.ime-popup,.ime-status");
    }
  }));
  await browser.close();
  server.kill();
  console.log("----");
  console.log(failures === 0 ? "OK: all e2e tests passed" : `FAILED: ${failures}`);
  process.exit(failures === 0 ? 0 : 1);
})().catch((e) => { console.error("e2e crashed:", e); process.exit(1); });

process.on("SIGINT", () => process.exit(1));
