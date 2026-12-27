#include "uno_android_resolution.h"
// uno_2006_tu5 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <cstdlib>
#include <filesystem>
#include <rex/logging.h>
#include <rl_achievements.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/platform/env.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rexglue_guide/guide.h>

#include "uno_custom_music.h"
#include "uno_avatars.h"
#include "uno_download_content.h"
#include "uno_guide_settings.h"
#include "uno_android_imports.h"
#if defined(UNO_LINUX_CAPTURE_BRIDGE) || defined(UNO_ANDROID_CAPTURE_BRIDGE)
#include "uno_linux_runtime.h"
#endif
#include "uno_main_menu.h"
#include "uno_progression.h"
#include "uno_recent_players.h"
#include "uno_gamerpic_migration.h"
#include "../thirdparty/rexglue_guide/src/live_sessions.h"
#include "thirdparty/rexglue_guide/src/live_stats.h"
#include "thirdparty/rexglue_guide/src/net.h"

#if defined(UNO_ANDROID_PORT)
namespace uno::android_ui {
void InstallTvRemoteAssignment(rex::system::IInputSystem* system);
}
#endif

class Uno2006Tu5App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Uno2006Tu5App>(new Uno2006Tu5App(ctx, "uno_2006",
        PPCImageConfig));
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    // Drop old front-end graphics overrides without disabling native
    // game sampler behavior. Standard FXAA stays available.
    if (rex::cvar::GetFlagByName("swap_post_effect") == "fxaa_extreme")
      rex::cvar::SetFlagByName("swap_post_effect", "fxaa");
    rex::cvar::SetFlagByName("anisotropic_override", "-1");
    rex::cvar::SetFlagByName("uno_voice_chat", "false");
    (void)config;
#if defined(UNO_LINUX_STOCK_SDK)
    config.gpu_plugin = "xenos";
#if (!defined(UNO_LINUX_CAPTURE_BRIDGE) && !defined(UNO_ANDROID_CAPTURE_BRIDGE))
    rex::cvar::SetFlagByName("uno_video_chat", "false");
#endif
#endif
    // This tracks both saved portrait preferences. Linux needs the Avatar
    // versus Gamerpic preference even while its webcam is disabled.
    uno::SetCameraPreferenceTracking(true);
    rex::cvar::SetFlagByName("fixed_guest_60hz", "true");
    rex::cvar::SetFlagByName("video_mode_refresh_rate", "60.0");
    // UNO's main menu routes the pointer to the native scene controls.
    rex::cvar::SetFlagByName("mnk_mouse_menu", "false");
    const auto select = rex::cvar::GetFlagByName("keybind_a");
    if (rex::cvar::GetFlagSource("keybind_a") == rex::cvar::Source::kDefault ||
        select == "Semicolon,Space" || select == "Space,Z") {
      rex::cvar::SetFlagByName("keybind_a", "Space");
    }
    // Standalone play has no launcher manifest to supply these defaults.
    const auto set_default = [](const char* key, const char* value) {
      if (rex::cvar::GetFlagSource(key) == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName(key, value);
      }
    };
#if defined(UNO_ANDROID_PORT)
    const auto requested = rex::cvar::GetFlagByName("resolution");
    const auto render_mode = uno::android_resolution::Choose(uno::android_resolution::Display(), requested,
        rex::cvar::GetFlagSource("resolution") != rex::cvar::Source::kDefault);
    rex::cvar::SetFlagByName("resolution", std::string(render_mode.name));
    rex::cvar::SetFlagByName("resolution_scale", "1");
#endif
    set_default("mnk_mode", "true");
    set_default("keybind_b", "R,Backspace");
    set_default("keybind_x", "U");
    set_default("keybind_y", "H");
    if (rex::cvar::GetFlagSource("keybind_start") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("keybind_start", "Escape");
    }
    if (rex::cvar::GetFlagSource("guide_button") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("guide_button", "true");
    }
    if (rex::cvar::GetFlagSource("license_mask") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("license_mask", "1");
    }
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    const auto launcher_env = rex::platform::env::get("RECOMPLAUNCHER_DATA");
#if defined(UNO_ANDROID_PORT)
    const auto data_env = rex::platform::env::get("UNO_ANDROID_DATA");
#elif defined(UNO_LINUX_STOCK_SDK)
    const auto portable_data = rex::platform::env::get("UNO_LINUX_DATA");
    const auto data_env = launcher_env && !launcher_env->empty() ? launcher_env : portable_data;
#else
    const auto& data_env = launcher_env;
#endif
    std::error_code ec;
    if (data_env && !data_env->empty()) {
      install_data_root_ = rex::to_path(*data_env);
      launcher_settings_ = launcher_env && !launcher_env->empty();
    } else {
      const auto adjacent = rex::filesystem::GetExecutableFolder() / "recompdata";
      auto prepared = adjacent / "uno";
      if (!std::filesystem::is_regular_file(prepared / "install-ready.txt", ec)) {
        prepared = adjacent / "uno-tu5";
        if (!std::filesystem::is_regular_file(prepared / "tu5-installed.txt", ec)) {
          const auto standalone_config = rex::platform::env::get("UNO_STANDALONE_CONFIG");
          if (standalone_config && !standalone_config->empty()) {
            const auto profile = rex::to_path(*standalone_config);
            if (profile.is_absolute()) {
              live_config_path_ = profile;
              if (std::filesystem::is_regular_file(profile, ec)) paths.config_path = profile;
            }
          }
          PreserveLegacyConfig(paths.config_path);
          uno::RepairLauncherConfig(paths.config_path);
          privacy_config_path_ = paths.config_path;
          const auto old_user_data = paths.user_data_root.parent_path() / "uno_2006_tu5";
          if (rex::cvar::GetFlagByName("user_data_root").empty() &&
              !std::filesystem::exists(paths.user_data_root, ec) &&
              std::filesystem::is_directory(old_user_data, ec)) {
            paths.user_data_root = old_user_data;
            if (rex::cvar::GetFlagByName("cache_root").empty()) paths.cache_root = old_user_data / "cache";
          }
          return;
        }
      }
      install_data_root_ = adjacent;
      if (rex::cvar::GetFlagByName("game_data_root").empty()) paths.game_data_root = prepared / "game";
      if (paths.update_data_root.empty()) paths.update_data_root = prepared / "update";
    }

    paths.user_data_root = install_data_root_ / "userdata";
    paths.cache_root = install_data_root_ / "cache";
    paths.metadata_root = install_data_root_ / "metadata";
    paths.config_path = install_data_root_ / "uno_2006.toml";
    PreserveLegacyConfig(paths.config_path);
    uno::RepairLauncherConfig(paths.config_path);
    privacy_config_path_ = paths.config_path;
    guide_data_dir_ = install_data_root_ / "guide";

    std::filesystem::create_directories(paths.user_data_root, ec);
    std::filesystem::create_directories(paths.cache_root, ec);
    std::filesystem::create_directories(paths.metadata_root, ec);
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    rexglue_guide::ConfigureFonts(atlas);
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    if (drawer) {
      main_menu_ = std::make_unique<uno::MainMenuDialog>(
          drawer, immediate_drawer(), live_config_path_.empty() ? privacy_config_path_ : live_config_path_);
    }
    rexglue_guide::Install(this, drawer, {
        .title_name = "UNO",
        .data_dir = guide_data_dir_,
        .immediate_drawer = immediate_drawer(),
        .player_for_controller = [](int controller) { return controller == 0 ? 0 : -1; },
        .build = UNO_TU5_BUILD_VERSION,
        .sign_in_description = "Sign in to play UNO online and add friends.",
    });
    InstallGameSettingsLink();
    uno::InstallProgressionMenu();
    uno::InstallCommunicationPrivacy(privacy_config_path_);
  }

  void OnGuestThreadExit(rex::system::XThread*) override {
    // The guest has finished. Match the window-close exit path: flushing
    // logs here avoids tearing down subsystems that still have guest workers.
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
    rex::kernel::xboxkrnl::StopUnoUsbCamHost();
#endif
    REXLOG_INFO("UNO title completed; exiting process.");
    rex::FlushLogging();
    std::_Exit(EXIT_SUCCESS);
  }

  void OnShutdown() override {
    uno::avatars::Stop();
    rexglue_guide::net::ShutdownUnoPeerFeatures();
    uno::SetCameraPreferenceTracking(false);
#if defined(UNO_LINUX_CAPTURE_BRIDGE) || defined(UNO_ANDROID_CAPTURE_BRIDGE)
    rex::kernel::xboxkrnl::StopUnoUsbCamHost();
#endif
    rexglue_guide::Shutdown();
    download_content_.Shutdown();
    main_menu_.reset();
    rl_ach_shutdown();
  }

  void OnPostSetup() override {
#if defined(UNO_ANDROID_PORT)
    uno::android_ui::InstallTvRemoteAssignment(runtime()->input_system());
#endif
#if defined(UNO_LINUX_CAPTURE_BRIDGE) || defined(UNO_ANDROID_CAPTURE_BRIDGE)
    rex::kernel::xboxkrnl::InitUnoUsbCamHost();
#endif
    const auto portrait_migration = uno::MigrateGamerpicDefault160r2(
        runtime()->kernel_state()->content_manager()->ResolveGameUserContentPath());
    uno::SetFreshGamerpicDefault(portrait_migration == uno::GamerpicMigration::kFresh);
    uno::LoadStartupSoundVolume(*runtime()->kernel_state());
    uno::InstallQuietMenuAnimation(*runtime());
    rl_ach_set_info(nullptr, UNO_TU5_BUILD_VERSION);
    rl_ach_init("x360", nullptr, nullptr);
    rexglue_guide::stats::ConfigureUnoLauncherLeaderboard(runtime()->user_data_root());
    uno::SetCommunityProgressRoot(runtime()->user_data_root());
    uno::SetProgressionRoot(runtime()->user_data_root());
    uno::recent_players::Store().SetRoot(runtime()->user_data_root());
    rexglue_guide::sessions::RegisterUnoMatchResult(uno::RecordSeasonResult);
    const auto root = install_data_root_.empty() ? runtime()->user_data_root() : install_data_root_;
    uno::avatars::SetRoot(root / "Avatars");
    download_content_.Install(root / "DLC", runtime()->cache_root(),
                              *runtime()->kernel_state()->content_manager(), runtime()->user_data_root());
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  // void OnConfigurePaths(rex::PathConfig& paths) override {}

 private:
  void InstallGameSettingsLink() {
    const auto bundle_env = rex::platform::env::get("UNO_SETTINGS_TOOL_ROOT");
    const auto bundle = bundle_env ? rex::to_path(*bundle_env) : std::filesystem::path{};
    const auto config = live_config_path_.empty() ? privacy_config_path_ : live_config_path_;
    const auto manifest = bundle.is_absolute() ? bundle / "recomplauncher.json" : std::filesystem::path{};
    auto settings = std::make_shared<uno::GuideSettingsMenu>(manifest, config, launcher_settings_);
    rexglue_guide::AddMenu({
        .id = "uno.my_avatars",
        .title = "My Avatars",
        .place = rexglue_guide::MenuPlace::kGamesRow,
        .build = uno::avatars::DrawMenu,
    });
    rexglue_guide::AddMenu({
        .id = "uno.game_settings",
        .title = "Game Settings",
        .place = rexglue_guide::MenuPlace::kSettingsRow,
        .build = [settings = std::move(settings)](rexglue_guide::Menu& menu) {
#if defined(UNO_ANDROID_PORT)
          menu.Page("Import content", [](rexglue_guide::Menu& contents) {
            contents.Text("Choose your own files with Android's file picker.");
            if (contents.Button("Import a DLC deck")) uno::android_ui::OpenImportPicker(1);
            if (contents.Button("Import an unpacked deck folder")) uno::android_ui::OpenImportPicker(4);
            if (contents.Button("Import a WAV track")) uno::android_ui::OpenImportPicker(2);
            if (contents.Button("Import a GLB avatar")) uno::android_ui::OpenImportPicker(3);
          });
#endif
          settings->Draw(menu);
        },
    });
  }

  bool launcher_settings_ = false;
  std::filesystem::path privacy_config_path_;
  std::filesystem::path live_config_path_;
  static void PreserveLegacyConfig(std::filesystem::path& config) {
    std::error_code ec;
    if (std::filesystem::exists(config, ec) || ec) return;
    const auto legacy = config.parent_path() / "uno_2006_tu5.toml";
    if (!std::filesystem::is_regular_file(legacy, ec)) return;
    std::filesystem::copy_file(legacy, config, std::filesystem::copy_options::skip_existing, ec);
    if (ec) config = legacy;
  }

  std::filesystem::path install_data_root_;
  std::filesystem::path guide_data_dir_;
  uno::DownloadContent download_content_;
  std::unique_ptr<uno::MainMenuDialog> main_menu_;
};

