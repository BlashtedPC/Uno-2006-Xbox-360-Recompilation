#pragma once
// Finds decks in DLC/Mods: archives and loose UnoTheme files, directly in the
// folder or in any folder below it (for example 584107F3/00000002/<archive>).
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <system_error>
#include <vector>
#include "uno_deck_payload.h"
#include "uno_stfs.h"
namespace uno::dlc_scan {
namespace fs = std::filesystem;
inline constexpr int kMaxDepth = 8;
inline constexpr std::size_t kMaxEntries = 20000;
struct Found {
  fs::path path;
  bool candidate = false;
  std::string problem;          // why it can't load
  std::u16string archive_name;  // name stored in the archive, may be empty
};
inline std::string Utf8(const fs::path& path) {
  const auto text = path.u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}
inline bool IsDeck(const fs::path& folder) {
  std::error_code ec;
  if (fs::symlink_status(folder, ec).type() != fs::file_type::directory || ec) return false;
  try {
    return std::ranges::all_of(deck_payload::kCore,
        [&](auto name) { return deck_payload::FindFile(folder, name).has_value(); });
  } catch (const std::exception&) { return false; }
}
// A name containing broken text would make the UTF-8 conversion throw.
inline std::u16string CleanName(std::u16string name) {
  for (std::size_t i = 0; i < name.size(); ++i) {
    const auto ch = name[i];
    if (ch < 0xD800 || ch > 0xDFFF) continue;
    if (ch < 0xDC00 && i + 1 < name.size() && name[i + 1] >= 0xDC00 && name[i + 1] <= 0xDFFF) { ++i; continue; }
    return {};
  }
  return name;
}
inline bool IsDeckPart(const fs::path& file) {
  const auto ext = deck_payload::FoldAscii(Utf8(file.extension()));
  return ext == ".xml" || ext == ".png" || ext == ".xzp" || ext == ".swf" || ext == ".xma";
}
inline std::string FileProblem(const fs::path& file, std::uint32_t title) {
  const auto ext = deck_payload::FoldAscii(Utf8(file.extension()));
  if (ext == ".zip" || ext == ".rar" || ext == ".7z") return "Extract this file first";
  std::ifstream in(file, std::ios::binary);
  std::array<std::uint8_t, 0x364> head{};
  if (in.read(reinterpret_cast<char*>(head.data()), head.size())) {
    const std::string_view magic(reinterpret_cast<const char*>(head.data()), 4);
    if (magic == "LIVE" || magic == "PIRS" || magic == "CON ") {
      if (uno_stfs::Be32(head.data() + 0x360) != title) return "Made for a different game";
      if (uno_stfs::Be32(head.data() + 0x344) == 0x000B0000) return "This is a title update, not a deck";
    }
  }
  return "Unsupported file";
}
// skip: folders that are scanned on their own.
inline std::vector<Found> Scan(const fs::path& root, std::uint32_t title,
                               const std::function<bool(const fs::path&)>& skip, std::string& error) {
  std::vector<Found> found;
  std::size_t entries = 0;
  const std::function<bool(const fs::path&, int)> walk = [&](const fs::path& dir, int depth) {
    std::vector<fs::path> files, folders;
    std::error_code ec;
    const fs::directory_iterator end;
    for (fs::directory_iterator it(dir, ec); !ec && it != end; it.increment(ec)) {
      if (++entries > kMaxEntries) { error = "DLC/Mods holds too many files. Some were not checked."; break; }
      std::error_code entry_error;
      const auto type = it->symlink_status(entry_error).type();
      if (entry_error) continue;
      if (type == fs::file_type::regular) files.push_back(it->path());
      else if (type == fs::file_type::directory && !skip(it->path())) folders.push_back(it->path());
    }
    if (ec && error.empty()) error = "Unable to read the DLC/Mods folders. " + ec.message();
    std::ranges::sort(files); std::ranges::sort(folders);
    const bool deck = IsDeck(dir);
    bool any = deck;
    if (deck) found.push_back({dir, true, {}, {}});
    bool loose = false;
    for (const auto& file : files) {
      const auto name = Utf8(file.filename());
      if (name.starts_with("dlc-selection.txt") || name.starts_with(".") ||
          deck_payload::FoldAscii(name) == "desktop.ini" || deck_payload::FoldAscii(name) == "thumbs.db") continue;
      if (IsDeckPart(file)) { loose = true; continue; }
      if (auto archive = uno_stfs::StfsReader::MarketplaceDisplayName(file, title)) {
        found.push_back({file, true, {}, CleanName(std::move(*archive))});
        any = true;
      } else if (depth == 0) {
        found.push_back({file, false, FileProblem(file, title), {}});
      }
    }
    if (loose && !deck) {
      std::string missing;
      for (const auto name : deck_payload::kCore) {
        bool present = false;
        try { present = deck_payload::FindFile(dir, name).has_value(); } catch (const std::exception&) {}
        if (!present) missing += (missing.empty() ? "" : ", ") + std::string(name);
      }
      found.push_back({dir, false, "Deck files are missing: " + missing, {}});
      any = true;  // the reason is already listed
    }
    for (const auto& folder : folders) {
      if (depth >= kMaxDepth) break;
      const bool useful = walk(folder, depth + 1);
      if (!useful && depth == 0) found.push_back({folder, false, "No UNO deck found in this folder", {}});
      any |= useful;
    }
    return any;
  };
  std::error_code ec;
  if (fs::is_directory(root, ec)) walk(root, 0);
  return found;
}
}  // namespace uno::dlc_scan
