#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <map>
#include <thread>
#include <string>
#include <vector>

namespace rex {
class Runtime;
}

namespace rexglue_guide {
class Menu;
}

namespace rex::system {
class KernelState;
}

namespace uno {

void LoadStartupSoundVolume(rex::system::KernelState& kernel);
void FinishStartupAudio();
void InstallQuietMenuAnimation(rex::Runtime& runtime);

class CustomMusic {
 public:
  CustomMusic();
  ~CustomMusic();
  void Install(std::filesystem::path root);
  void Draw(rexglue_guide::Menu& menu);
  void Shutdown();

 private:
  struct Playback;

  void Scan();
  bool Select(const std::string& name, bool persist);
  bool Save(const std::string& name) const;
  std::unique_ptr<Playback> NextTrack(const std::string& selection, bool advance);
  void RunPlaylist(std::stop_token stop);

  std::filesystem::path root_;
  std::vector<std::string> choices_;
  std::string selected_;
  std::string error_;
  std::string scan_error_;
  std::unique_ptr<Playback> playback_;
  std::map<std::string, std::vector<std::filesystem::path>> playlists_;
  std::filesystem::path last_track_;
  std::mutex mutex_;
  std::jthread playlist_worker_;
  bool refreshed_ = false;
};

}  // namespace uno
