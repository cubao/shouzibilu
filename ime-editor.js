/*
 * ime-editor.js — 手自笔录 IME 编辑器
 *
 * 接管一个 <textarea> 的全部键盘输入，提供：
 *   - 物理键（e.code + 布局表）/ 字母（e.key）双模式键盘监听
 *   - 中文输入法（组合串 + 组词光标 + 候选弹窗悬停光标）
 *   - 动态词（`,date` → eval / `,check` → ✅，纯映射）
 *   - WebAssembly 中的模态编辑和拼音输入，共用同一个 C++ 会话
 *
 * 用法：
 *   const inst = ImeEditor.attach(textarea, {
 *     getEngine: () => engine,          // createEngine() 返回的 Engine
 *     layout: "dvorak4tzx",             // qwerty | dvorak | dvorak4tzx | 自定义表
 *     keyMode: "physical",              // physical | letter
 *     vim: true,
 *     punctStyle: "zh",                 // zh | en | tw
 *     pagingKeys: ",.",                 // 上一页/下一页；null 仅 PgUp/PgDn
 *     mappings: {",check": "✅", ",date": "eval:return ..."},
 *     indent: "    ",                   // vim >> 缩进串 / Tab 插入串
 *     onMode: (mode, english) => {},    // mode: NORMAL | INSERT | VISUAL | SEARCH
 *   });
 *   inst.setOption({layout: ...});      // 运行时改配置
 *   inst.onModeChange((mode, english) => {});   // 订阅模式/中英变化，返回退订函数
 *   inst.destroy();
 *
 * 程序注入接口（virtual-keyboard.js 触屏虚拟键盘走这里）：
 *   inst.sendKey({key, code, shiftKey, ctrlKey})   // 与物理键盘同一管线
 *   inst.sendKeyUp({key: "Shift"})                 // keyup（Shift 单按切中英依赖它）
 *   inst.getLayoutTable()                          // 当前布局表（code -> [unshifted, shifted]）
 *   inst.getCaretPixel()                           // 光标像素位置（相对视口）
 *   cfg.touchCaret: true                           // INSERT 也自绘细光标（触屏 readonly 下用）
 *
 * 边界声明：OS 级中文输入法激活时按键会被吞，页面无法压制；
 * 请把 OS 输入源切到英文。physical 模式屏蔽的是键盘布局，不是 OS 输入法。
 */
(function (global) {
"use strict";

// ============================== 布局表 ==============================
// e.code -> [unshifted, shifted]
function rowsToLayout(rows) {
  const t = {};
  const put = (codes, chars, shifted) => {
    for (let i = 0; i < codes.length; i++) t[codes[i]] = [chars[i], shifted[i]];
  };
  put("KeyQ KeyW KeyE KeyR KeyT KeyY KeyU KeyI KeyO KeyP".split(" "), rows[0], rows[1]);
  put("KeyA KeyS KeyD KeyF KeyG KeyH KeyJ KeyK KeyL".split(" "), rows[2], rows[3]);
  put("KeyZ KeyX KeyC KeyV KeyB KeyN KeyM".split(" "), rows[4], rows[5]);
  // 数字行与符号键：三张布局一致（QWERTY 原位）
  t.Backquote = ["`", "~"];
  t.Digit1 = ["1", "!"]; t.Digit2 = ["2", "@"]; t.Digit3 = ["3", "#"];
  t.Digit4 = ["4", "$"]; t.Digit5 = ["5", "%"]; t.Digit6 = ["6", "^"];
  t.Digit7 = ["7", "&"]; t.Digit8 = ["8", "*"]; t.Digit9 = ["9", "("];
  t.Digit0 = ["0", ")"];
  t.Minus = ["-", "_"]; t.Equal = ["=", "+"];
  t.BracketLeft = ["[", "{"]; t.BracketRight = ["]", "}"];
  t.Backslash = ["\\", "|"];
  t.Space = [" ", " "];
  return t;
}

const LAYOUTS = {
  qwerty: rowsToLayout([
    "qwertyuiop", "QWERTYUIOP",
    "asdfghjkl", "ASDFGHJKL",
    "zxcvbnm", "ZXCVBNM",
  ]) ,
  dvorak: rowsToLayout([
    "',.pyfgcrl", "\"<>PYFGCRL",
    "aoeuidhtns", "AOEUIDHTNS",
    ";qjkxbmwvz", ":QJKXBMWVZ",
  ]),
  // tangzhixiong 的 dvorak 变体（见 shuangpin-heatmap/shuangpin_heatmap.py）
  dvorak4tzx: rowsToLayout([
    ";,.kyfgclz", ":<>KYFGCLZ",
    "aoeiudrtsn", "AOEIUDRTSN",
    "pqjhxbmwv", "PQJHXBMWV",
  ]),
};
// 标点键三张布局不同（分号/引号/逗号/句号/斜杠位置都动过），单独补。
function setPunct(t, semi, quote, comma, period, slash) {
  t.Semicolon = semi; t.Quote = quote; t.Comma = comma;
  t.Period = period; t.Slash = slash;
}
setPunct(LAYOUTS.qwerty, [";", ":"], ["'", "\""], [",", "<"], [".", ">"], ["/", "?"]);
setPunct(LAYOUTS.dvorak, ["s", "S"], ["-", "_"], ["w", "W"], ["v", "V"], ["z", "Z"]);
setPunct(LAYOUTS.dvorak4tzx, ["n", "N"], ["'", "\""], ["w", "W"], ["v", "V"], ["/", "?"]);
// 注：dvorak 的 Minus 在 Quote 位、Quote 在 Slash 上方 Row1；
// 标准 dvorak 完整标点：Quote 位是 '-' 简化处理如上（Semicolon='s' 等
// 已由字母行覆盖的键以字母为准，这里只补物理标点位的产出）。
// dvorak: 物理 Semicolon 产出 's'（字母），物理 Quote 在 Row1 之外——
// 标准 dvorak 把 '-' 放在物理 Quote 位，'/' 位产出 'z'。保持上表。

const DEFAULT_MAPPINGS = {
  ",check": "✅",
  ",cross": "❌",
  ",star": "⭐",
  ",warn": "⚠️",
  ",ok": "🆗",
  ",shrug": "¯\\_(ツ)_/¯",
  ",date": "eval:return new Date().toLocaleDateString('sv')",
  ",time": "eval:return new Date().toTimeString().slice(0,8)",
  ",datetime": "eval:return new Date().toLocaleDateString('sv') + ' ' + new Date().toTimeString().slice(0,8)",
  ",uuid": "eval:return crypto.randomUUID()",
};


// Large documents and long-lived user dictionaries can exceed ccall's stack.
function withJSON(M, value, call) {
  const json = JSON.stringify(value);
  const n = M.lengthBytesUTF8(json) + 1;
  const p = M._malloc(n);
  try {
    M.stringToUTF8(json, p, n);
    return call(p);
  } finally { M._free(p); }
}

function loadBytes(M, ctx, fn, data) {
  const bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
  if (!bytes.length) return !!fn(ctx, 0, 0);
  const p = M._malloc(bytes.length);
  try {
    M.HEAPU8.set(bytes, p);
    return !!fn(ctx, p, bytes.length);
  } finally { M._free(p); }
}

function createContext(M, config, dict) {
  const ctx = withJSON(M, config, p => M._np_create(p));
  if (!ctx) throw new Error("np_create failed: invalid pinyin configuration");
  try {
    if (!loadBytes(M, ctx, M._np_load_dict, dict))
      throw new Error("np_load_dict failed: invalid dictionary");
    return ctx;
  } catch (e) {
    M._np_destroy(ctx);
    throw e;
  }
}

function createSession(getEngine) {
  const { M, ctx } = getEngine() || {};
  if (!ctx || !M || !M._np_editor_create)
    throw new Error("Expected an Engine with the bundled Vim WASM module");
  let handle = M._np_editor_create();
  return {
    step(event) {
      const engine = getEngine();
      if (!handle || !engine?.ctx || engine.M !== M) throw new Error("Inactive editor or engine");
      return withJSON(M, event, p => {
        const result = M._np_editor_step(handle, engine.ctx, p);
        if (!result) throw new Error("Invalid editor event");
        return JSON.parse(M.UTF8ToString(result));
      });
    },
    destroy() {
      if (handle) M._np_editor_destroy(handle);
      handle = 0;
    },
  };
}

function evalMapping(expr) {
  try {
    const fn = new Function(expr);
    return String(fn());
  } catch (e) {
    return "⚠️ " + e.message;
  }
}

// ============================== 编辑器主体 ==============================
function attach(textarea, opts) {
  const cfg = Object.assign({
    getEngine: () => null,
    layout: "qwerty",
    keyMode: "physical",
    vim: true,
    punctStyle: "zh",
    pagingKeys: ",.",
    mappings: DEFAULT_MAPPINGS,
    indent: "    ",
    touchCaret: false,          // true = INSERT 模式也自绘细光标（触屏虚拟键盘用）
    onMode: () => {},
  }, opts);


  if (!textarea || textarea.tagName !== "TEXTAREA" || !textarea.parentNode)
    throw new TypeError("attach requires a mounted textarea");
  const session = createSession(() => cfg.getEngine());
  const originalStyle = textarea.getAttribute("style");
  const events = new AbortController();
  const { signal } = events;
  const modeListeners = new Set();
  let state, mode, shiftLone = false, sending = false, lastValue;
  const val = () => textarea.value;
  const cur = () => state ? state.cursor : textarea.selectionStart;

  // ---------- DOM：候选弹窗 ----------
  const popup = document.createElement("div");
  popup.className = "ime-popup";
  popup.style.cssText =
    "position:fixed;display:none;z-index:9999;background:#fff;border:1px solid #ccc;" +
    "border-radius:6px;box-shadow:0 4px 16px rgba(0,0,0,.15);padding:6px 10px;" +
    "font:16px/1.7 -apple-system,'PingFang SC',sans-serif;max-width:70vw;";
  popup.addEventListener("pointerdown", (e) => e.preventDefault());  // 不抢焦点（触屏零延迟）
  document.body.appendChild(popup);

  // mirror div：计算 textarea 光标像素位置
  const mirror = document.createElement("div");
  mirror.style.cssText = "position:absolute;left:-9999px;top:0;white-space:pre-wrap;" +
    "word-wrap:break-word;overflow-wrap:break-word;visibility:hidden;";
  document.body.appendChild(mirror);

  // 结构：wrap(flex) > gutter(行号) + taWrap > backdrop(高亮层) + textarea
  const wrap = document.createElement("div");
  wrap.className = "ime-wrap";
  wrap.style.cssText = "display:flex;align-items:stretch;";
  const gutter = document.createElement("div");
  gutter.className = "ime-gutter";
  gutter.style.cssText = "overflow:hidden;user-select:none;text-align:right;color:#999;padding:0 8px";
  gutter.setAttribute("aria-hidden", "true");
  const taWrap = document.createElement("div");
  taWrap.style.cssText = "position:relative;flex:1;min-width:0;";
  const hadFocus = document.activeElement === textarea;
  textarea.parentNode.insertBefore(wrap, textarea);
  const backdrop = document.createElement("div");
  backdrop.className = "ime-backdrop";
  backdrop.setAttribute("aria-hidden", "true");
  taWrap.appendChild(backdrop);
  taWrap.appendChild(textarea);
  wrap.appendChild(gutter);
  wrap.appendChild(taWrap);
  if (hadFocus) textarea.focus();
  const taBg = getComputedStyle(textarea).backgroundColor;
  backdrop.style.cssText =
    "position:absolute;inset:0;overflow:hidden;white-space:pre-wrap;" +
    "word-wrap:break-word;overflow-wrap:break-word;color:transparent;" +
    "pointer-events:none;background:" +
    (taBg === "rgba(0, 0, 0, 0)" || taBg === "transparent" ? "#fff" : taBg) + ";";
  textarea.style.background = "transparent";
  textarea.style.boxSizing = "border-box";
  textarea.style.display = "block";
  if (!textarea.style.width) textarea.style.width = "100%";
  textarea.style.position = "relative";

  // NORMAL 模式的 block 光标（difference 混合反色块：字符仍由 textarea 渲染，
  // 字号/字高零变化，只是背景/前景反相）
  const blockCaret = document.createElement("div");
  blockCaret.className = "ime-block-caret";
  blockCaret.style.cssText =
    "position:fixed;display:none;z-index:9998;pointer-events:none;background:#fff;" +
    "mix-blend-mode:difference;border-radius:2px;";
  document.body.appendChild(blockCaret);

  // gutter 行高测量容器（屏外）
  const gutterMirror = document.createElement("div");
  gutterMirror.style.cssText = "position:absolute;left:-9999px;top:0;visibility:hidden;" +
    "white-space:pre-wrap;word-wrap:break-word;overflow-wrap:break-word;box-sizing:border-box;";
  document.body.appendChild(gutterMirror);

  function caretPixel(markerCh) {
    const ta = textarea;
    const cs = getComputedStyle(ta);
    for (const p of ["fontFamily", "fontSize", "fontWeight", "lineHeight", "letterSpacing",
                     "paddingTop", "paddingRight", "paddingBottom", "paddingLeft",
                     "borderTopWidth", "borderRightWidth", "borderBottomWidth",
                     "borderLeftWidth", "width", "boxSizing", "tabSize"]) {
      mirror.style[p] = cs[p];
    }
    const upto = ta.value.slice(0, cur());
    mirror.textContent = upto;
    const marker = document.createElement("span");
    marker.textContent = markerCh || "​";  // 默认 zero-width
    mirror.appendChild(marker);
    const rect = ta.getBoundingClientRect();
    const lh = parseFloat(cs.lineHeight) || parseFloat(cs.fontSize) * 1.5;
    return {
      x: rect.left + marker.offsetLeft - ta.scrollLeft,
      y: rect.top + marker.offsetTop - ta.scrollTop,
      width: marker.offsetWidth,
      lineHeight: lh,
    };
  }

  // 搜索高亮：把 pat 的所有命中包 <mark>，当前光标处命中用 ime-hl-cur
  function refreshHighlights() {
    const pat = state.highlight;
    const v = val();
    const cs = getComputedStyle(textarea);
    for (const p of ["fontFamily", "fontSize", "fontWeight", "lineHeight", "letterSpacing",
                     "paddingTop", "paddingRight", "paddingBottom", "paddingLeft",
                     "borderTopWidth", "borderRightWidth", "borderBottomWidth",
                     "borderLeftWidth", "tabSize", "boxSizing"]) {
      backdrop.style[p] = cs[p];
    }
    backdrop.style.borderStyle = "solid";
    backdrop.style.borderColor = "transparent";
    if (!pat) { backdrop.textContent = v + "​"; return; }
    let html = "", pos = 0;
    const curP = cur();
    for (let idx = v.indexOf(pat, pos); idx >= 0; idx = v.indexOf(pat, pos)) {
      html += escapeHtml(v.slice(pos, idx)) +
              (idx === curP ? '<mark class="ime-hl-cur">' : "<mark>") +
              escapeHtml(v.slice(idx, idx + pat.length)) + "</mark>";
      pos = idx + pat.length;
    }
    backdrop.innerHTML = html + escapeHtml(v.slice(pos)) + "​";
    backdrop.scrollTop = textarea.scrollTop;
    backdrop.scrollLeft = textarea.scrollLeft;
  }

  // 键盘驱动光标后，最小滚动让光标行可见（scrolloff=0）
  function ensureCursorVisible() {
    const ta = textarea;
    const cs = getComputedStyle(ta);
    for (const p of ["fontFamily", "fontSize", "fontWeight", "lineHeight", "letterSpacing",
                     "paddingTop", "paddingRight", "paddingBottom", "paddingLeft",
                     "borderTopWidth", "borderRightWidth", "borderBottomWidth",
                     "borderLeftWidth", "width", "boxSizing", "tabSize"]) {
      mirror.style[p] = cs[p];
    }
    mirror.textContent = ta.value.slice(0, cur());
    const marker = document.createElement("span");
    marker.textContent = "​";
    mirror.appendChild(marker);
    const y = marker.offsetTop;
    const padTop = parseFloat(cs.paddingTop) || 0;
    const padBottom = parseFloat(cs.paddingBottom) || 0;
    const lh = parseFloat(cs.lineHeight) || parseFloat(cs.fontSize) * 1.5;
    if (y - ta.scrollTop < padTop) ta.scrollTop = y - padTop;
    else if (y - ta.scrollTop + lh > ta.clientHeight - padBottom) {
      ta.scrollTop = y + lh - ta.clientHeight + padBottom;
    }
    // 键盘驱动滚动：同步高亮层与行号（不等 scroll 事件，免除时序差）
    backdrop.scrollTop = ta.scrollTop;
    backdrop.scrollLeft = ta.scrollLeft;
    gutter.scrollTop = ta.scrollTop;
  }

  // 行号 gutter：量出每个逻辑行的折行高度，行号对齐首视觉行
  function refreshGutter() {
    const ta = textarea;
    const cs = getComputedStyle(ta);
    for (const p of ["fontFamily", "fontSize", "fontWeight", "lineHeight", "letterSpacing",
                     "tabSize"]) {
      gutterMirror.style[p] = cs[p];
    }
    const padTop = parseFloat(cs.paddingTop) || 0;
    const padBottom = parseFloat(cs.paddingBottom) || 0;
    gutterMirror.style.width = ta.clientWidth + "px";
    gutterMirror.style.padding =
      `${padTop}px ${cs.paddingRight} ${padBottom}px ${cs.paddingLeft}`;
    const lines = ta.value.split("\n");
    gutterMirror.innerHTML = lines.map((l) =>
      "<div>" + (escapeHtml(l) || " ") + "</div>").join("");
    // getBoundingClientRect 取小数高度，避免 offsetHeight 取整累计误差
    const hs = [...gutterMirror.children].map((c) => c.getBoundingClientRect().height);
    gutter.innerHTML = lines.map((_, i) =>
      `<div style="height:${hs[i]}px;line-height:${cs.lineHeight}">${i + 1}</div>`
    ).join("");
    gutter.style.paddingTop = padTop + "px";
    gutter.style.paddingBottom = padBottom + "px";
    gutter.style.fontFamily = cs.fontFamily;
    gutter.style.fontSize = cs.fontSize;
    gutter.scrollTop = ta.scrollTop;
  }

  function updateBlockCaret() {
    const thin = mode === "INSERT" && cfg.touchCaret;   // 触屏 readonly 下无原生光标，自绘细线
    if ((mode !== "NORMAL" && mode !== "VISUAL" && !thin) || document.activeElement !== textarea) {
      blockCaret.style.display = "none";
      return;
    }
    const v = val(), p = cur();
    const ch = p < v.length && v[p] !== "\n" ? String.fromCodePoint(v.codePointAt(p)) : " ";
    const px = caretPixel(ch);   // 只量宽度；字形由 textarea 自己画
    blockCaret.style.left = px.x + "px";
    blockCaret.style.top = px.y + "px";
    blockCaret.style.width = (thin ? 2 : Math.max(px.width, 4)) + "px";
    blockCaret.style.height = px.lineHeight + "px";
    blockCaret.style.borderRadius = thin ? "0" : "2px";
    blockCaret.style.display = "block";
  }

  function showPopup(html) {
    popup.innerHTML = html;
    popup.style.display = "block";
    const { x, y, lineHeight } = caretPixel();
    const pw = popup.offsetWidth, ph = popup.offsetHeight;
    let top = y + lineHeight + 2;
    if (top + ph > window.innerHeight - 4) top = y - ph - 2;       // 近底翻上
    let left = Math.min(x, window.innerWidth - pw - 8);
    popup.style.top = Math.max(4, top) + "px";
    popup.style.left = Math.max(4, left) + "px";
  }
  function hidePopup() { popup.style.display = "none"; }
  function resolveChar(e) {
    if (cfg.keyMode === "letter") {
      return e.key.length === 1 ? e.key : null;
    }
    const table = typeof cfg.layout === "string" ? LAYOUTS[cfg.layout] : cfg.layout;
    const entry = table && table[e.code];
    if (!entry) return e.key.length === 1 ? e.key : null;  // 未覆盖键 fallback e.key
    return e.shiftKey ? entry[1] : entry[0];
  }

  function escapeHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  }

  function render() {
    const { composition, caret, path, mappingKeys, items, page, pages, search, reverse } = state;
    if (!composition && mode !== "SEARCH") return hidePopup();
    let html = mode === "SEARCH" ? (reverse ? "?" : "/") + escapeHtml(search) : "";
    let preedit = "";
    for (let i = 0; i <= composition.length; ++i) {
      if (i && i < composition.length && path.includes(i) &&
          composition[i] !== "'" && composition[i - 1] !== "'") preedit += " ";
      if (i === caret) preedit += '<span class="ime-caret"></span>';
      if (i < composition.length) preedit += escapeHtml(composition[i]);
    }
    html += '<span class="ime-preedit" style="color:#4a90d9">' + preedit + "</span>";
    if (items.length) {
      html += '<div class="ime-cands">';
      items.forEach((text, i) => {
        const attr = mappingKeys.length ? "dyn" : mode === "SEARCH" ? "sc" : "idx";
        html += '<span class="ime-cand" data-' + attr + '="' + i +
          '" style="cursor:pointer;margin-right:12px"><small style="color:#999">' +
          (i + 1) + "</small> " + escapeHtml(text) +
          (mappingKeys.length ? " <small>" + escapeHtml(mappingKeys[i]) + "</small>" : "") + "</span>";
      });
      if (pages > 1) html += "<small>" + (page + 1) + "/" + pages + "页</small>";
      html += "</div>";
    }
    showPopup(html);
  }

  function dispatch(event = {}) {
    if (signal.aborted) return;
    const changed = lastValue !== val();
    if (changed) event.text = val();
    const { selectionStart: start, selectionEnd: end, selectionDirection } = textarea;
    const backwards = selectionDirection === "backward";
    if (changed || !state || start !== state.start || end !== state.end ||
        (start !== end && backwards !== state.backwards)) {
      Object.assign(event, { start, end, backwards });
    }
    if (state?.mappingKeys.length) event.resolved = state.items;
    const previous = state;
    state = session.step(event);
    if (state.mappingKeys.length) {
      state.items = state.items.map((v, i) => {
        if (previous?.composition === state.composition && previous.mappingKeys[i] === state.mappingKeys[i])
          return previous.items[i];
        return v.startsWith("eval:") ? evalMapping(v.slice(5)) : v;
      });
    }
    mode = state.mode;
    const edited = state.text !== undefined && state.text !== val();
    if (edited) textarea.value = state.text;
    lastValue = val();
    textarea.setSelectionRange(state.start, state.end, state.backwards ? "backward" : "forward");
    textarea.style.caretColor = (mode !== "INSERT" || cfg.touchCaret) ? "transparent" : "";
    if (mode !== previous?.mode || state.english !== previous?.english || event.options) {
      cfg.onMode(mode, state.english);
      for (const f of modeListeners) f(mode, state.english);
    }
    if (changed || edited) refreshGutter();
    if (changed || edited || previous?.highlight !== state.highlight || state.highlight) refreshHighlights();
    if (event.key || edited) ensureCursorVisible();
    updateBlockCaret();
    render();
    if (state.learned) cfg.onLearn?.();
    if (edited) {
      sending = true;
      try { textarea.dispatchEvent(new Event("input", { bubbles: true })); }
      finally { sending = false; }
    }
  }

  function configure(cancel = false) {
    const { vim, punctStyle, pagingKeys, indent, mappings } = cfg;
    dispatch({ options: { vim, punctStyle, pagingKeys, indent, mappings: mappings || {} }, cancel });
  }
  function onKeydown(e) {
    if (signal.aborted) return;
    if (e.key === "Shift") {
      if (!e.repeat) shiftLone = !e.metaKey && !e.altKey && !e.ctrlKey;
      return;
    }
    shiftLone = false;
    if (e.metaKey || e.altKey || e.isComposing) return;
    let key;
    if (e.ctrlKey) {
      if (e.key === "[" || e.key.toLowerCase() === "c") key = "Escape";
      else if (e.key === " ") key = "Ctrl+Space";
      else return;
    } else {
      if (["Control", "Alt", "Meta", "CapsLock"].includes(e.key)) return;
      key = resolveChar(e) || e.key;
    }
    e.preventDefault();
    dispatch({ key });
  }
  function onKeyup(e) {
    if (e.key === "Shift" && shiftLone) {
      shiftLone = false;
      dispatch({ key: "Shift" });
    }
  }

  function onScrollOrResize() {
    if (signal.aborted) return;
    updateBlockCaret();
    if (popup.style.display !== "none") render();
    backdrop.scrollTop = textarea.scrollTop;
    backdrop.scrollLeft = textarea.scrollLeft;
    gutter.scrollTop = textarea.scrollTop;
  }
  popup.addEventListener("pointerdown", e => {
    const candidate = e.target.closest(".ime-cand");
    if (candidate) {
      const { idx, dyn, sc } = candidate.dataset;
      dispatch({ key: String(Number(idx ?? dyn ?? sc) + 1) });
    }
  }, { signal });
  textarea.addEventListener("keydown", onKeydown, { signal });
  textarea.addEventListener("input", () => { if (!sending) dispatch(); }, { signal });
  textarea.addEventListener("focus", () => { dispatch(); }, { signal });
  textarea.addEventListener("blur", () => {
    shiftLone = false;
    hidePopup();
    updateBlockCaret();
  }, { signal });
  textarea.addEventListener("click", () => dispatch({ cancel: true }), { signal });
  document.addEventListener("keyup", onKeyup, { signal });
  window.addEventListener("scroll", onScrollOrResize, { capture: true, signal });
  window.addEventListener("resize", () => { onScrollOrResize(); refreshGutter(); }, { signal });
  const resizeObserver = typeof ResizeObserver === "undefined" ? null :
    new ResizeObserver(() => { if (!signal.aborted) { refreshGutter(); onScrollOrResize(); } });
  resizeObserver?.observe(textarea);

  // caret 样式（注入一次）
  const style = document.createElement("style");
  style.textContent =
    ".ime-caret{display:inline-block;width:2px;height:1.1em;background:#4a90d9;" +
    "vertical-align:text-bottom;margin:0 -1px;animation:ime-blink 1s step-start infinite}" +
    "@keyframes ime-blink{50%{opacity:0}}" +
    ".ime-backdrop mark{background:#ffe58a;color:transparent;border-radius:2px}" +
    ".ime-backdrop mark.ime-hl-cur{background:#ffab4d}";
  document.head.appendChild(style);

  const view = {
    setOption(o) {
      Object.assign(cfg, o);
      configure(!!o.mappings || !!o.getEngine || !!o.cancel);
    },
    onModeChange(fn) { modeListeners.add(fn); return () => modeListeners.delete(fn); },
    getMode: () => ({ mode, english: state.english, composing: !!state.composition }),
    focus: () => textarea.focus(),
    sendKey(d) { onKeydown({ preventDefault() {}, ...d }); },
    sendKeyUp: onKeyup,
    getLayoutTable: () =>
      (typeof cfg.layout === "string" ? LAYOUTS[cfg.layout] : cfg.layout) || LAYOUTS.qwerty,
    getCaretPixel: (markerCh) => caretPixel(markerCh),
    destroy() {
      if (signal.aborted) return;
      events.abort();
      modeListeners.clear();
      resizeObserver?.disconnect();
      session.destroy();
      if (originalStyle == null) textarea.removeAttribute("style");
      else textarea.setAttribute("style", originalStyle);
      wrap.replaceWith(textarea);
      popup.remove(); mirror.remove(); style.remove();
      blockCaret.remove(); gutterMirror.remove();
    },
  };
  try {
    configure();
    document.fonts?.ready.then(() => { if (!signal.aborted) refreshGutter(); });
    return view;
  } catch (e) {
    view.destroy();
    throw e;
  }
}

const ImeEditor = { attach, createSession, createContext, loadBytes, LAYOUTS, DEFAULT_MAPPINGS };
if (typeof module !== "undefined" && module.exports) module.exports = ImeEditor;
if (typeof window !== "undefined") global.ImeEditor = ImeEditor;
})(typeof window !== "undefined" ? window : globalThis);
