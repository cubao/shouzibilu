#!/usr/bin/env python3
"""regression.py - 排序质量回归测试集

通过 native CLI 批量查询并断言候选排序，用于：
  - 万象词表和搭配模型更新前后的质量对比
  - 打分参数(segment_penalty 等)调整时的回归

用法:
  python3 tools/regression.py [--cli build/native/cli]
                              [--dict data/naive_pinyin.dict.txt]
                              [--config '{}'] [--lm data/wanxiang.gram.bin] [-v]
"""

import argparse
import json
import subprocess
import sys

# 断言类型:
#   ("first", "X")      首选必须是 X
#   ("above", ("A","B")) A 与 B 都在候选中且 A 排在 B 前
#   ("has", "X")        候选中包含 X
CASES = [
    # (输入, [断言...], 备注)
    ("zhonghuarenmingongheguo", [("first", "中华人民共和国")], "长词"),
    ("shijie", [("first", "世界"), ("above", ("世界", "使节"))], "高频二字"),
    ("jinan", [("above", ("济南", "极难"))], "地名与同音词"),
    ("xian", [("first", "先")], "单字优先于生僻词"),
    ("woxihuan", [("first", "我喜欢")], "常用三字"),
    ("beijing", [("first", "北京")], "地名"),
    ("zhongguo", [("first", "中国")], "国名"),
    ("jisuanji", [("first", "计算机")], "三字术语"),
    ("suanfa", [("first", "算法")], "术语"),
    ("tianqi", [("first", "天气")], "常用二字"),
    ("pengyou", [("first", "朋友")], "常用二字"),
    ("gongzuo", [("first", "工作")], "常用二字"),
    ("xuexi", [("first", "学习")], "常用二字"),
    ("chengxu", [("first", "程序")], "常用二字"),
    ("shijian", [("first", "时间")], "多音字常见义"),
    ("yinwei", [("first", "因为")], "常用连词"),
    ("meiyou", [("first", "没有")], "高频词"),
    ("women", [("first", "我们")], "高频词"),
    ("xianzai", [("first", "现在")], "高频词"),
]

# 七张简体表、多音与错音读法、全拼 ü 写法，在有无搭配模型时都检查。
WANXIANG_CASES = [
    ("wanxiangpinyin", [("first", "万象拼音"), ("entry", ("万象拼音", "wan xiang pin yin"))], "基础词条"),
    ("duojiabing", [("first", "多加冰")], "口语短语"),
    ("jiangejidan", [("first", "煎个鸡蛋")], "动宾短语"),
    ("luosuo", [("above", ("啰唆", "啰嗦"))], "同音异形"),
    ("suantai", [("above", ("蒜薹", "蒜苔"))], "近权重顺序"),
    ("huoerguosishi", [("first", "霍尔果斯市")], "地名"),
    ("sushi", [("entry", ("苏轼", "su shi"))], "名人"),
    ("zhangxueyou", [("first", "张学友")], "艺人"),
    ("haigeitamen", [("first", "还给他们")], "多音"),
    ("huangeitamen", [("first", "还给他们")], "多音"),
    ("shijiershang", [("first", "拾级而上")], "常见错读"),
    ("shejiershang", [("first", "拾级而上")], "本音"),
    ("hm", [("first", "噷")], "零权重单字"),
    ("nun", [("first", "黁")], "补全音节"),
    ("nghaode", [("entry", ("嗯好的", "ng hao de"))], "独立鼻音"),
    ("en", [("first", "嗯")], "鼻音"),
    ("eng", [("first", "嗯")], "鼻音"),
    ("nver", [("first", "女儿")], "ü"),
    ("lvcha", [("first", "绿茶")], "ü"),
    ("nvedai", [("first", "虐待")], "üè"),
    ("nuedai", [("entry", ("虐待", "nve dai"))], "同一学习键"),
    ("lvewei", [("first", "略微")], "üè"),
    ("luewei", [("entry", ("略微", "lve wei"))], "同一学习键"),
    ("jvzi", [("entry", ("句子", "ju zi"))], "j + ü"),
    ("xi'an", [("first", "西安")], "显式切分"),
    ("nihaoshijie", [("first", "你好世界")], "整句基本"),
]

# 万象搭配模型开启下的整句排序。

LM_CASES = [
    # (输入, [断言...], 备注)
    ("jintiandetianqihenhao", [("first", "今天的天气很好")], "天气句"),
    ("womenxuyaojiejuewenti", [("first", "我们需要解决问题")], "需要解决"),
    ("tianxiawuxing", [("has", "天下五行"), ("has", "天下无形"),
                       ("above", ("天下五行", "提案下五星"))],
     "歧义切分 ti+an"),
    ("jiejuefangan", [("first", "解决方案"),
                      ("above", ("解决方案", "解决反感"))], "精确行全键优先"),
    ("womenyaoyanjiuzhegefangan",
     [("first", "我们要研究这个方案")], "同音节数切分按分排序"),
    ("zheshiyigehenhaodejiejuefangan",
     [("first", "这是一个很好的解决方案")], "长句切分"),
    ("wokuaibuzouguolai", [("first", "我快步走过来")], "搭配选择快步"),
    ("suizheshijiandeliushi", [("first", "随着时间的流逝")], "搭配选择流逝"),
    ("kenengjiudeiyizhiqiangxingxiangchu", [("first", "可能就得一直强行相处")],
     "多处 ng 歧义不截断可用切分"),
    ("jintiankaihui", [("first", "今天开会")], "开会句"),
    ("tamenlaileda", [("above", ("他们来了大", "他们来了打"))], "尾字单字"),
    ("zhaiquanma", [("first", "债券吗")], "句末语气词"),
    ("biaozhuya", [("first", "标注呀")], "句末语气词"),
    ("wuliji", [("first", "物理机"), ("above", ("物理机", "乌力吉"))], "术语与人名"),
    ("chejian", [("first", "车间"), ("above", ("车检", "车见"))], "整词与拼句"),
    ("huozai", [("first", "火灾"), ("above", ("火灾", "活在"))], "同音二字词"),
    ("zhongguorenminjiefangjun", [("first", "中国人民解放军")], "专名整词"),
]


def run_cases(cli, dict_path, config, cases, verbose, lm_flags=None):
    inputs = [c[0] for c in cases]
    cmd = [cli] + (lm_flags or []) + [dict_path, config] + inputs
    proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
    results = {}
    for line in proc.stdout.splitlines():
        inp, _, payload = line.partition(" => ")
        results[inp] = json.loads(payload)

    passed = failed = 0
    for inp, assertions, note in cases:
        cands = results[inp]["candidates"]
        texts = [c["text"] if c["consumed"] == len(inp) else "" for c in cands]
        for kind, arg in assertions:
            if kind == "first":
                ok = texts and texts[0] == arg
                desc = f"first == {arg}"
            elif kind == "above":
                a, b = arg
                ok = a in texts and b in texts and texts.index(a) < texts.index(b)
                desc = f"{a} above {b}"
            elif kind == "entry":
                word, key = arg
                ok = any(c["consumed"] == len(inp) and c["text"] == word and
                         c["segments"] == [{"key": key, "word": word}] for c in cands)
                desc = f"entry {word} ({key})"
            elif kind == "has":
                ok = arg in texts
                desc = f"has {arg}"
            else:
                raise ValueError(kind)
            status = "PASS" if ok else "FAIL"
            if ok:
                passed += 1
            else:
                failed += 1
            if verbose or not ok:
                top = " ".join(texts[:5])
                print(f"{status}  {inp:28s} {desc:24s} [{note}] top5: {top}")
    return passed, failed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="build/native/cli")
    ap.add_argument("--dict", default="data/naive_pinyin.dict.txt")
    ap.add_argument("--config", default="{}")
    ap.add_argument("--lm", default=None,
                    help="万象搭配模型路径")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()

    lm_flags = []
    if args.lm:
        lm_flags += ["--lm", args.lm]

    passed, failed = run_cases(args.cli, args.dict, args.config,
                               CASES + WANXIANG_CASES, args.verbose)
    if args.lm:
        lm_passed, lm_failed = run_cases(args.cli, args.dict, args.config,
                                         LM_CASES + WANXIANG_CASES, args.verbose, lm_flags)
        passed += lm_passed
        failed += lm_failed
    print("----")
    print(f"{'OK' if failed == 0 else 'FAILED'}: {passed} passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
