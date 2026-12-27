#pragma once

#include <algorithm>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace uno::deck_payload {

namespace fs = std::filesystem;

inline constexpr std::string_view kCore[] = {"UnoTheme.xml", "UnoTheme.png", "UnoTheme.xzp"};
inline constexpr std::string_view kAudio[] = {"Intro.xma", "Loop.xma"};

inline std::string FoldAscii(std::string_view raw) {
  std::string name(raw);
  for (char& ch : name)
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
  return name;
}

inline bool ValidSwfName(std::string_view name) {
  if (name.size() < 5 || name.size() > 120 || name.front() == '.' || name.front() == ' ') return false;
  if (!std::ranges::all_of(name, [](unsigned char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
               (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
               ch == ' ' || ch == '.';
      })) return false;
  const auto folded = FoldAscii(name);
  if (!folded.ends_with(".swf")) return false;
  auto stem = std::string_view(folded).substr(0, folded.find('.'));
  const auto last = stem.find_last_not_of(' ');
  if (last == std::string_view::npos) return false;
  stem = stem.substr(0, last + 1);
  return stem != "con" && stem != "prn" && stem != "aux" && stem != "nul" &&
         !(stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) &&
           stem.back() >= '0' && stem.back() <= '9');
}

inline std::optional<fs::path> FindFile(const fs::path& folder, std::string_view name) {
  const auto expected = FoldAscii(name);
  std::optional<fs::path> found;
  for (const auto& entry : fs::directory_iterator(folder)) {
    const auto native = entry.path().filename().u8string();
    const auto raw = std::string_view(reinterpret_cast<const char*>(native.data()), native.size());
    if (FoldAscii(raw) != expected) continue;
    if (found || !fs::is_regular_file(entry.symlink_status()))
      throw std::runtime_error("Invalid or ambiguous deck file: " + std::string(name));
    found = entry.path();
  }
  return found;
}

inline std::vector<std::pair<fs::path, fs::path>> FilesToStage(const fs::path& source,
                                                            std::string_view swf) {
  if (!ValidSwfName(swf)) throw std::runtime_error("Deck theme has an invalid SWF filename.");
  std::vector<std::pair<fs::path, fs::path>> result;
  const auto add = [&](std::string_view name, bool required) {
    if (auto input = FindFile(source, name)) {
      result.emplace_back(std::move(*input), fs::path(name));
    } else if (required) {
      throw std::runtime_error("Deck is missing its " + std::string(name) + " file.");
    }
  };
  for (const auto name : kCore) add(name, true);
  // Preserve the exact XML spelling, even if the archive spells Xenon differently.
  add(swf, true);
  for (const auto name : kAudio) add(name, false);
  return result;
}

}  // namespace uno::deck_payload
