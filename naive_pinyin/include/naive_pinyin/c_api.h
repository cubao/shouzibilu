// naive_pinyin C API - wasm / JS 边界
//
// Distributed under the GPL-3.0; see LICENSE.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// 内置双拼键位提示（名称、显示名、声母和韵母）。静态 JSON，无需释放。
const char* np_shuangpin_schemes(void);

// 从 JSON 配置创建引擎实例。失败返回 NULL。
void* np_create(const char* config_json);

// 加载词典缓冲区。成功返回 1，失败返回 0。
int np_load_dict(void* ctx, const char* buf, int len);

// 加载 bigram 语言模型增量表（MSNG v1 格式）。成功返回 1；失败返回 0，
// 引擎保持无语言模型的 unigram 解码（行为与未加载一致）。
int np_load_lm(void* ctx, const char* buf, int len);

// 加载 trigram 表（可选，对 n-best 整句重排）。成功返回 1，失败返回 0。
int np_load_trigram(void* ctx, const char* buf, int len);

// 查询候选。返回 JSON 字符串指针（引擎内部静态缓冲区，
// 下次调用即失效，调用方需立即拷贝）。ctx 非法时返回 NULL。
const char* np_query(void* ctx, const char* input);

// 音节边界（组词光标站位）。返回 JSON 形如
// {"input":"wodedkdp","boundaries":[0,2,4,6,8]}，
// 静态缓冲区，下次调用即失效。
const char* np_segment(void* ctx, const char* input);

// 提交一个候选的分段（动态调频）。segments_json 形如
// [{"key":"ni hao","word":"你好"}, ...]。
void np_commit(void* ctx, const char* segments_json);

// 学习自造词：key 为空格分隔音节（如 "tang zhi xiong"）。
void np_learn_word(void* ctx, const char* key, const char* word);

// 导出用户叠加层 JSON（[{"pinyin":"...","word":"...","count":n}]），
// 供 localStorage 持久化/导出。返回静态缓冲区，下次调用即失效。
const char* np_dump_user(void* ctx);

// Vim 编辑器（链接 editor/*.cc）。一个视图一个 editor，每步只借用当下的
// np_create 引擎。请求为 JSON {key?, text?, start?, end?, options?}，
// start/end 使用 DOM UTF-16 下标；返回状态 JSON（修改时含 text），
// 由 editor 持有，下一步或 destroy 后失效。错误返回 NULL。
void* np_editor_create(void);
const char* np_editor_step(void* editor, void* ctx, const char* request);
void np_editor_destroy(void* editor);

// 销毁引擎实例。
void np_destroy(void* ctx);

#ifdef __cplusplus
}  // extern "C"
#endif
