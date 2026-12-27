#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <toml++/toml.hpp>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace uno {

// Deliberate allowlist: do not call the SDK's general config loader while the
// game is running. Device, render, audio, and capture state is not rebuilt here.
struct LiveSettingsUpdate {
  std::optional<bool> show_cosmetics;
  std::optional<bool> show_other_avatars;
  std::optional<bool> show_fps;
#if defined(UNO_ANDROID_PORT)
  std::optional<std::string> card_controls;
#endif
};

class LiveSettingsFile {
 public:
  using Clock = std::chrono::steady_clock;

  explicit LiveSettingsFile(std::filesystem::path path) : path_(std::move(path)) {}

  // Call on the game's UI thread. A short stability check makes a temporary
  // truncation or failed write leave the last good setting in place.
  std::optional<LiveSettingsUpdate> Poll(Clock::time_point now) {
    if (path_.empty() || now < next_poll_) return std::nullopt;
    next_poll_ = now + std::chrono::milliseconds(400);
    auto current = ReadSnapshot();
    if (!current) {
      candidate_.reset();
      return std::nullopt;
    }
    if (!candidate_ || *candidate_ != *current) {
      candidate_ = std::move(current);
      return std::nullopt;
    }
    if (examined_ && *examined_ == *current) return std::nullopt;
    examined_ = std::move(current);
    try {
      const auto config = toml::parse(*examined_);
      const auto changed = [&config](std::string_view key, std::optional<bool>& prior) {
        const auto* view = config.get(key);
        const auto enabled = view ? view->value_exact<bool>() : std::nullopt;
        if (!enabled || (prior && *prior == *enabled)) return std::optional<bool>{};
        prior = enabled;
        return enabled;
      };
      LiveSettingsUpdate update{
          changed("uno_show_cosmetics", last_saved_.show_cosmetics),
          changed("uno_show_other_avatars", last_saved_.show_other_avatars),
          changed("uno_show_fps", last_saved_.show_fps),
#if defined(UNO_ANDROID_PORT)
          std::nullopt,
#endif
      };
#if defined(UNO_ANDROID_PORT)
      if (const auto* entry = config.get("uno_touch_card_controls")) {
        const auto control = entry->value_exact<std::string>();
        if (control && (*control == "touch" || *control == "slide") &&
            control != last_saved_.card_controls) {
          update.card_controls = control;
          last_saved_.card_controls = control;
        }
      }
#endif
      if (!update.show_cosmetics && !update.show_other_avatars && !update.show_fps
#if defined(UNO_ANDROID_PORT)
          && !update.card_controls
#endif
      )
        return std::nullopt;
      return update;
    } catch (const toml::parse_error&) {
      return std::nullopt;
    }
  }

 private:
  std::optional<std::string> ReadSnapshot() const {
    constexpr uintmax_t kFileLimit = 64 * 1024;
#if defined(_WIN32)
    // The settings editors publish a temporary file by rename/replace. Allow
    // them to replace the name even during this brief read of the old snapshot.
    struct ScopedFile {
      HANDLE handle;
      ~ScopedFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    } file{CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    LARGE_INTEGER size{};
    if (file.handle == INVALID_HANDLE_VALUE || !GetFileSizeEx(file.handle, &size) ||
        size.QuadPart <= 0 || static_cast<uintmax_t>(size.QuadPart) > kFileLimit) return std::nullopt;
    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD count = 0;
    if (!ReadFile(file.handle, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) ||
        count != bytes.size()) return std::nullopt;
    char extra;
    if (!ReadFile(file.handle, &extra, 1, &count, nullptr) || count) return std::nullopt;
    return bytes;
#else
    std::error_code error;
    const auto size = std::filesystem::file_size(path_, error);
    if (error || !size || size > kFileLimit) return std::nullopt;
    std::ifstream stream(path_, std::ios::binary);
    std::string bytes(size, '\0');
    if (!stream.read(bytes.data(), bytes.size()) ||
        stream.peek() != std::ifstream::traits_type::eof() || stream.bad()) {
      return std::nullopt;
    }
    return bytes;
#endif
  }

  std::filesystem::path path_;
  Clock::time_point next_poll_{};
  std::optional<std::string> candidate_;
  std::optional<std::string> examined_;
  LiveSettingsUpdate last_saved_;
};

}  // namespace uno
