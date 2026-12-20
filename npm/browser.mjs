// Native browser ES module. Assets resolve next to the package or via assetsBase.
import createNaivePinyin from "./naive_pinyin.mjs";
import "./ime-editor.js";

// Importing the entry during server-side rendering must not touch the DOM.
const mounted = new WeakSet();
const assets = {
  wasm: ["naive_pinyin.wasm", new URL("./naive_pinyin.wasm", import.meta.url)],
  dict: ["naive_pinyin.dict.txt", new URL("./naive_pinyin.dict.txt", import.meta.url)],
  lm: ["naive_pinyin.bigram.bin", new URL("./naive_pinyin.bigram.bin", import.meta.url)],
  ziranma: ["ziranma.json", new URL("./ziranma.json", import.meta.url)],
};

async function loadEngine({ assetsBase, config, ziranma, shuangpin, lm = true }) {
  const { createContext, loadBytes } = window.ImeEditor;
  const base = assetsBase && new URL(assetsBase, document.baseURI);
  function assetURL(name) {
    const [file, asset] = assets[name];
    return base ? new URL(file, base) : asset;
  }
  async function data(name) {
    const url = assetURL(name);
    const response = await fetch(url);
    if (!response.ok) throw new Error(url + ": HTTP " + response.status);
    return name === "ziranma" ? response.json() : new Uint8Array(await response.arrayBuffer());
  }

  const [M, dict, model, scheme] = await Promise.all([
    createNaivePinyin({ locateFile: () => assetURL("wasm").href }),
    data("dict"),
    lm ? data("lm").catch(() => null) : null, // optional, unigram fallback
    ziranma && shuangpin == null && config?.shuangpin == null ? data("ziranma") : null,
  ]);
  const options = { max_candidates: 50, ...scheme, ...config };
  if (shuangpin != null) options.shuangpin = shuangpin;
  const ctx = createContext(M, options, dict);
  try {
    if (model) loadBytes(M, ctx, M._np_load_lm, model);
    return { M, ctx, destroy: () => M._np_destroy(ctx) };
  } catch (e) {
    M._np_destroy(ctx);
    throw e;
  }
}

/** Mount on a textarea or add a textarea to a container. */
export async function attachVim(target, options = {}) {
  if (typeof document === "undefined") throw new Error("attachVim needs a browser DOM");
  const { attach } = window.ImeEditor;
  const host = typeof target === "string" ? document.querySelector(target) : target;
  if (!host?.matches?.("textarea,div,section,article,main"))
    throw new TypeError("Expected a textarea, a container, or its selector");
  if (mounted.has(host)) throw new Error("Vim already attached");
  mounted.add(host);
  const textarea = host.matches("textarea") ? host : document.createElement("textarea");
  const ownsEngine = !options.engine;
  let engine, view, status, disposed = false;
  function destroy() {
    if (disposed) return;
    disposed = true;
    view?.destroy();
    status?.remove();
    if (host !== textarea) textarea.remove();
    if (ownsEngine) engine?.destroy();
    mounted.delete(host);
  }
  try {
    engine = options.engine || await loadEngine(options);
    if (host !== textarea) {
      textarea.rows = 12;
      textarea.setAttribute("aria-label", "Vim");
      host.appendChild(textarea);
    }
    if (options.status !== false) {
      status = document.createElement("output");
      status.className = "ime-status";
      status.style.cssText = "display:block;font:12px/2 monospace;color:inherit";
      textarea.after(status);
    }
    view = attach(textarea, {
      ...options,
      getEngine: () => engine,
      onMode(mode, english) {
        if (status) status.textContent = mode + (["INSERT", "SEARCH"].includes(mode)
          ? (english ? " · EN" : " · 中") : "");
        options.onMode?.(mode, english);
      },
    });
    return {
      ...view, textarea, destroy,
      dumpUser() {
        if (disposed || !engine.ctx) throw new Error("Inactive editor");
        return JSON.parse(engine.M.ccall("np_dump_user", "string", ["number"], [engine.ctx]));
      },
    };
  } catch (e) {
    destroy();
    throw e;
  }
}
