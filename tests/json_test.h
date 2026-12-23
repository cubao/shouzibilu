#pragma once

#include <istream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <yyjson.h>

namespace test_json {

class Json {
  using Doc = std::shared_ptr<yyjson_doc>;

 public:
  class Iterator {
   public:
    using difference_type = std::ptrdiff_t;
    using value_type = Json;
    using iterator_category = std::forward_iterator_tag;

    Json operator*() const { return Json(doc_, yyjson_arr_get(array_, index_)); }
    Iterator& operator++() {
      ++index_;
      return *this;
    }
    bool operator==(const Iterator& other) const {
      return array_ == other.array_ && index_ == other.index_;
    }
    bool operator!=(const Iterator& other) const { return !(*this == other); }

   private:
    friend class Json;
    Iterator(Doc doc, const yyjson_val* array, size_t index)
        : doc_(std::move(doc)), array_(array), index_(index) {}
    Doc doc_;
    const yyjson_val* array_;
    size_t index_;
  };

  static Json Parse(std::string_view text) {
    yyjson_doc* raw = yyjson_read(text.data(), text.size(), 0);
    if (!raw) throw std::runtime_error("invalid JSON in test");
    Doc doc(raw, yyjson_doc_free);
    return Json(std::move(doc), yyjson_doc_get_root(raw));
  }

  static Json Parse(std::istream& stream) {
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    return Parse(text);
  }

  Json() = default;

  Json operator[](std::string_view key) const {
    return Json(doc_, value_ && yyjson_is_obj(value_)
                          ? yyjson_obj_getn(value_, key.data(), key.size())
                          : nullptr);
  }
  Json operator[](size_t index) const {
    return Json(doc_, value_ && yyjson_is_arr(value_) ? yyjson_arr_get(value_, index) : nullptr);
  }
  Json at(std::string_view key) const {
    Json result = (*this)[key];
    if (!result.value_) throw std::out_of_range("missing JSON key");
    return result;
  }
  Json at(size_t index) const {
    Json result = (*this)[index];
    if (!result.value_) throw std::out_of_range("missing JSON index");
    return result;
  }
  Json back() const {
    if (!value_ || !yyjson_is_arr(value_) || yyjson_arr_size(value_) == 0)
      throw std::out_of_range("empty JSON array");
    return (*this)[yyjson_arr_size(value_) - 1];
  }

  bool contains(std::string_view key) const { return static_cast<bool>((*this)[key]); }
  explicit operator bool() const { return value_ != nullptr; }
  size_t size() const {
    if (!value_) return 0;
    if (yyjson_is_arr(value_)) return yyjson_arr_size(value_);
    if (yyjson_is_obj(value_)) return yyjson_obj_size(value_);
    if (yyjson_is_str(value_)) return yyjson_get_len(value_);
    return 0;
  }
  bool empty() const { return size() == 0; }

  Iterator begin() const { return Iterator(doc_, value_, 0); }
  Iterator end() const { return Iterator(doc_, value_, size()); }

  template <typename T>
  T get() const {
    if constexpr (std::is_same_v<T, std::string>) {
      if (!value_ || !yyjson_is_str(value_)) throw std::runtime_error("JSON value is not a string");
      return yyjson_get_str(value_);
    } else if constexpr (std::is_same_v<T, bool>) {
      if (!value_ || !yyjson_is_bool(value_)) throw std::runtime_error("JSON value is not a bool");
      return yyjson_get_bool(value_);
    } else if constexpr (std::is_same_v<T, int>) {
      if (!value_ || !yyjson_is_num(value_)) throw std::runtime_error("JSON value is not a number");
      return yyjson_get_int(value_);
    } else if constexpr (std::is_same_v<T, size_t>) {
      if (!value_ || !yyjson_is_num(value_)) throw std::runtime_error("JSON value is not a number");
      return static_cast<size_t>(yyjson_get_num(value_));
    } else if constexpr (std::is_same_v<T, double>) {
      if (!value_ || !yyjson_is_num(value_)) throw std::runtime_error("JSON value is not a number");
      return yyjson_get_num(value_);
    } else if constexpr (std::is_same_v<T, std::vector<int>>) {
      if (!value_ || !yyjson_is_arr(value_)) throw std::runtime_error("JSON value is not an array");
      std::vector<int> result;
      for (const auto item : *this) result.push_back(item.template get<int>());
      return result;
    } else {
      static_assert(!sizeof(T), "unsupported test JSON conversion");
    }
  }

  friend bool operator==(const Json& lhs, const Json& rhs) {
    return yyjson_equals(lhs.value_, rhs.value_);
  }
  friend bool operator!=(const Json& lhs, const Json& rhs) { return !(lhs == rhs); }
  friend bool operator==(const Json& lhs, std::string_view rhs) {
    return yyjson_equals_strn(lhs.value_, rhs.data(), rhs.size());
  }
  friend bool operator==(std::string_view lhs, const Json& rhs) { return rhs == lhs; }
  friend bool operator!=(const Json& lhs, std::string_view rhs) { return !(lhs == rhs); }
  friend bool operator!=(std::string_view lhs, const Json& rhs) { return !(lhs == rhs); }
  friend bool operator==(const Json& lhs, const char* rhs) {
    return lhs == std::string_view(rhs ? rhs : "");
  }
  friend bool operator==(const char* lhs, const Json& rhs) { return rhs == lhs; }
  friend bool operator!=(const Json& lhs, const char* rhs) { return !(lhs == rhs); }
  friend bool operator!=(const char* lhs, const Json& rhs) { return !(lhs == rhs); }
  friend bool operator==(const Json& lhs, int rhs) {
    return lhs.value_ && yyjson_is_num(lhs.value_) && yyjson_get_num(lhs.value_) == rhs;
  }
  friend bool operator==(int lhs, const Json& rhs) { return rhs == lhs; }
  friend bool operator!=(const Json& lhs, int rhs) { return !(lhs == rhs); }
  friend bool operator!=(int lhs, const Json& rhs) { return !(lhs == rhs); }

 private:
  Json(Doc doc, const yyjson_val* value) : doc_(std::move(doc)), value_(value) {}
  Doc doc_;
  const yyjson_val* value_ = nullptr;
};

}  // namespace test_json
