#pragma once

#include <ctime>
#include <atomic>
#include <filesystem>
#include <string>
#include <unordered_set>

#include <rex/ui/ui_system.h>
#include <rex/ui/ui_event.h>
#include <rex/utility.h>
#include "uno_live_settings.h"
#include "thirdparty/rexglue_guide/src/ui.h"

namespace uno {
bool RegisterMenuSettings();

void SetCommunityProgressRoot(const std::filesystem::path& user_data_root);
void SetCameraPreferenceTracking(bool active);
void SetFreshGamerpicDefault(bool fresh);
void InstallCommunicationPrivacy(std::filesystem::path config_path);
void RepairLauncherConfig(const std::filesystem::path& path);

// Called from the game's input poll, on the guest thread.
void ObserveMenuScene();

class MainMenuDialog final : public rex::ui::DialogBase, private rex::ui::IUIEventListener {
 public:
  MainMenuDialog(rex::ui::IUISystem& ui,std::filesystem::path live_config);
  bool Draw(ImGuiIO& io) override { OnDraw(io); return true; }
  bool WantsExclusiveInput() const override { return volume_mouse_owned_.load(std::memory_order_relaxed); }
  ~MainMenuDialog() override;

 private:
  void OnDraw(ImGuiIO& io);
  void OnInputEvent(rex::InputEvent& event) override;
  void OnUIEvent(const rex::ui::UIEvent& event) override;
  void OnLostFocus();
  bool VolumeStagePointer(const rex::InputEvent& event,float& x,float& y) const;
  void SyncLauncherAchievements();

  rex::ui::IUISystem& ui_;
  rex::ScopeGuard input_guard_;
  float width_=0,height_=0;
  int previous_deadzone_percent_=-1;
  bool capture_mouse_=true,capture_keyboard_=true;
  bool escape_owned_ = false;
  bool escape_as_back_ = false;  // Escape is being passed on as Back
  std::atomic_bool volume_mouse_owned_{false},volume_mouse_suppressed_{false};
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

