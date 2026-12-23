#include "dict_file.h"

#include <filesystem>
#include <fstream>
#include <chrono>
#include <system_error>

#include <mio/mmap.hpp>

namespace naive_pinyin {
namespace {

constexpr size_t kFingerprintOffset = 8 + 5 * sizeof(uint32_t);

uint64_t Fingerprint(const char* data, size_t size) {
  // FNV-1a is sufficient here because the fingerprint only invalidates a
  // local cache. It is deliberately not used as a security primitive.
  uint64_t hash = 1469598103934665603ULL;
  for (size_t i = 0; i < size; ++i) {
    hash ^= static_cast<unsigned char>(data[i]);
    hash *= 1099511628211ULL;
  }
  return hash;
}

uint64_t ReadU64(const char* data) {
  const auto* p = reinterpret_cast<const unsigned char*>(data);
  uint64_t value = 0;
  for (int i = 0; i < 8; ++i) value |= static_cast<uint64_t>(p[i]) << (i * 8);
  return value;
}

bool WriteCache(const std::string& path, const std::string& data) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path target(path);
  if (!target.parent_path().empty()) fs::create_directories(target.parent_path(), ec);
  if (ec) return false;
  fs::path temporary = target;
  const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
  temporary += ".tmp." + std::to_string(static_cast<unsigned long long>(nonce));
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out) {
      out.close();
      fs::remove(temporary, ec);
      return false;
    }
    out.close();
  }
  fs::rename(temporary, target, ec);
  if (ec) fs::remove(temporary, ec);
  return !ec;
}

}  // namespace

bool LoadDictFile(Dict* dict, const std::string& source_path,
                  const std::string& cache_path, std::string* error) {
  if (!dict || source_path.empty()) {
    if (error) *error = "dictionary path is empty";
    return false;
  }

  mio::mmap_source source;
  std::error_code ec;
  source.map(source_path, ec);
  if (ec || !source.is_open() || source.size() == 0) {
    if (error) *error = "cannot map dictionary: " + source_path;
    return false;
  }
  const uint64_t fingerprint = Fingerprint(source.data(), source.size());

  if (!cache_path.empty()) {
    mio::mmap_source cache;
    std::error_code cache_error;
    cache.map(cache_path, cache_error);
    if (!cache_error && cache.size() >= kFingerprintOffset + sizeof(uint64_t) &&
        ReadU64(cache.data() + kFingerprintOffset) == fingerprint &&
        dict->LoadBinary(cache.data(), cache.size())) {
      return true;
    }
  }

  Dict parsed;
  if (!parsed.Load(source.data(), source.size())) {
    if (error) *error = "dictionary has no valid entries: " + source_path;
    return false;
  }
  if (!cache_path.empty()) {
    const std::string binary = parsed.SerializeBinary(fingerprint);
    // A failed cache write must not make a valid user dictionary unusable.
    (void)WriteCache(cache_path, binary);
    if (!dict->LoadBinary(binary.data(), binary.size())) {
      if (error) *error = "cannot load compiled dictionary cache";
      return false;
    }
  } else {
    // Parsing already validated the complete source. Loading it into the
    // destination keeps the historical append semantics for overlays.
    if (!dict->Load(source.data(), source.size())) {
      if (error) *error = "cannot load dictionary: " + source_path;
      return false;
    }
  }
  return true;
}

}  // namespace naive_pinyin
