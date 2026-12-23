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
 *     layout: "qwerty",                 // dvorak | dvorak-mod | colemak | 自定义表
 *     keyMode: "physical",              // physical | letter
 *     vim: true,
 *     punctStyle: "zh",                 // zh | en | tw
 *     pagingKeys: ",.",                 // 默认 , . 和 [ ]；null 仅 PgUp/PgDn
 *     mappings: {",check": "✅", ",date": "eval:return ..."},
 *     lineNumbers: true, expandTab: true,  // :set nu! / :set noet，ts=sw=4
 *     onSettings: ({lineNumbers, expandTab}) => {},
 *     onMode: (mode, english) => {},    // NORMAL / INSERT / VISUAL [LINE|BLOCK] / SEARCH / COMMAND
 *   });
 *   inst.setOption({layout: ...});      // 运行时改配置
 *   inst.onModeChange((mode, english) => {});   // 订阅模式/中英变化，返回退订函数
 *   inst.destroy();
 *
 * 程序注入接口（virtual-keyboard.js 触屏虚拟键盘走这里）：
 *   inst.sendKey({key, code, shiftKey, ctrlKey})   // 与物理键盘同一管线
 *   inst.sendKeyUp({key: "Control"})               // 单按 Control / Shift 在 keyup 时切中英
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
// Each printable US key has a physical DOM code. The terminal uses the same
// table, exported by "make layouts", with incoming QWERTY characters as keys.
const CODE_ROWS = [
  "Backquote Digit1 Digit2 Digit3 Digit4 Digit5 Digit6 Digit7 Digit8 Digit9 Digit0 Minus Equal",
  "KeyQ KeyW KeyE KeyR KeyT KeyY KeyU KeyI KeyO KeyP BracketLeft BracketRight Backslash",
  "KeyA KeyS KeyD KeyF KeyG KeyH KeyJ KeyK KeyL Semicolon Quote",
  "KeyZ KeyX KeyC KeyV KeyB KeyN KeyM Comma Period Slash",
];
const NUMBER_ROW = "`1234567890-=";
const SHIFTED = Object.fromEntries([..."`1234567890-=[]\\;',./"]
  .map((ch, i) => [ch, "~!@#$%^&*()_+{}|:\"<>?"[i]]));

function rowsToLayout(...rows) {
  const table = {};
  for (const [n, chars] of rows.entries()) {
    const codes = CODE_ROWS[n].split(" ");
    if (chars.length !== codes.length) throw new Error("Invalid keyboard row " + n);
    codes.forEach((code, i) => {
      const ch = chars[i];
      table[code] = [ch, SHIFTED[ch] || ch.toUpperCase()];
    });
  }
  table.Space = [" ", " "];
  return table;
}

const LAYOUTS = {
  qwerty: rowsToLayout(NUMBER_ROW, "qwertyuiop[]\\", "asdfghjkl;'", "zxcvbnm,./"),
  dvorak: rowsToLayout("`1234567890[]", "',.pyfgcrl/=\\", "aoeuidhtns-", ";qjkxbmwvz"),
  // tangzhixiong 的 Dvorak 变体，见 shuangpin-heatmap/shuangpin_heatmap.py。
  dvorak4tzx: rowsToLayout(NUMBER_ROW, ";,.kyfgclz[]\\", "aoeiudrtsn'", "pqjhxbmwv/"),
  colemak: rowsToLayout(NUMBER_ROW, "qwfpgjluy;[]\\", "arstdhneio'", "zxcvbkm,./"),
};

function layoutTable(layout) {
  if (typeof layout === "string") {
    const id = layout.toLowerCase().replace(/[ _()（）-]/g, "");
    const name = id === "dvorakmod" ? "dvorak4tzx" : id === "colmak" ? "colemak" : id;
    if (!Object.hasOwn(LAYOUTS, name)) throw new Error("未知键盘布局 " + layout);
    return LAYOUTS[name];
  }
  // A custom file can be a full export or just the keys changed from QWERTY.
  if (!layout || Array.isArray(layout) || typeof layout !== "object" || !Object.keys(layout).length)
    throw new TypeError("键盘布局应为非空 JSON 对象");
  const table = { ...LAYOUTS.qwerty };
  for (const [code, pair] of Object.entries(layout)) {
    if (!Object.hasOwn(table, code)) throw new Error("未知键位 " + code);
    if (!Array.isArray(pair) || pair.length !== 2 ||
        pair.some(ch => typeof ch !== "string" || !/^[^\x00-\x1f\x7f-\x9f\ud800-\udfff]$/u.test(ch)))
      throw new TypeError(code + " 需要两个可打印字符");
    if (code === "Space" && pair[0] !== pair[1])
      throw new Error("终端无法区分空格和 Shift+空格");
    table[code] = pair.slice();
  }
  return table;
}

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
    lineNumbers: true,
    expandTab: true,
    touchCaret: false,          // true = INSERT 模式也自绘细光标（触屏虚拟键盘用）
    onMode: () => {},
  }, opts);

  if (!textarea || textarea.tagName !== "TEXTAREA" || !textarea.parentNode)
    throw new TypeError("attach requires a mounted textarea");
  let table = layoutTable(cfg.layout);
  const session = createSession(() => cfg.getEngine());
  const originalStyle = textarea.getAttribute("style");
  const events = new AbortController();
  const { signal } = events;
  const modeListeners = new Set();
  let state, mode, modifierTap = null, sending = false, lastValue;
  const val = () => textarea.value;
  const cur = () => state ? state.cursor : textarea.selectionStart;

  // ---------- DOM：候选弹窗 ----------
  const popup = document.createElement("div");
  popup.className = "ime-popup";
  popup.style.cssText =
    "position:fixed;display:none;z-index:9999;background:#fff;border:1px solid #ccc;" +
    "border-radius:6px;box-shadow:0 4px 16px rgba(0,0,0,.15);padding:6px 10px;" +
    "font:16px/1.7 -apple-system,'PingFang SC',sans-serif;color:#24292f;" +
    "box-sizing:border-box;width:max-content;overflow:auto;overflow-wrap:anywhere;";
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
  gutter.style.cssText = "flex:none;contain:size;box-sizing:border-box;overflow:hidden;user-select:none;text-align:right;color:#999;padding:0 8px";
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
  textarea.style.tabSize = "4";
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

  // Match the textarea's *client* width (excluding borders and scrollbars).
  // Use the same measurements for scrolling, the block caret and the IME.
  function textMetrics(layer) {
    const cs = getComputedStyle(textarea);
    for (const p of ["fontFamily", "fontSize", "fontWeight", "fontStyle", "lineHeight",
                     "letterSpacing", "wordSpacing", "textAlign", "textIndent", "direction",
                     "whiteSpace", "overflowWrap", "wordBreak", "tabSize",
                     "paddingTop", "paddingRight", "paddingBottom", "paddingLeft"]) {
      layer.style[p] = cs[p];
    }
    layer.style.boxSizing = "border-box";
    layer.style.width = textarea.clientWidth + "px";
    return cs;
  }

  function caretPixel(markerCh) {
    const ta = textarea, p = cur(), v = val();
    const cs = textMetrics(mirror);
    const ch = p < v.length && v[p] !== "\n" ? String.fromCodePoint(v.codePointAt(p)) : "";
    mirror.textContent = v.slice(0, p);
    const marker = document.createElement("span");
    marker.textContent = ch || "\u200b";
    mirror.appendChild(marker);
    // Include the rest of the word so wrapping agrees at word boundaries.
    const end = v.indexOf("\n", p);
    mirror.append(v.slice(p + ch.length, end < 0 ? v.length : end));
    const rect = ta.getBoundingClientRect(), box = mirror.getBoundingClientRect();
    const mark = marker.getBoundingClientRect();
    const lh = parseFloat(cs.lineHeight) || mark.height;
    const x = rect.left + ta.clientLeft + mark.left - box.left - ta.scrollLeft;
    const y = rect.top + ta.clientTop + mark.top - box.top - (lh - mark.height) / 2 - ta.scrollTop;
    if (markerCh && markerCh !== ch) marker.textContent = markerCh;
    const width = markerCh ? marker.getBoundingClientRect().width : 0;
    return { x, y, width, lineHeight: lh };
  }

  function syncLayers() {
    backdrop.scrollTop = textarea.scrollTop;
    backdrop.scrollLeft = textarea.scrollLeft;
    gutter.scrollTop = textarea.scrollTop;
  }

  function refreshHighlights() {
    const v = val(), pat = state.highlight;
    textMetrics(backdrop);
    backdrop.style.left = textarea.clientLeft + "px";
    backdrop.style.top = textarea.clientTop + "px";
    backdrop.style.height = textarea.clientHeight + "px";
    let html = "", pos = 0;
    const mark = (a, b, cls, edges) => {
      const style = edges ? ' style="--trim-left:' + edges[0] + 'ch;--trim-right:' + edges[1] + 'ch"' : "";
      html += escapeHtml(v.slice(pos, a)) + '<mark class="' + cls + '"' + style + '>' +
              escapeHtml(v.slice(a, b)) + "</mark>";
      pos = b;
    };
    if (mode === "VISUAL BLOCK") {
      state.ranges.forEach(([a, b], i) => mark(a, b, "ime-selection", state.tabEdges?.[i]));
    } else if (pat) {
      for (let i = v.indexOf(pat); i >= 0; i = v.indexOf(pat, pos))
        mark(i, i + pat.length, i === cur() ? "ime-hl-cur" : "");
    } else {
      backdrop.textContent = "";
      return;
    }
    backdrop.innerHTML = html + escapeHtml(v.slice(pos)) + "\u200b";
    syncLayers();
  }

  function ensureCursorVisible() {
    const ta = textarea, cs = getComputedStyle(ta);
    const { x, y, lineHeight } = caretPixel();
    const rect = ta.getBoundingClientRect();
    const top = rect.top + ta.clientTop, left = rect.left + ta.clientLeft;
    const min = top + parseFloat(cs.paddingTop);
    const max = top + ta.clientHeight - parseFloat(cs.paddingBottom);
    if (y < min) ta.scrollTop += Math.floor(y - min);
    else if (y + lineHeight > max) ta.scrollTop += Math.ceil(y + lineHeight - max);
    if (x < left) ta.scrollLeft += Math.floor(x - left);
    else if (x >= left + ta.clientWidth) ta.scrollLeft += Math.ceil(x - left - ta.clientWidth + 1);
    syncLayers();
  }

  // 行号 gutter：量出每个逻辑行的折行高度，行号对齐首视觉行
  function refreshGutter() {
    gutter.style.display = state.lineNumbers ? "" : "none";
    if (!state.lineNumbers) return;
    const ta = textarea, lines = ta.value.split("\n");
    const cs = getComputedStyle(ta);
    gutter.style.fontFamily = cs.fontFamily;
    gutter.style.fontSize = cs.fontSize;
    gutter.style.width = "calc(" + String(lines.length).length + "ch + 18px)";
    textMetrics(gutterMirror);
    const padTop = ta.clientTop + parseFloat(cs.paddingTop);
    const padBottom = ta.offsetHeight - ta.clientHeight - ta.clientTop + parseFloat(cs.paddingBottom);
    gutterMirror.innerHTML = lines.map((l) =>
      "<div>" + (escapeHtml(l) || " ") + "</div>").join("");
    // getBoundingClientRect 取小数高度，避免 offsetHeight 取整累计误差
    const hs = [...gutterMirror.children].map((c) => c.getBoundingClientRect().height);
    gutter.innerHTML = lines.map((_, i) =>
      `<div style="height:${hs[i]}px;line-height:${cs.lineHeight}">${i + 1}</div>`
    ).join("");
    gutter.style.paddingTop = padTop + "px";
    gutter.style.paddingBottom = padBottom + "px";
    gutter.scrollTop = ta.scrollTop;
  }

  function updateBlockCaret() {
    const thin = mode === "INSERT" && cfg.touchCaret;   // 触屏 readonly 下无原生光标，自绘细线
    if ((mode !== "NORMAL" && !mode.startsWith("VISUAL") && !thin) || document.activeElement !== textarea) {
      blockCaret.style.display = "none";
      return;
    }
    const v = val(), p = cur();
    const ch = p < v.length && v[p] !== "\n" ? String.fromCodePoint(v.codePointAt(p)) : " ";
    const px = caretPixel(ch);   // 只量宽度；字形由 textarea 自己画
    const rect = textarea.getBoundingClientRect();
    if (px.y + px.lineHeight <= rect.top || px.y >= rect.bottom || px.x < rect.left || px.x > rect.right) {
      blockCaret.style.display = "none";
      return;
    }
    blockCaret.style.left = px.x + "px";
    blockCaret.style.top = px.y + "px";
    blockCaret.style.width = (thin ? 2 : Math.max(px.width, 4)) + "px";
    blockCaret.style.height = px.lineHeight + "px";
    blockCaret.style.borderRadius = thin ? "0" : "2px";
    blockCaret.style.display = "block";
  }

  function placePopup() {
    const { x, y, lineHeight } = caretPixel();
    const vp = window.visualViewport;
    const left = (vp?.offsetLeft || 0) + 4, top = (vp?.offsetTop || 0) + 4;
    const right = left + (vp?.width || window.innerWidth) - 8;
    let bottom = top + (vp?.height || window.innerHeight) - 8;
    const panel = document.querySelector(".vkb-panel")?.getBoundingClientRect();
    if (panel?.height) bottom = Math.min(bottom, panel.top - 4);
    const rect = textarea.getBoundingClientRect();
    const visible = y + lineHeight > Math.max(top, rect.top) && y < Math.min(bottom, rect.bottom);
    popup.style.visibility = visible ? "visible" : "hidden";
    if (!visible) return;
    const above = y - 3 - top, below = bottom - y - lineHeight - 3;
    popup.style.maxWidth = Math.min(560, right - left) + "px";
    popup.style.maxHeight = Math.max(40, above, below) + "px";
    const pw = popup.offsetWidth, ph = popup.offsetHeight;
    const up = ph > below && above > below;
    popup.style.top = Math.max(top, up ? y - ph - 3 : y + lineHeight + 3) + "px";
    popup.style.left = Math.max(left, Math.min(x, right - pw)) + "px";
  }
  function showPopup(html) {
    popup.innerHTML = html;
    popup.style.display = "block";
    popup.scrollTop = 0;
    placePopup();
  }
  function hidePopup() { popup.style.display = "none"; }
  function resolveChar(e) {
    if (cfg.keyMode === "letter") {
      return e.key.length === 1 ? e.key : null;
    }
    const entry = table[e.code];
    if (!entry) return e.key.length === 1 ? e.key : null;  // 未覆盖键 fallback e.key
    return e.shiftKey ? entry[1] : entry[0];
  }

  function escapeHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  }

  // 少数系统把扩展区汉字绘成空白。仅测量这类单字，选词仍按原索引提交。
  let candidateMetrics;
  function candidateLabel(text) {
    const cp = text.length === 2 && text.codePointAt(0);
    if (cp >= 0x20000 && cp < 0x40000) {
      if (candidateMetrics === undefined) {
        candidateMetrics = document.createElement("canvas").getContext("2d");
        if (candidateMetrics) candidateMetrics.font = popup.style.font;
      }
      if (candidateMetrics) {
        const box = candidateMetrics.measureText(text);
        if (box.actualBoundingBoxAscent === 0 && box.actualBoundingBoxDescent === 0)
          return '<small title="字体缺字，选中仍输入原字">U+' + cp.toString(16).toUpperCase() + "</small>";
      }
    }
    return escapeHtml(text);
  }

  function render() {
    const { composition, caret, path, mappingKeys, items, page, pages, search, reverse } = state;
    if (state.command || state.message)
      return showPopup('<code>' + escapeHtml(state.command || state.message) + "</code>");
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
          '" style="display:inline-block;max-width:100%;cursor:pointer;margin-right:12px"><small style="color:#999">' +
          (i + 1) + "</small> " + candidateLabel(text) +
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
    // The non-Vim editor is reported as EDIT by the C++ core but still uses
    // the normal text caret. Only modal modes hide it for the custom caret.
    const hideNativeCaret = cfg.vim && (mode !== "INSERT" || cfg.touchCaret);
    textarea.style.caretColor = hideNativeCaret ? "transparent" : "";
    if (mode !== previous?.mode || state.english !== previous?.english || event.options) {
      cfg.onMode(mode, state.english);
      for (const f of modeListeners) f(mode, state.english);
    }
    const gutterChanged = previous?.lineNumbers !== state.lineNumbers;
    cfg.lineNumbers = state.lineNumbers;
    cfg.expandTab = state.expandTab;
    if (changed || edited || gutterChanged) refreshGutter();
    if (changed || edited || gutterChanged || previous?.highlight !== state.highlight || state.highlight ||
        mode === "VISUAL BLOCK" || previous?.mode === "VISUAL BLOCK") refreshHighlights();
    if (previous && (gutterChanged || previous.expandTab !== state.expandTab))
      cfg.onSettings?.({ lineNumbers: state.lineNumbers, expandTab: state.expandTab });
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
    const { vim, punctStyle, pagingKeys, lineNumbers, expandTab, mappings } = cfg;
    dispatch({ options: { vim, punctStyle, pagingKeys, lineNumbers, expandTab, mappings: mappings || {} }, cancel });
  }
  function onKeydown(e) {
    if (signal.aborted) return;
    if (e.key === "Shift" || e.key === "Control") {
      if (!e.repeat) {
        const alone = !modifierTap && !e.metaKey && !e.altKey && !e.isComposing &&
          !(e.key === "Shift" ? e.ctrlKey : e.shiftKey);
        modifierTap = alone ? e.key : null;
      }
      return;
    }
    modifierTap = null;
    if (e.metaKey || e.altKey || e.isComposing) return;
    let key;
    if (e.ctrlKey) {
      if (e.key === "[" || e.key.toLowerCase() === "c") key = "Escape";
      else if (!e.shiftKey && (e.key.toLowerCase() === "v" || resolveChar(e) === "v") &&
               (mode === "NORMAL" || mode.startsWith("VISUAL"))) key = "Ctrl+V";
      else return;  // Ctrl+Space belongs to the OS. Keep Ctrl+V paste in Insert.
    } else {
      if (["Alt", "Meta", "CapsLock"].includes(e.key)) return;
      key = resolveChar(e) || e.key;
    }
    e.preventDefault();
    if (e.repeat && (key === "F2" || key === "Ctrl+V")) return;
    dispatch({ key });
  }
  function onKeyup(e) {
    const tap = modifierTap;
    modifierTap = null;
    if (tap === e.key && !e.altKey && !e.metaKey && !e.shiftKey && !e.ctrlKey && !e.isComposing)
      dispatch({ key: tap });
  }

  function onScrollOrResize() {
    if (signal.aborted) return;
    updateBlockCaret();
    if (popup.style.display !== "none") placePopup();
    syncLayers();
  }
  function relayout() {
    if (signal.aborted) return;
    refreshGutter();
    refreshHighlights();
    onScrollOrResize();
  }
  popup.addEventListener("pointerdown", e => {
    const candidate = e.target.closest(".ime-cand");
    if (candidate) {
      const { idx, dyn, sc } = candidate.dataset;
      dispatch({ key: String(Number(idx ?? dyn ?? sc) + 1) });
    }
  }, { signal });
  textarea.addEventListener("keydown", onKeydown, { signal });
  textarea.addEventListener("paste", e => {
    const text = e.clipboardData?.getData("text/plain");
    if (!text) return;
    e.preventDefault();
    dispatch({ paste: text.replace(/\r\n?/g, "\n") });
  }, { signal });
  textarea.addEventListener("input", () => { if (!sending) dispatch(); }, { signal });
  textarea.addEventListener("focus", () => { dispatch(); }, { signal });
  textarea.addEventListener("blur", () => {
    modifierTap = null;
    hidePopup();
    updateBlockCaret();
  }, { signal });
  textarea.addEventListener("click", () => dispatch({ cancel: true }), { signal });
  document.addEventListener("keyup", onKeyup, { signal });
  document.addEventListener("pointerdown", () => { modifierTap = null; }, { capture: true, signal });
  window.addEventListener("blur", () => { modifierTap = null; }, { signal });
  window.addEventListener("scroll", onScrollOrResize, { capture: true, signal });
  window.addEventListener("resize", relayout, { signal });
  window.visualViewport?.addEventListener("resize", onScrollOrResize, { signal });
  window.visualViewport?.addEventListener("scroll", onScrollOrResize, { signal });
  const resizeObserver = typeof ResizeObserver === "undefined" ? null :
    new ResizeObserver(relayout);
  resizeObserver?.observe(textarea);

  // caret 样式（注入一次）
  const style = document.createElement("style");
  style.textContent =
    ".ime-caret{display:inline-block;width:2px;height:1.1em;background:#4a90d9;" +
    "vertical-align:text-bottom;margin:0 -1px 0 .25em;animation:ime-blink 1s step-start infinite}" +
    "@keyframes ime-blink{50%{opacity:0}}" +
    ".ime-backdrop mark{background:#ffe58a;color:transparent;border-radius:2px}" +
    ".ime-backdrop mark.ime-hl-cur{background:#ffab4d}" +
    ".ime-backdrop mark.ime-selection{border-radius:0;background:linear-gradient(to right," +
    "transparent var(--trim-left,0ch),#9bc8ff var(--trim-left,0ch)," +
    "#9bc8ff calc(100% - var(--trim-right,0ch)),transparent calc(100% - var(--trim-right,0ch)))}";
  document.head.appendChild(style);

  const view = {
    setOption(o) {
      if (Object.hasOwn(o, "layout")) table = layoutTable(o.layout);
      Object.assign(cfg, o);
      configure(!!o.mappings || !!o.getEngine || !!o.cancel);
    },
    onModeChange(fn) { modeListeners.add(fn); return () => modeListeners.delete(fn); },
    getSettings: () => ({ lineNumbers: state.lineNumbers, expandTab: state.expandTab }),
    getSelectionRanges: () => state.ranges.map(range => range.slice()),
    getMode: () => ({ mode, english: state.english, composing: !!state.composition }),
    focus: () => textarea.focus(),
    sendKey(d) { onKeydown({ preventDefault() {}, ...d }); },
    sendKeyUp: onKeyup,
    getLayoutTable: () => table,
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
    document.fonts?.ready.then(relayout);
    return view;
  } catch (e) {
    view.destroy();
    throw e;
  }
}

const ImeEditor = { attach, createSession, createContext, loadBytes, layoutTable, LAYOUTS, DEFAULT_MAPPINGS };
if (typeof module !== "undefined" && module.exports) module.exports = ImeEditor;
if (typeof window !== "undefined") global.ImeEditor = ImeEditor;
})(typeof window !== "undefined" ? window : globalThis);
