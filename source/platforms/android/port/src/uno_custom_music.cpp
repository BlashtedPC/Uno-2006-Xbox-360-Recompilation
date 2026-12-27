#include "uno_custom_music.h"
#if defined(UNO_LINUX_STOCK_SDK)
#include "uno_linux_mono_music.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <random>
#include <span>
#include <string_view>
#include <utility>

#include <SDL3/SDL.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/hook.h>
#include <rex/runtime.h>
#include <rex/string.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/user_profile.h>
#include <rexglue_guide/guide.h>

#include "../thirdparty/rexglue_guide/src/guest.h"
#include "../thirdparty/rexglue_guide/src/image.h"

namespace uno {
namespace {

namespace fs = std::filesystem;

// Six planar channels of 256 big-endian floats per render-driver frame.
constexpr uint32_t kStartupFrameSamples = 6 * 256;
uint32_t g_startup_audio_buffer = 0;
std::atomic<float> g_startup_sound_volume{1.0f};

constexpr char kSelectionFile[] = "music-selection.txt";
constexpr std::string_view kPlaylistPrefix = "@UNO2\nplaylist:";
constexpr std::string_view kShuffle = "@UNO2\nshuffle";
bool IsWav(const fs::directory_entry& entry) {
  std::error_code ec;
  if (!fs::is_regular_file(entry.symlink_status(ec)) || ec) return false;
  auto extension = rex::path_to_utf8(entry.path().extension());
  for (char& c : extension) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return extension == ".wav";
}
constexpr size_t kMaxNameBytes = 1024;
constexpr uintmax_t kMaxWavBytes = 256 * 1024 * 1024;

std::atomic<bool> g_custom_music_active{false};
std::atomic<float> g_music_volume{0.5f};

}  // namespace

struct CustomMusic::Playback {
  ~Playback() {
    if (stream) SDL_DestroyAudioStream(stream);
    SDL_free(data);
    if (audio_initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }

  static void SDLCALL Feed(void* userdata, SDL_AudioStream* stream, int requested, int) {
    auto& song = *static_cast<Playback*>(userdata);
    if (!song.playing.load(std::memory_order_acquire)) return;
    const float gain = song.muted ? 0.0f : g_music_volume.load(std::memory_order_relaxed);
    if (gain != song.last_gain && SDL_SetAudioStreamGain(stream, gain)) {
      song.last_gain = gain;
    }
    while (requested > 0) {
      const int count = std::min(requested, song.size - song.position);
      if (!SDL_PutAudioStreamData(stream, song.data + song.position, count)) return;
      song.position += count;
      requested -= count;
      if (song.position == song.size) {
        if (song.finite) {
          song.playing.store(false, std::memory_order_release);
          song.ended.store(true, std::memory_order_release);
          return;
        }
        song.position = 0;
      }
    }
  }

  bool Open(const fs::path& path, bool sequence) {
    finite = sequence;
    std::error_code ec;
    const auto file_size = fs::file_size(path, ec);
    if (ec || !file_size || file_size > kMaxWavBytes) return false;

    const auto filename = rex::path_to_utf8(path);
    SDL_AudioSpec format{};
    Uint32 length = 0;
    if (!SDL_LoadWAV(filename.c_str(), &format, &data, &length) ||
        !length || length > kMaxWavBytes || format.freq <= 0 || format.channels <= 0) {
      return false;
    }
    const auto frame_size = SDL_AUDIO_FRAMESIZE(format);
    if (frame_size <= 0 || length % frame_size != 0 ||
        length / frame_size < static_cast<unsigned>(std::max(1, format.freq / 10))) {
      return false;
    }
#if defined(UNO_LINUX_STOCK_SDK)
    if (rex::cvar::GetFlagByName("uno_mono_audio") == "true" &&
        !FoldMusicToFrontMono(format, data, length, kMaxWavBytes)) {
      return false;
    }
#endif
    size = static_cast<int>(length);
    muted = rex::cvar::GetFlagByName("audio_mute") == "true";
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    audio_initialized = true;
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, Feed, this);
    return stream && SDL_ResumeAudioStreamDevice(stream);
  }

  SDL_AudioStream* stream = nullptr;
  Uint8* data = nullptr;
  int size = 0;
  int position = 0;
  float last_gain = -1.0f;
  bool muted = false;
  bool audio_initialized = false;
  bool finite = false;
  std::atomic<bool> ended{false};
  std::atomic<bool> playing{false};
};

CustomMusic::CustomMusic() = default;
CustomMusic::~CustomMusic() { Shutdown(); }

void CustomMusic::Install(fs::path root) {
  root_ = std::move(root);
  Scan();
  std::ifstream file(root_ / kSelectionFile, std::ios::binary);
  char name[kMaxNameBytes + 1];
  file.read(name, sizeof(name));
  if (file.eof() && file.gcount() > 0 && file.gcount() <= kMaxNameBytes) {
    Select(std::string(name, static_cast<size_t>(file.gcount())), false);
  }
  playlist_worker_ = std::jthread([this](std::stop_token stop) { RunPlaylist(stop); });
}

void CustomMusic::Scan() {
  choices_ = {"Off"};
  std::error_code ec;
  fs::create_directories(root_, ec);
  const fs::directory_iterator end;
  for (fs::directory_iterator it = ec ? end : fs::directory_iterator(root_, ec); !ec && it != end;
       it.increment(ec)) {
    std::error_code entry_error;
    if (!fs::is_regular_file(it->symlink_status(entry_error))) continue;
    auto extension = rex::path_to_utf8(it->path().extension());
    for (char& ch : extension) {
      if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    auto filename = rex::path_to_utf8(it->path().filename());
    if (extension == ".wav" && filename.size() <= kMaxNameBytes) {
      choices_.push_back(std::move(filename));
    }
  }
  std::sort(choices_.begin() + 1, choices_.end());
  scan_error_ = ec ? "Unable to read the Music folder. " + ec.message() : "";
  playlists_.clear();
  const auto playlist_root = root_ / "Playlists";
  std::error_code playlist_error;
  if (!scan_error_.empty()) return;
  auto status = fs::symlink_status(playlist_root, playlist_error);
  if (status.type() == fs::file_type::not_found) {
    playlist_error.clear();
    fs::create_directory(playlist_root, playlist_error);
    if (!playlist_error) status = fs::symlink_status(playlist_root, playlist_error);
  }
  if (playlist_error || !fs::is_directory(status)) {
    scan_error_ = "Unable to read Music/Playlists. " + (playlist_error ? playlist_error.message()
        : std::string("Use a real folder, not a file or shortcut."));
    return;
  }
  for (fs::directory_iterator it(playlist_root, playlist_error); !playlist_error && it != end; it.increment(playlist_error)) {
    std::error_code entry_error;
    if (!fs::is_directory(it->symlink_status(entry_error))) continue;
    const auto name = rex::path_to_utf8(it->path().filename());
    if (name.empty() || name.size() + kPlaylistPrefix.size() > kMaxNameBytes || name.contains('\n')) continue;
    std::vector<fs::path> tracks;
    for (fs::directory_iterator files(it->path(), entry_error); !entry_error && files != end;
         files.increment(entry_error)) {
      if (IsWav(*files)) tracks.push_back(files->path());
    }
    if (entry_error) {
      if (scan_error_.empty()) scan_error_ = "Unable to read playlist " + name + ". " + entry_error.message();
      continue;
    }
    if (tracks.empty()) continue;
    std::sort(tracks.begin(), tracks.end());
    playlists_.emplace(name, std::move(tracks));
  }
  if (playlist_error && scan_error_.empty()) scan_error_ = "Unable to read the Playlists folder. " + playlist_error.message();
}

bool CustomMusic::Save(const std::string& name) const {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temporary = root_ / (std::string(kSelectionFile) + "." + std::to_string(stamp));
  std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
  if (!file) return false;
  file.write(name.data(), static_cast<std::streamsize>(name.size()));
  file.close();
  std::error_code ec;
  if (file) {
    fs::rename(temporary, root_ / kSelectionFile, ec);
    if (!ec) return true;
  }
  fs::remove(temporary, ec);
  return false;
}

std::unique_ptr<CustomMusic::Playback> CustomMusic::NextTrack(const std::string& selection, bool advance) {
  std::vector<fs::path> candidates;
  const bool sequence = selection == kShuffle || selection.starts_with(kPlaylistPrefix);
  if (selection == kShuffle) {
    for (auto it = choices_.begin() + 1; it != choices_.end(); ++it)
      candidates.push_back(root_ / rex::to_path(*it));
    for (const auto& [_, list] : playlists_) candidates.insert(candidates.end(), list.begin(), list.end());
    static thread_local std::mt19937 shuffle(std::random_device{}());
    std::shuffle(candidates.begin(), candidates.end(), shuffle);
    if (advance && candidates.size() > 1) {
      // Even if an earlier shuffled file proves corrupt, try all alternatives
      // before repeating the last successfully opened track.
      std::stable_partition(candidates.begin(), candidates.end(),
                            [&](const fs::path& candidate) { return candidate != last_track_; });
    }
  } else if (selection.starts_with(kPlaylistPrefix)) {
    const auto it = playlists_.find(selection.substr(kPlaylistPrefix.size()));
    if (it == playlists_.end()) return {};
    candidates = it->second;
    if (advance) {
      const auto old = std::find(candidates.begin(), candidates.end(), last_track_);
      if (old != candidates.end()) std::rotate(candidates.begin(), old + 1, candidates.end());
    }
  } else if (std::find(choices_.begin() + 1, choices_.end(), selection) != choices_.end()) {
    candidates.push_back(root_ / rex::to_path(selection));
  }
  for (const auto& track : candidates) {
    auto playback = std::make_unique<Playback>();
    if (playback->Open(track, sequence)) {
      last_track_ = track;
      return playback;
    }
  }
  return {};
}

void CustomMusic::RunPlaylist(std::stop_token stop) {
  using namespace std::chrono_literals;
  while (!stop.stop_requested()) {
    std::this_thread::sleep_for(80ms);
    if (stop.stop_requested()) break;
    std::lock_guard lock(mutex_);
    if (!playback_ || !playback_->ended.load(std::memory_order_acquire)) continue;
    SDL_FlushAudioStream(playback_->stream);
    if (SDL_GetAudioStreamAvailable(playback_->stream) > 0) continue;
    playback_ = NextTrack(selected_, true);
    if (playback_) playback_->playing.store(true, std::memory_order_release);
    else {
      error_ = "No playable WAV files remain in this selection.";
      g_custom_music_active.store(false, std::memory_order_release);
    }
  }
}

bool CustomMusic::Select(const std::string& name, bool persist) {
  std::unique_ptr<Playback> next;
  if (!name.empty()) {
    const auto previous = last_track_;
    next = NextTrack(name, name == selected_);
    if (!next) {
      error_ = "No playable WAV files in that selection.";
      return false;
    }
    if (persist && !Save(name)) {
      last_track_ = previous;
      error_ = "Unable to save the custom music selection.";
      return false;
    }
  }
  if (name.empty() && persist && !Save(name)) {
    error_ = "Unable to save the custom music selection.";
    return false;
  }
  playback_ = std::move(next);
  g_custom_music_active.store(playback_ != nullptr, std::memory_order_release);
  if (playback_) playback_->playing.store(true, std::memory_order_release);
  selected_ = name;
  error_.clear();
  return true;
}

void CustomMusic::Draw(rexglue_guide::Menu& menu) {
  std::lock_guard lock(mutex_);
  bool enabled = playback_ != nullptr;
  if (menu.Toggle("Custom Music", &enabled)) {
    if (!enabled) Select({}, true);
    else if (!selected_.empty()) Select(selected_, true);
    else if (choices_.size() > 1) Select(choices_[1], true);
    else if (!playlists_.empty()) Select(std::string(kShuffle), true);
    else error_ = "Add a WAV file or playlist to enable custom music.";
  }
  if (menu.Button("Shuffle", rexglue_guide::Menu::Look{.detail = selected_ == kShuffle ? "Playing" : "",
                  .disabled = choices_.size() <= 1 && playlists_.empty()})) Select(std::string(kShuffle), true);
  menu.Page("Playlists", [this](rexglue_guide::Menu& page) {
    // The Guide rebuilds a child page through the parent menu callback.
    if (playlists_.empty()) page.Text("Put WAV files inside Music/Playlists/<playlist name>.");
    for (const auto& [name, tracks] : playlists_) {
      const std::string id = std::string(kPlaylistPrefix) + name;
      if (page.Button(name, selected_ == id ? "Playing" : std::to_string(tracks.size()) + " songs"))
        Select(id, true);
    }
  });
  for (auto track = choices_.begin() + 1; track != choices_.end(); ++track)
    if (menu.Button(*track, *track == selected_ ? "Playing" : "")) Select(*track, true);
  if (menu.Button("Refresh Music Folder", refreshed_ ? "Refreshed" : "")) {
    Scan();
    refreshed_ = scan_error_.empty();
  }
  if (!scan_error_.empty()) menu.Text(scan_error_, rexglue_guide::Menu::Tone::kError);
  if (!error_.empty()) menu.Text(error_, rexglue_guide::Menu::Tone::kError);
  if (choices_.size() == 1 && playlists_.empty()) menu.Text("Add a WAV file to the Music folder.");
  menu.Text(rex::path_to_utf8(root_), rexglue_guide::Menu::Tone::kDim);
}

void CustomMusic::Shutdown() {
  if (playlist_worker_.joinable()) {
    playlist_worker_.request_stop();
    playlist_worker_.join();
  }
  std::lock_guard lock(mutex_);
  playback_.reset();
  g_custom_music_active.store(false, std::memory_order_release);
}

void LoadStartupSoundVolume(rex::system::KernelState& kernel) {
  constexpr uint32_t kUnoSettings = 0x63E83FFF;
  constexpr size_t kSettingsBytes = 628;
  constexpr size_t kSavedSoundVolume = 60;

  // The native splash starts submitting audio before it applies the player's
  // game settings to the mixer. It is a sound effect and uses that saved level.
  using Profile = rex::system::xam::UserProfile;
  const auto* setting = kernel.user_profile()->GetSetting(kUnoSettings);
  if (!setting || !setting->is_set || setting->type != Profile::Setting::Type::BINARY) return;
  const auto& data = static_cast<const Profile::BinarySetting*>(setting)->value;
  if (data.size() != kSettingsBytes) return;
  const auto level = std::bit_cast<float>(
      rexglue_guide::guest::Load32(data.data() + kSavedSoundVolume));
  if (!std::isfinite(level) || level < 0 || level >= 1) return;

  // Keep a separate buffer so the guest mixer can continue reusing its own.
  g_startup_audio_buffer = kernel.memory()->SystemHeapAlloc(kStartupFrameSamples * sizeof(float));
  if (!g_startup_audio_buffer) return;
  g_startup_sound_volume.store(level, std::memory_order_release);
  REXKRNL_DEBUG("UNO: applying saved Sound Volume {} to startup audio", level);
}

void FinishStartupAudio() {
  g_startup_sound_volume.store(1.0f, std::memory_order_release);
}

void InstallQuietMenuAnimation(rex::Runtime& runtime) {
  using namespace std::string_view_literals;
  constexpr std::array names{"Menu_Oval_Xenon.swf", "en_Menu_Oval_Xenon.swf"};
  constexpr std::string_view kMount = "\\Device\\UnoMenuAssets";
  constexpr std::string_view kGameMount = "\\Device\\Harddisk0\\Partition1";
  constexpr size_t kHeaderSize = 8;
  constexpr size_t kOvalSize = kHeaderSize + 82507;
  constexpr size_t kSoundPool = kHeaderSize + 75594;
  constexpr size_t kPlayAction = kHeaderSize + 75666;
  constexpr auto kSoundPoolNames = "Sound\0sndWhoosh\0attachSound\0start\0"sv;
  constexpr auto kStartWhoosh = "\x96\x19\0\x06\0\0\0\0\0\0\0\0\x06\0\0\0\0\0\0\0\0"
                                "\x07\x02\0\0\0\x08\0\x1c\x96\x02\0\x08\x04\x52\x17\0"sv;
  if (runtime.cache_root().empty()) return;
  const auto cache = runtime.cache_root() / "menu-oval-audio";
  std::error_code ec;
  fs::create_directories(cache, ec);
  if (ec) return;

  std::array<bool, names.size()> patched{};
  for (size_t i = 0; i < names.size(); ++i) {
    const auto original = runtime.game_data_root() / names[i];
    const auto length = fs::file_size(original, ec);
    if (ec || length < kHeaderSize || length > kOvalSize) continue;
    std::string source(static_cast<size_t>(length), '\0');
    if (!std::ifstream(original, std::ios::binary).read(source.data(), source.size())) continue;
    // This title's oval SWF stores the decoded body size in its header.
    if (std::string_view(source).substr(4, 4) != "\x4b\x42\x01\0"sv) continue;

    std::string movie(kOvalSize, '\0');
    if (source.starts_with("CWS")) {
      source.copy(movie.data(), kHeaderSize);
      if (!rexglue_guide::image::InflateZlib(std::span<const char>(source).subspan(kHeaderSize),
                                            std::span<char>(movie).subspan(kHeaderSize))) continue;
      movie[0] = 'F';
    } else if (source.starts_with("FWS") && source.size() == kOvalSize) {
      movie = std::move(source);
    } else {
      continue;
    }
    const std::string_view contents(movie);
    if (contents.substr(kSoundPool, kSoundPoolNames.size()) != kSoundPoolNames ||
        contents.substr(kPlayAction, kStartWhoosh.size()) != kStartWhoosh) continue;

    // End this frame's action list after attachSound, skipping only Sound.start.
    // The oval artwork and the other animation frames still run normally.
    movie[kPlayAction] = '\0';
    const auto destination = cache / names[i];
    if (fs::file_size(destination, ec) == movie.size() && !ec) {
      std::string cached(movie.size(), '\0');
      if (std::ifstream(destination, std::ios::binary).read(cached.data(), cached.size()) &&
          cached == movie) {
        patched[i] = true;
        continue;
      }
    }
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = cache / (std::string(names[i]) + "." + std::to_string(nonce) + ".tmp");
    std::ofstream output(temporary, std::ios::binary);
    output.write(movie.data(), movie.size());
    output.close();
    if (output) {
      fs::rename(temporary, destination, ec);
      patched[i] = !ec;
    }
    if (!patched[i]) fs::remove(temporary, ec);
  }

  if (std::ranges::none_of(patched, [](bool result) { return result; })) return;
  auto overlay = std::make_unique<rex::filesystem::HostPathDevice>(kMount, cache, true);
  auto* vfs = runtime.file_system();
  if (!overlay->Initialize() || !vfs->RegisterDevice(std::move(overlay))) return;
  for (size_t i = 0; i < names.size(); ++i) {
    if (!patched[i]) continue;
    const auto file = std::string("\\") + names[i];
    vfs->RegisterSymbolicLink(std::string(kGameMount) + file, std::string(kMount) + file);
  }
}

}  // namespace uno

extern "C" REX_FUNC(__imp__XAudioSubmitRenderDriverFrame) {
  const auto level = uno::g_startup_sound_volume.load(std::memory_order_acquire);
  if (level < 1 && ctx.r4.u32) {
    for (uint32_t sample = 0; sample < uno::kStartupFrameSamples; ++sample) {
      const auto offset = sample * sizeof(float);
      const auto input = std::bit_cast<float>(REX_LOAD_U32(ctx.r4.u32 + offset));
      REX_STORE_U32(uno::g_startup_audio_buffer + offset,
                    std::bit_cast<uint32_t>(level == 0.0f ? 0.0f : input * level));
    }
    ctx.r4.u64 = uno::g_startup_audio_buffer;
  }
  rexglue_guide::guest::CallOriginal("__imp__XAudioSubmitRenderDriverFrame", ctx, base);
}

extern "C" REX_FUNC(__imp__RtlEnterCriticalSection) {
  static const auto original = rexglue_guide::guest::Original("__imp__RtlEnterCriticalSection");
  original(ctx, base);

  // The TU5 soundtrack update stores f31 into the music stream's gain after
  // this call. All other locking calls retain their original behavior.
  constexpr uint32_t kSoundtrackMixReturn = 0x9209559C;
  if (ctx.lr == kSoundtrackMixReturn) {
    const auto volume = static_cast<float>(ctx.f31.f64);
    if (std::isfinite(volume)) {
      uno::g_music_volume.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    if (uno::g_custom_music_active.load(std::memory_order_acquire)) ctx.f31.f64 = 0.0;
  }
}
