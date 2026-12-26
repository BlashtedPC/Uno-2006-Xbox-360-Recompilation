#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <toml++/toml.hpp>
#ifdef _WIN32
#include <windows.h>
#else
#include "uno_linux_platform.h"
#endif

namespace uno {

using GuideSettingsValues = std::map<std::string, std::string>;
struct GuideProfileSnapshot {
  std::string text;
  bool exists = false;
  GuideSettingsValues values;
};

namespace guide_profile_detail {
namespace fs = std::filesystem;
constexpr size_t kMaxProfile = 1024 * 1024;

inline bool CanonicalProfile(const fs::path& path) {
  return path.is_absolute() && path.has_parent_path() && path == path.lexically_normal() &&
#ifdef _WIN32
         _wcsicmp(path.filename().c_str(), L"uno_2006.toml") == 0 &&
         !path.native().starts_with(L"\\\\?\\") && !path.native().starts_with(L"\\\\.\\");
#else
         path.filename() == "uno_2006.toml";
#endif
}

inline bool SafeKey(const std::string& key) {
  return !key.empty() && key.size() <= 100 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
  });
}

inline bool Scalar(const toml::node& n) {
  return n.is_string() || n.is_boolean() || n.is_integer() || n.is_floating_point();
}

inline std::string Literal(const toml::node& n) {
  std::ostringstream out;
  out << toml::toml_formatter{n, toml::format_flags::none};
  return out.str();
}

// A single normalized value, not a TOML fragment that can alter another setting.
inline std::optional<std::string> ValidatedLiteral(const std::string& value) {
  if (value.empty() || value.size() > 4096 || value.find_first_of("\r\n") != std::string::npos ||
      value.find('\0') != std::string::npos) return std::nullopt;
  const auto parsed = toml::parse("value = " + value);
  const auto* item = parsed.get("value");
  if (parsed.size() != 1 || !item || !Scalar(*item)) return std::nullopt;
  const auto& src = item->source();
  const auto columns = std::count_if(value.begin(), value.end(), [](unsigned char c) { return (c & 0xC0) != 0x80; });
  if (src.begin.line != 1 || src.end.line != 1 || src.begin.column != 9 ||
      src.end.column != 9 + columns) return std::nullopt;
  if (item->is_floating_point() && !std::isfinite(item->as_floating_point()->get())) return std::nullopt;
  return Literal(*item);
}

#ifdef _WIN32
struct Handle {
  HANDLE value = INVALID_HANDLE_VALUE;
  ~Handle() { Close(); }
  void Close() {
    if (value != INVALID_HANDLE_VALUE) { CloseHandle(value); value = INVALID_HANDLE_VALUE; }
  }
};
#endif

inline std::optional<GuideProfileSnapshot> Read(const fs::path& path) {
  if (!CanonicalProfile(path)) return std::nullopt;
  std::error_code ec;
  GuideProfileSnapshot snap;
  const auto st = fs::symlink_status(path, ec);
  if (st.type() == fs::file_type::not_found) return snap;
  if (ec || !fs::is_regular_file(st)) return std::nullopt;
  const auto size = fs::file_size(path, ec);
  if (ec || size > kMaxProfile) return std::nullopt;
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  snap.text.resize(static_cast<size_t>(size));
  in.read(snap.text.data(), static_cast<std::streamsize>(size));
  if (!in || in.peek() != std::char_traits<char>::eof()) return std::nullopt;
  snap.exists = true;
  const auto parsed = toml::parse(snap.text);
  for (const auto& [key, item] : parsed) {
    const std::string name(key.str());
    if (SafeKey(name) && Scalar(item)) snap.values.emplace(name, Literal(item));
  }
  return snap;
}

// toml++ source columns are UTF-8 code points; map carefully to byte offsets.
inline std::optional<size_t> ByteOffset(const std::string& text, toml::source_position pos) {
  if (!pos.line || !pos.column) return std::nullopt;
  size_t i = text.starts_with("\xEF\xBB\xBF") ? 3 : 0;
  for (uint32_t line = 1; line < pos.line; ++line) {
    i = text.find('\n', i);
    if (i == text.npos) return std::nullopt;
    ++i;
  }
  for (uint32_t col = 1; col < pos.column; ++col) {
    if (i >= text.size() || text[i] == '\n' || text[i] == '\r') return std::nullopt;
    ++i;
    while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) ++i;
  }
  return i;
}

inline std::optional<std::string> Candidate(const std::string& text, const GuideSettingsValues& changes) {
  const auto parsed = toml::parse(text);
  struct Edit { size_t start, end; std::string literal; };
  std::vector<Edit> edits;
  std::string prepend;
  const std::string eol = text.find("\r\n") == text.npos ? "\n" : "\r\n";
  for (const auto& [key, value] : changes) {
    if (!SafeKey(key)) return std::nullopt;
    auto normalized = ValidatedLiteral(value);
    if (!normalized) return std::nullopt;
    const auto* existing = parsed.get(key);
    if (!existing) {
      prepend += key + " = " + *normalized + eol;
      continue;
    }
    if (!Scalar(*existing)) return std::nullopt;
    if (Literal(*existing) == *normalized) continue;
    const auto& src = existing->source();
    if (src.begin.line != src.end.line) return std::nullopt;
    const auto begin = ByteOffset(text, src.begin), end = ByteOffset(text, src.end);
    if (!begin || !end || *end <= *begin || *end > text.size()) return std::nullopt;
    edits.push_back({*begin, *end, std::move(*normalized)});
  }
  std::sort(edits.begin(), edits.end(), [](const auto& a, const auto& b) { return a.start > b.start; });
  auto candidate = text;
  for (const auto& e : edits) candidate.replace(e.start, e.end - e.start, e.literal);
  candidate.insert(text.starts_with("\xEF\xBB\xBF") ? 3 : 0, prepend);
  if (candidate.size() > kMaxProfile) return std::nullopt;
  const auto verified = toml::parse(candidate);
  for (const auto& [key, value] : changes) {
    const auto* node = verified.get(key);
    if (!node || !Scalar(*node) || Literal(*node) != *ValidatedLiteral(value)) return std::nullopt;
  }
  return candidate;
}
}  // namespace guide_profile_detail

inline std::optional<GuideProfileSnapshot> ReadGuideProfile(const std::filesystem::path& config) {
  try { return guide_profile_detail::Read(config); } catch (...) { return std::nullopt; }
}

inline bool SaveGuideProfile(const std::filesystem::path& config,
                             const GuideProfileSnapshot& expected, const GuideSettingsValues& changes) {
  using namespace guide_profile_detail;
  try {
    if (!CanonicalProfile(config) || expected.text.size() > kMaxProfile) return false;
    auto candidate = Candidate(expected.text, changes);
    if (!candidate) return false;
    std::error_code ec;
    fs::create_directories(config.parent_path(), ec);
    if (ec) return false;
    const auto lock_name = config.parent_path() / "settings.lock";
    #ifdef _WIN32
    Handle lock{CreateFileW(lock_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (lock.value == INVALID_HANDLE_VALUE) return false;
    #else
    linux_platform::FileLock lock(lock_name);
    if (!lock.acquired) return false;
    #endif
    const auto actual = Read(config);
    if (!actual || actual->exists != expected.exists || actual->text != expected.text) return false;
    if (*candidate == expected.text) return true;
    #ifdef _WIN32
    static std::atomic<unsigned> serial{0};
    const auto temp = config.parent_path() / (L".uno-settings-" + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(serial++) + L".tmp");
    Handle fd{CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (fd.value == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(fd.value, candidate->data(), static_cast<DWORD>(candidate->size()), &written, nullptr) &&
                    written == candidate->size() && FlushFileBuffers(fd.value);
    fd.Close();
    if (ok && (expected.exists ? ReplaceFileW(config.c_str(), temp.c_str(), nullptr, 0, nullptr, nullptr)
                               : MoveFileExW(temp.c_str(), config.c_str(), MOVEFILE_WRITE_THROUGH))) return true;
    DeleteFileW(temp.c_str());
    return false;
    #else
    return linux_platform::ReplaceFile(config, *candidate);
    #endif
  } catch (...) {
    return false;
  }
}
}  // namespace uno
