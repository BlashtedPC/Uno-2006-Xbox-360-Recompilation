#pragma once

#include <chrono>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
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
  std::optional<bool> card_counter;
  std::optional<bool> streamer_mode;
  std::optional<bool> obs_overlay;
  std::optional<bool> discord_presence;
  std::optional<int> hdr_paper_white, hdr_black_millinits, deadzone_percent;
  std::optional<bool> mono_audio;
};

class LiveSettingsFile {
 public:
  using Clock = std::chrono::steady_clock;

  explicit LiveSettingsFile(std::filesystem::path path) : path_(std::move(path)) {}
  ~LiveSettingsFile() {
    if (worker_.joinable()) {
      { std::lock_guard lock(snapshot_mutex_); stopping_=true; }
      snapshot_wake_.notify_one();
      worker_.join();
    }
  }
  LiveSettingsFile(const LiveSettingsFile&)=delete;
  LiveSettingsFile& operator=(const LiveSettingsFile&)=delete;

  // Call on the game's UI thread. A short stability check makes a temporary
  // truncation or failed write leave the last good setting in place.
  std::optional<LiveSettingsUpdate> Poll(Clock::time_point now) {
    if (path_.empty()) return std::nullopt;
    if (!worker_.joinable()) {
      if(now<next_poll_)return std::nullopt;
      try { worker_=std::thread([this]{SnapshotWorker();}); }
      catch (const std::system_error&) { next_poll_=now+std::chrono::seconds(2);return std::nullopt; }
    }
    if (now < next_poll_ && !snapshot_ready_.load(std::memory_order_acquire)) return std::nullopt;
    std::optional<std::string> current;
    {
      std::unique_lock lock(snapshot_mutex_,std::try_to_lock);
      if (!lock.owns_lock()) return std::nullopt;
      const bool have=snapshot_ready_.load(std::memory_order_relaxed);
      if (have) {
        current=std::move(snapshot_result_);
        snapshot_ready_.store(false,std::memory_order_release);
      }
      if (now>=next_poll_ && !snapshot_busy_) {
        snapshot_busy_=true;
        snapshot_requested_=true;
        next_poll_=now+PollInterval();
        snapshot_wake_.notify_one();
      }
      if (!have) return std::nullopt;
    }
    if (!current) {
      candidate_.reset();
      MarkSnapshotUnstable(now);
      return std::nullopt;
    }
    if (!candidate_ || *candidate_ != *current) {
      candidate_ = std::move(current);
      MarkSnapshotUnstable(now);
      return std::nullopt;
    }
    MarkSnapshotStable(now);
    if (examined_ && *examined_ == *current) return std::nullopt;
    examined_ = std::move(current);
    try {
      const auto config = toml::parse(*examined_);
      const auto changed = [&config](std::string_view key, std::optional<bool>& prior) {
        const auto* view = config.get(key);
        if(key.starts_with("uno_"))if(const auto* section=config.get("uno");section&&section->is_table()) {
          if(const auto* scoped=section->as_table()->get(key.substr(4)))view=scoped;
        }
        const auto enabled = view ? view->value_exact<bool>() : std::nullopt;
        if (!enabled || (prior && *prior == *enabled)) return std::optional<bool>{};
        prior = enabled;
        return enabled;
      };
      const auto integer=[&config](std::string_view key,std::optional<int>& prior,int lo,int hi){
        const auto n=config.at_path(key).value<int64_t>();
        if(!n||*n<lo||*n>hi||(prior&&*prior==*n))return std::optional<int>{};
        prior=static_cast<int>(*n);return prior;
      };
      const auto boolean=[&config](std::string_view key,std::optional<bool>& prior){
        const auto n=config.at_path(key).value_exact<bool>();if(!n||(prior&&*prior==*n))return std::optional<bool>{};prior=*n;return n;
      };
      LiveSettingsUpdate update{
          changed("uno_show_cosmetics", last_saved_.show_cosmetics),
          changed("uno_show_other_avatars", last_saved_.show_other_avatars),
          changed("uno_show_fps", last_saved_.show_fps),
          changed("uno_card_counter", last_saved_.card_counter),
          changed("uno_streamer_mode", last_saved_.streamer_mode),
          changed("uno_obs_overlay", last_saved_.obs_overlay),
          changed("uno_discord_presence", last_saved_.discord_presence),
          integer("gpu.d3d12.hdr_brightness",last_saved_.hdr_paper_white,80,500),
          integer("gpu.d3d12.hdr_black_millinits",last_saved_.hdr_black_millinits,0,1000),
          integer("uno.controller_deadzone_percent",last_saved_.deadzone_percent,0,99),
          boolean("apu.sdl.mono",last_saved_.mono_audio),
      };
      if (!update.show_cosmetics && !update.show_other_avatars && !update.show_fps && !update.card_counter && !update.streamer_mode && !update.obs_overlay && !update.discord_presence && !update.hdr_paper_white && !update.hdr_black_millinits && !update.mono_audio && !update.deadzone_percent)
        return std::nullopt;
      return update;
    } catch (const toml::parse_error&) {
      return std::nullopt;
    }
  }

 private:
  static constexpr auto kActivePoll=std::chrono::milliseconds(400);
  static constexpr auto kAndroidIdlePoll=std::chrono::milliseconds(2000);
  std::chrono::milliseconds PollInterval() const noexcept {
#if defined(UNO_ANDROID_PORT)
    if(snapshot_stable_)return kAndroidIdlePoll;
#endif
    return kActivePoll;
  }
  void MarkSnapshotUnstable(Clock::time_point now) noexcept {
#if defined(UNO_ANDROID_PORT)
    snapshot_stable_=false;
    // A changed file still requires a second actual read 400ms later.
    next_poll_=std::min(next_poll_,now+kActivePoll);
#else
    (void)now;
#endif
  }
  void MarkSnapshotStable(Clock::time_point now) noexcept {
#if defined(UNO_ANDROID_PORT)
    snapshot_stable_=true;
    // The Android setup/game preferences normally do not change externally
    // once the game is running. Preserve fast confirmation of changes but
    // avoid waking the file worker 2.5 times/sec indefinitely.
    next_poll_=std::max(next_poll_,now+kAndroidIdlePoll);
#else
    (void)now;
#endif
  }
  void SnapshotWorker() {
    for (;;) {
      {
        std::unique_lock lock(snapshot_mutex_);
        snapshot_wake_.wait(lock,[this]{return stopping_||snapshot_requested_;});
        if(stopping_)return;
        snapshot_requested_=false;
      }
      // Filesystem reads (including an atomic settings replacement) must never
      // stall the Android/desktop UI render path. Only one read is in flight.
      std::optional<std::string> result;
      try { result=ReadSnapshot(); } catch (...) { result.reset(); }
      {
        std::lock_guard lock(snapshot_mutex_);
        if(stopping_)return;
        snapshot_result_=std::move(result);
        snapshot_busy_=false;
        snapshot_ready_.store(true,std::memory_order_release);
      }
    }
  }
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
  bool snapshot_stable_=false;  // UI thread only; Android idle cadence.
  std::optional<std::string> candidate_;
  std::optional<std::string> examined_;
  LiveSettingsUpdate last_saved_;
  std::mutex snapshot_mutex_;
  std::condition_variable snapshot_wake_;
  std::optional<std::string> snapshot_result_;
  std::atomic_bool snapshot_ready_{false};
  bool snapshot_busy_=false, snapshot_requested_=false, stopping_=false;
  std::thread worker_;
};

}  // namespace uno


