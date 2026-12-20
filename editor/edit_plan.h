// GPL-3.0. A draft is shared by the selection, line and document views.
// All positions here count Unicode scalars. Only offset() and index() convert to/from UTF-16.
#pragma once

#include <algorithm>
#include <cstdint>
#include <numeric>

#include "editor.h"

namespace szvim {
struct Patch {
  Range original;
  Range edited;
};

class EditPlan {
 public:
  explicit EditPlan(View input) {
    size_t units = 0;
    for (size_t i = 0; i < input.size(); ++i) {
      offsets_.push_back(units);
      char32_t c = input[i];
      units += 1 + (c > 0xffff);
      if (c == '\r' || c == '\n' || c == 0x2028 || c == 0x2029) {
        bool pair = c == '\r' && i + 1 < input.size() && input[i + 1] == '\n';
        if (newline_.empty()) newline_ = input.substr(i, 1 + pair);
        i += pair;
        units += pair;
        c = '\n';
      }
      original_ += c;
    }
    offsets_.push_back(units);
    if (newline_.empty()) newline_ = U"\n";
    text_ = original_;
    origin_.resize(text_.size());
    std::iota(origin_.begin(), origin_.end(), size_t{0});
  }

  const Text& text() const { return text_; }
  bool dirty() const { return text_ != original_; }
  size_t offset(size_t index) const { return offsets_.at(index); }
  // Reject a host selection bisecting a surrogate pair or CRLF.
  std::optional<size_t> index(size_t units) const {
    auto it = std::lower_bound(offsets_.begin(), offsets_.end(), units);
    if (it == offsets_.end() || *it != units) return {};
    return it - offsets_.begin();
  }
  Range line(size_t cursor) const {
    auto start = cursor ? text_.rfind('\n', cursor - 1) + 1 : 0;
    return {start, std::min(text_.size(), text_.find('\n', cursor))};
  }

  // The editor supplies the actual splices. Keep an original index for every
  // surviving character, even when a run consists of identical, differently
  // formatted letters. A text-only diff would slide an insert to the run's end.
  void Replace(Range r, View value) {
    if (View(text_).substr(r.start, r.end - r.start) == value) return;
    origin_.erase(origin_.begin() + r.start, origin_.begin() + r.end);
    origin_.insert(origin_.begin() + r.start, value.size(), View::npos);
    text_.replace(r.start, r.end - r.start, value);
    // Undo can restore a formerly deleted run. Recover its anchors so a
    // subsequent insertion into e.g. "哈哈哈" still has an exact location.
    if (text_ == original_) {
      std::iota(origin_.begin(), origin_.end(), size_t{0});
    } else if (!value.empty()) {
      auto next = r.start + value.size();
      if (r.start && origin_[r.start - 1] == View::npos) return;
      size_t left = r.start ? origin_[r.start - 1] + 1 : 0;
      size_t right = next == origin_.size() ? original_.size() : origin_[next];
      if (right == left + value.size() && View(original_).substr(left, value.size()) == value)
        std::iota(origin_.begin() + r.start, origin_.begin() + next, left);
    }
  }

  Text replacement(Range r) const {
    Text out;
    for (size_t i = r.start; i < r.end; ++i) {
      if (text_[i] == '\n') out += newline_;
      else out += text_[i];
    }
    return out;
  }

  std::vector<Patch> patches() const {
    std::vector<Patch> result;
    if (!dirty()) return result;
    size_t old = 0, now = 0;
    for (size_t i = 0; i <= origin_.size(); ++i) {
      auto j = i == origin_.size() ? original_.size() : origin_[i];
      if (j == View::npos) continue;
      if (old != j || now != i) Diff({old, j}, {now, i}, result);
      old = j + 1;
      now = i + 1;
    }
    return result;
  }

 private:
  // Only inspect gaps between known survivors. An undo, a paste or an indent
  // can put unchanged runs back in a gap. Keep those runs out of the write.
  void Diff(Range a, Range b, std::vector<Patch>& out) const {
    while (a.start < a.end && b.start < b.end && original_[a.start] == text_[b.start]) {
      ++a.start;
      ++b.start;
    }
    while (a.start < a.end && b.start < b.end && original_[a.end - 1] == text_[b.end - 1]) {
      --a.end;
      --b.end;
    }
    auto n = a.end - a.start, m = b.end - b.start;
    if (!n || !m) {
      if (n || m) out.push_back({a, b});
      return;
    }
    auto left = View(original_).substr(a.start, n);
    auto right = View(text_).substr(b.start, m);
    auto rows = std::count(left.begin(), left.end(), '\n');
    if (rows && rows == std::count(right.begin(), right.end(), '\n')) {
      // Multi-line indentation is one editor splice but one change per line.
      size_t i = 0, j = 0;
      for (;;) {
        auto x = std::min(n, left.find('\n', i)), y = std::min(m, right.find('\n', j));
        Diff({a.start + i, a.start + x}, {b.start + j, b.start + y}, out);
        if (x == n) return;
        i = x + 1;
        j = y + 1;
      }
    }
    // Bound work on the input method's main thread. A large contiguous
    // replacement stays a single splice instead of allocating a huge matrix.
    if (n > 256 * 1024 / m) {
      out.push_back({a, b});
      return;
    }
    std::vector<uint16_t> lengths((n + 1) * (m + 1));
    auto at = [&](size_t i, size_t j) -> uint16_t& { return lengths[i * (m + 1) + j]; };
    for (size_t i = n; i--;) {
      for (size_t j = m; j--;) {
        at(i, j) =
            left[i] == right[j] ? 1 + at(i + 1, j + 1) : std::max(at(i + 1, j), at(i, j + 1));
      }
    }
    size_t i = 0, j = 0;
    while (i < n || j < m) {
      if (i < n && j < m && left[i] == right[j]) {
        ++i;
        ++j;
        continue;
      }
      auto x = i, y = j;
      while ((i < n || j < m) && (i == n || j == m || left[i] != right[j])) {
        if (j == m || (i < n && at(i + 1, j) >= at(i, j + 1))) ++i;
        else ++j;
      }
      out.push_back({{a.start + x, a.start + i}, {b.start + y, b.start + j}});
    }
  }

  Text original_, text_, newline_;
  std::vector<size_t> offsets_, origin_;
};
}  // namespace szvim
