#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace uno {
enum class GamerpicMigration { kAlreadyDone, kMigrated, kFresh, kDeferred };
inline GamerpicMigration MigrateGamerpicDefault160r2(const std::filesystem::path& profile_dir) {
  if (profile_dir.empty()) return GamerpicMigration::kDeferred;
  namespace fs = std::filesystem;
  constexpr size_t kAvatarOffset = 0x271;
  std::error_code ec;
  const auto marker = profile_dir / "UnoGamerpicDefault160r2";
  if (fs::is_regular_file(marker, ec)) {
    // A genuinely fresh native profile still gets the Gamerpic default even if
    // it has opened UNO before without creating a native settings file.
    ec.clear();
    const bool native_present = fs::exists(profile_dir / "63E83FFF", ec);
    return ec ? GamerpicMigration::kDeferred
              : native_present ? GamerpicMigration::kAlreadyDone : GamerpicMigration::kFresh;
  }
  ec.clear();
  const auto profile = profile_dir / "63E83FFF";
  const bool has_profile = fs::exists(profile, ec);
  if (ec) return GamerpicMigration::kDeferred;
  if (has_profile) {
    std::array<char, 628> bytes{};
    std::ifstream in(profile, std::ios::binary);
    if (!in.read(bytes.data(), bytes.size()) || in.peek() != std::char_traits<char>::eof() ||
        (bytes[kAvatarOffset] != 0 && bytes[kAvatarOffset] != 1)) return GamerpicMigration::kDeferred;
    in.close();
    if (bytes[kAvatarOffset]) {
      bytes[kAvatarOffset] = 0;
      auto temporary = profile;
      temporary += ".uno160androidr2.tmp";
      std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
      out.write(bytes.data(), bytes.size());
      out.close();
      if (!out) return GamerpicMigration::kDeferred;
      fs::rename(temporary, profile, ec);
      if (ec) return GamerpicMigration::kDeferred;
    }
  }
  fs::create_directories(profile_dir, ec);
  if (ec) return GamerpicMigration::kDeferred;
  auto marker_tmp = marker;
  marker_tmp += ".tmp";
  std::ofstream done(marker_tmp, std::ios::binary | std::ios::trunc);
  done << "1\n";
  done.close();
  if (!done) return GamerpicMigration::kDeferred;
  fs::rename(marker_tmp, marker, ec);
  if (ec) return GamerpicMigration::kDeferred;
  return has_profile ? GamerpicMigration::kMigrated : GamerpicMigration::kFresh;
}
}  // namespace uno