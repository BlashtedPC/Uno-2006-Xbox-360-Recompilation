#pragma once

#include <ctime>
#include <filesystem>
#include <string>
#include <unordered_set>

#include <rex/ui/imgui_dialog.h>
#include "uno_live_settings.h"
#include "thirdparty/rexglue_guide/src/ui.h"

namespace uno {

void SetCommunityProgressRoot(const std::filesystem::path& user_data_root);
void SetCameraPreferenceTracking(bool active);
void SetFreshGamerpicDefault(bool fresh);
void InstallCommunicationPrivacy(std::filesystem::path config_path);
void RepairLauncherConfig(const std::filesystem::path& path);

// Called from the game's input poll, on the guest thread.
void ObserveMenuScene();

class MainMenuDialog final : public rex::ui::ImGuiDialog {
 public:
  MainMenuDialog(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate_drawer,
                 std::filesystem::path live_config)
      : ImGuiDialog(drawer), prompt_textures_(immediate_drawer), live_config_(std::move(live_config)) {}

 private:
  void OnDraw(ImGuiIO& io) override;
  void SyncLauncherAchievements();

  rexglue_guide::ui::Textures prompt_textures_;
  LiveSettingsFile live_config_;
  std::time_t last_clock_read_ = 0;
  std::string message_;
  std::string match_count_;
  std::time_t last_achievement_check_ = 0;
  bool launcher_achievements_ready_ = false;
  std::unordered_set<uint32_t> reported_achievements_;
};

}  // namespace uno
