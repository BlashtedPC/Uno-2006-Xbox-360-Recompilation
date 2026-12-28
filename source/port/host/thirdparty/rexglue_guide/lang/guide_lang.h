// RexLiveless Guide translations. Self-contained: copy this folder into another recomp, call
// SetLanguage() before the fonts are built, pass on-screen strings through Tr(), and add rows to
// guide_lang.tsv for that game's own strings (then run make_table.py). See README.md.
#pragma once

#include <array>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace guide_lang {

enum Language { kEnglish = 0, kJapanese, kGerman, kFrench, kSpanish, kItalian, kKorean, kPortuguese };
inline constexpr std::array<std::string_view, 8> kCodes{"en", "ja", "de", "fr", "es", "it", "ko", "pt"};

struct Row { const char* text[8]; };
inline constexpr Row kRows[] = {
#include "guide_lang_table.inc"
};

inline Language& Current() {
  static Language language = kEnglish;
  return language;
}

// "ja", "de", ... Anything unsupported is English. Set once at startup.
inline void SetLanguage(std::string_view code) {
  Current() = kEnglish;
  for (size_t i = 0; i < kCodes.size(); ++i)
    if (code == kCodes[i]) Current() = Language(i);
}

namespace detail {

// The next hole at or after `from`: "{}" takes anything, "{#}" only a number.
inline size_t NextHole(std::string_view text, size_t from, size_t& length) {
  for (size_t at = text.find('{', from); at != std::string_view::npos; at = text.find('{', at + 1)) {
    if (text.substr(at, 2) == "{}") return length = 2, at;
    if (text.substr(at, 3) == "{#}") return length = 3, at;
  }
  return std::string_view::npos;
}

struct Table {
  std::unordered_map<std::string_view, const Row*> exact;
  std::vector<const Row*> patterns;  // rows with holes, longest first
  Table() {
    for (const Row& row : kRows) {
      const std::string_view key = row.text[0];
      size_t length = 0;
      if (NextHole(key, 0, length) == std::string_view::npos) {
        exact.emplace(key, &row);
        continue;
      }
      size_t at = 0;
      while (at < patterns.size() && std::string_view(patterns[at]->text[0]).size() >= key.size()) ++at;
      patterns.insert(patterns.begin() + at, &row);
    }
  }
};

inline const Table& Rows() {
  static const Table table;
  return table;
}

inline bool Match(std::string_view key, std::string_view text, std::vector<std::string_view>& found) {
  found.clear();
  size_t length = 0;
  size_t hole = NextHole(key, 0, length);
  if (text.size() < hole || text.substr(0, hole) != key.substr(0, hole)) return false;
  text.remove_prefix(hole);
  key.remove_prefix(hole);
  for (;;) {
    const bool number = length == 3;
    key.remove_prefix(length);
    hole = NextHole(key, 0, length);
    const std::string_view literal = key.substr(0, hole);
    size_t end;
    if (hole == std::string_view::npos) {
      if (text.size() < literal.size() + 1 || text.substr(text.size() - literal.size()) != literal) return false;
      end = text.size() - literal.size();
    } else {
      if (literal.empty()) return false;
      end = text.find(literal, 1);
      if (end == std::string_view::npos) return false;
    }
    const std::string_view part = text.substr(0, end);
    if (number && part.find_first_not_of("0123456789") != std::string_view::npos) return false;
    found.push_back(part);
    if (hole == std::string_view::npos) return true;
    text.remove_prefix(end + literal.size());
    key.remove_prefix(hole);
  }
}

}  // namespace detail

// The translation of an on-screen string, or the string itself when there is none. The result stays
// valid long enough to draw it.
inline std::string_view Tr(std::string_view text) {
  const Language language = Current();
  if (language == kEnglish || text.empty()) return text;
  const auto& table = detail::Rows();
  if (const auto it = table.exact.find(text); it != table.exact.end()) return it->second->text[language];
  static std::mutex mutex;
  static std::unordered_map<std::string, std::string> filled;
  std::lock_guard lock(mutex);
  if (const auto it = filled.find(std::string(text)); it != filled.end()) return it->second;
  std::vector<std::string_view> found;
  for (const Row* row : table.patterns) {
    if (!detail::Match(row->text[0], text, found)) continue;
    std::string_view form = row->text[language];
    std::string result;
    for (const std::string_view part : found) {
      size_t length = 0;
      const size_t hole = detail::NextHole(form, 0, length);
      if (hole == std::string_view::npos) break;
      result.append(form.substr(0, hole));
      const auto inner = table.exact.find(part);
      result.append(inner == table.exact.end() ? part : std::string_view(inner->second->text[language]));
      form.remove_prefix(hole + length);
    }
    result.append(form);
    if (filled.size() > 4096) filled.clear();
    return filled.emplace(std::string(text), std::move(result)).first->second;
  }
  return text;
}

// Tr for the printf-style calls that need a terminated string.
inline std::string Trs(std::string_view text) { return std::string(Tr(text)); }

}  // namespace guide_lang
