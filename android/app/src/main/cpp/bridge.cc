// SPDX-License-Identifier: GPL-3.0-only
#include <android/asset_manager_jni.h>
#include <jni.h>
#include <naive_pinyin/c_api.h>

#include <algorithm>
#include <memory>
#include <stdexcept>

#include "editor.h"
#include "mobile_engine.h"

namespace {
using Asset = std::unique_ptr<AAsset, decltype(&AAsset_close)>;

Asset Open(AAssetManager* manager, const char* name) {
  return Asset(AAssetManager_open(manager, name, AASSET_MODE_BUFFER), AAsset_close);
}

std::string_view Bytes(const Asset& asset) {
  if (!asset) return {};
  const auto* start = static_cast<const char*>(AAsset_getBuffer(asset.get()));
  return start ? std::string_view(start, AAsset_getLength(asset.get())) : std::string_view();
}

// Scheme identifiers, punctuation styles and the keyboard's logical keys are
// all in the BMP. Candidate text can contain supplementary characters, which
// must not be passed to NewStringUTF (JNI modified UTF-8).
std::string Key(JNIEnv* env, jstring value) {
  const char* str = env->GetStringUTFChars(value, nullptr);
  if (!str) throw std::runtime_error("Missing key");
  std::string out(str);
  env->ReleaseStringUTFChars(value, str);
  return out;
}

jstring String(JNIEnv* env, szvim::View value) {
  if (value.empty()) return env->NewStringUTF("");
  std::vector<jchar> utf16;
  for (auto c : value) {
    if (c > 0xffff) {
      c -= 0x10000;
      utf16.push_back(0xd800 + (c >> 10));
      c = 0xdc00 + (c & 0x3ff);
    }
    utf16.push_back(c);
  }
  return env->NewString(utf16.data(), static_cast<jsize>(utf16.size()));
}

struct Session {
  Asset dictionary;
  szime::MobileEngine engine;
  szvim::Editor editor;
  bool has_model = false;

  Session(AAssetManager* assets, const std::string& scheme)
      : dictionary(Open(assets, "naive_pinyin.dict.txt")), engine(Bytes(dictionary), scheme) {
    auto grammar = Open(assets, "wanxiang.gram.bin");
    auto bytes = Bytes(grammar);
    if (!bytes.empty()) has_model = engine.LoadLm(bytes.data(), bytes.size());
    Reset("zh");
  }

  void Reset(const std::string& style) {
    editor = szvim::Editor{};
    szvim::Options options;
    options.vim = false;
    options.learn = false;
    options.step_visible_syllables = true;
    options.mappings.clear();
    options.punct = style;
    options.paging = "[]";
    editor.Configure(std::move(options));
  }

  jobjectArray Step(JNIEnv* env, const std::string& key) {
    const auto before = editor.text().size();
    editor.Key(key, engine);
    const auto& c = editor.composition();
    const size_t first = c.page * c.page_size;
    const size_t count = std::min(c.page_size, c.candidates.size() - first);
    // [newly committed text, displayed preedit, page, page count, ...candidates].
    auto result = env->NewObjectArray(4 + count, env->FindClass("java/lang/String"), nullptr);
    if (!result) return nullptr;
    auto put = [&](size_t i, szvim::View text) {
      jstring value = String(env, text);
      env->SetObjectArrayElement(result, i, value);
      env->DeleteLocalRef(value);
    };
    put(0, szvim::View(editor.text()).substr(before));
    std::string display;
    for (size_t i = 0; i < c.raw.size(); ++i) {
      if (i && c.raw[i] != '\'' && c.raw[i - 1] != '\'' &&
          std::binary_search(c.split.path.begin(), c.split.path.end(), static_cast<int>(i)))
        display += ' ';
      if (i == c.caret) display += '|';
      display += c.raw[i];
    }
    put(1, szvim::Decode(display));
    put(2, szvim::Decode(std::to_string(c.page + 1)));
    put(3, szvim::Decode(std::to_string(c.pages())));
    for (size_t i = 0; i < count; ++i)
      put(i + 4, szvim::Decode(c.candidates[first + i].text));

    // The host owns the document. Keep the last character for sentence-start
    // scoring, never copy the host's surrounding text into the editor.
    if (c.raw.empty() && editor.text().size() > 1)
      editor.Sync(szvim::Text(1, editor.text().back()), 1, 1);
    return result;
  }
};

Session* Get(jlong handle) { return reinterpret_cast<Session*>(handle); }

void Failure(JNIEnv* env) {
  if (!env->ExceptionCheck())
    env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), "IME engine unavailable");
}
}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_cubao_shouzibilu_NativeIme_schemes(JNIEnv* env, jclass) {
  try {
    return String(env, szvim::Decode(np_shuangpin_schemes()));
  } catch (...) {
    Failure(env);
    return nullptr;
  }
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_cubao_shouzibilu_NativeIme_create(JNIEnv* env, jclass, jobject assets, jstring scheme) {
  try {
    auto* manager = AAssetManager_fromJava(env, assets);
    if (manager) return reinterpret_cast<jlong>(new Session(manager, Key(env, scheme)));
  } catch (...) {
    Failure(env);
  }
  return 0;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cubao_shouzibilu_NativeIme_hasModel(JNIEnv*, jclass, jlong handle) {
  return handle && Get(handle)->has_model;
}

extern "C" JNIEXPORT void JNICALL
Java_com_cubao_shouzibilu_NativeIme_reset(JNIEnv* env, jclass, jlong handle, jstring style) {
  try {
    if (handle) Get(handle)->Reset(Key(env, style));
  } catch (...) {
    Failure(env);
  }
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_cubao_shouzibilu_NativeIme_step(JNIEnv* env, jclass, jlong handle, jstring key) {
  try {
    if (handle) return Get(handle)->Step(env, Key(env, key));
  } catch (...) {
    Failure(env);
  }
  return nullptr;
}

extern "C" JNIEXPORT void JNICALL
Java_com_cubao_shouzibilu_NativeIme_destroy(JNIEnv*, jclass, jlong handle) {
  delete Get(handle);
}
