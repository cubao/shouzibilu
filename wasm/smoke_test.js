// naive_pinyin wasm node 冒烟测试
// 用法: node wasm/smoke_test.js  (先 make wasm)
"use strict";

const fs = require("fs");
const path = require("path");

const createNaivePinyin = require("./naive_pinyin.js");

let failures = 0;
function check(name, cond) {
  if (cond) {
    console.log("PASS  " + name);
  } else {
    console.log("FAIL  " + name);
    ++failures;
  }
}

async function main() {
  const Module = await createNaivePinyin();

  const dictPath = path.join(__dirname, "../data/naive_pinyin.dict.txt");
  const configPath = path.join(__dirname, "ziranma.json");
  const dictData = fs.readFileSync(dictPath);
  const config = JSON.parse(fs.readFileSync(configPath, "utf8"));
  config.fuzzy = [["z", "zh"], ["in", "ing"]];
  config.max_candidates = 8;

  // 创建引擎（双拼配置）
  const ctx = Module.ccall("np_create", "number", ["string"],
                           [JSON.stringify(config)]);
  check("np_create returns ctx", ctx !== 0);

  // 加载词典：拷入 wasm 内存
  const bufPtr = Module._malloc(dictData.length);
  Module.HEAPU8.set(dictData, bufPtr);
  const ok = Module.ccall("np_load_dict", "number",
                          ["number", "number", "number"],
                          [ctx, bufPtr, dictData.length]);
  Module._free(bufPtr);
  check("np_load_dict ok", ok === 1);

  function query(input, context = ctx) {
    const s = Module.ccall("np_query", "string", ["number", "string"],
                           [context, input]);
    return JSON.parse(s);
  }

  // 全拼（另建一个无 shuangpin 的引擎）
  const ctxFull = Module.ccall("np_create", "number", ["string"], ["{}"]);
  const bufPtr2 = Module._malloc(dictData.length);
  Module.HEAPU8.set(dictData, bufPtr2);
  check("加载全拼词典", Module._np_load_dict(ctxFull, bufPtr2, dictData.length) === 1);
  Module._free(bufPtr2);
  const full = input => query(input, ctxFull).candidates;
  check("全拼 nihaoshijie -> 你好世界", full("nihaoshijie")[0].text === "你好世界");
  const wx = full("wanxiangpinyin")[0];
  check("万象 Lite 整词及学习键", wx.text === "万象拼音" && wx.consumed === 14 &&
        wx.segments.length === 1 && wx.segments[0].key === "wan xiang pin yin");
  check("成词鼻音 ng", full("nghaode")[0].text === "嗯好的");
  check("üè 归一化", full("luewei")[0].segments[0].key === "lve wei");

  // 双拼
  const r1 = query("nihkuijx");
  check("双拼 nihkuijx -> 你好世界",
        r1.candidates[0] && r1.candidates[0].text === "你好世界");

  const r2 = query("vshwrfmngshego");
  check("双拼 vshwrfmngshego -> 中华人民共和国",
        r2.candidates[0] && r2.candidates[0].text === "中华人民共和国");

  check("自然码万象拼音", query("wjxdpnyn").candidates[0].text === "万象拼音");
  check("自然码 ng 仍为 neng", query("ng").candidates[0].text === "能");
  check("自然码 np 为 nun", query("np").candidates[0].text === "黁");
  check("模糊音 z/zh", query("zi").candidates.some(c => c.segments[0].key === "zhi"));

  // 非法输入
  const r4 = query("Ni3");
  check("非法输入返回 error", r4.error !== undefined);

  // 动态调频
  const before = full("jinan");
  const other = before.find(c => c.text === "极难");
  check("济南先于极难", before[0].text === "济南" && other);
  Module.ccall("np_commit", null, ["number", "string"],
               [ctxFull, JSON.stringify(other.segments)]);
  check("提交后候选翻转", full("jinan")[0].text === other.text);

  // 自造词 + 导出/重载
  Module.ccall("np_learn_word", null, ["number", "string", "string"],
               [ctxFull, "tang zhi xiong", "唐志雄"]);
  const r5 = JSON.parse(Module.ccall("np_query", "string",
                                     ["number", "string"],
                                     [ctxFull, "tangzhixiong"]));
  check("自造词进入候选", r5.candidates[0] &&
        r5.candidates[0].text === "唐志雄");
  const dump = Module.ccall("np_dump_user", "string", ["number"], [ctxFull]);
  const dumpJson = JSON.parse(dump);
  check("np_dump_user 导出自造词",
        dumpJson.some(e => e.word === "唐志雄" && e.pinyin === "tang zhi xiong"));

  // np_segment: 全拼 DAG 全边界 + 双拼恒 2 键
  const seg1 = JSON.parse(Module.ccall("np_segment", "string",
                                       ["number", "string"], [ctxFull, "fangan"]));
  check("np_segment 全拼 DAG 全边界",
        JSON.stringify(seg1.boundaries) === "[0,2,3,4,5,6]");
  const seg2 = JSON.parse(Module.ccall("np_segment", "string",
                                       ["number", "string"], [ctx, "wodedkdp"]));
  check("np_segment 双拼恒 2 键一站",
        JSON.stringify(seg2.boundaries) === "[0,2,4,6,8]");

  // 使用确实依赖跨词搭配的输入，验证同一上下文切换和清空模型。
  const sentence = "wokuaibuzouguolai";
  const plain = full(sentence);
  const lmData = fs.readFileSync(path.join(__dirname, "../data/wanxiang.gram.bin"));
  const lmPtr = Module._malloc(lmData.length);
  Module.HEAPU8.set(lmData, lmPtr);
  check("加载万象搭配模型", Module._np_load_lm(ctxFull, lmPtr, lmData.length) === 1);
  check("快步走的搭配改变首选", plain[0].text !== "我快步走过来" &&
        full(sentence)[0].text === "我快步走过来");
  check("整句 今天的天气很好", full("jintiandetianqihenhao")[0].text === "今天的天气很好");
  check("拒绝截断的模型", Module._np_load_lm(ctxFull, lmPtr, lmData.length - 1) === 0);
  Module._free(lmPtr);
  check("坏表回退 unigram", JSON.stringify(full(sentence)) === JSON.stringify(plain));

  Module.ccall("np_destroy", null, ["number"], [ctx]);
  Module.ccall("np_destroy", null, ["number"], [ctxFull]);

  console.log("----");
  console.log(failures === 0 ? "OK: all smoke tests passed"
                             : `FAILED: ${failures} failures`);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch(e => {
  console.error("smoke test crashed:", e);
  process.exit(1);
});
