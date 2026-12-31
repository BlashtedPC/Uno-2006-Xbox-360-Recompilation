#pragma once

#include <filesystem>
#include <condition_variable>
#include <atomic>
#include <cstdint>
#include <optional>
#include <memory>
#include <mutex>
#include <map>
#include <thread>
#include <string>
#include <vector>

namespace rex::kernel { class TitleRuntime; }

namespace rexglue_guide {
class Menu;
}



namespace uno {

void LoadStartupSoundVolume(rex::kernel::TitleRuntime& kernel);
void FinishStartupAudio();
void InstallQuietMenuAnimation(rex::kernel::TitleRuntime& runtime);
void InstallIntroSkip(rex::kernel::TitleRuntime& runtime);
void InstallCardShapes(rex::kernel::TitleRuntime& runtime);
void SyncCardShapes();
bool CardShapesOn();
// Writes a copy of a table movie with the card shapes added; false if it has no cards.
bool AddCardShapes(const std::filesystem::path& from, const std::filesystem::path& to);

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
  struct LoadRequest {
    std::string selection;
    std::vector<std::filesystem::path> candidates;
    uint64_t generation = 0;
    bool persist = false;
    bool automatic = false;
    bool sequence = false;
  };
  std::vector<std::filesystem::path> Candidates(const std::string& selection, bool advance);
  std::unique_ptr<Playback> OpenCandidates(const LoadRequest& request,
                                                  std::filesystem::path& track,
                                                  std::stop_token stop);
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
  std::condition_variable_any wake_worker_;
  std::optional<LoadRequest> pending_;
  std::string loading_;
  std::atomic<uint64_t> generation_{0};
  std::jthread playlist_worker_;
  bool refreshed_ = false;
};

}  // namespace uno
