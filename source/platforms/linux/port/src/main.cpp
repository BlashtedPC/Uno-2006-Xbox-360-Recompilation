// UNO 2.0: official 0.15 title lifecycle, isolated candidate.
#include <rex/app/title_app.h>
#include <rex/settings_registry.h>
#include <array>
#include <rex/string/text.h>
#include <cstdlib>
#include "uno_sdk015_paths.h"
#include <string_view>
#include <utility>
#include "generated/default/uno_2006_tu5_init.h"

class Uno2006Tu5App : public rex::app::TitleApp {
 public:
  Uno2006Tu5App() : TitleApp("uno_2006_tu5", GetRecompiledModule()) {}
 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& s) override {
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock, "kernel.license_mask", "1"));

    REX_TRY_VOID(TitleApp::OnConfigure(s));
    // Launcher policy: preserve its existing save/cache/metadata roots, but
    // read/write a distinct 2.0 settings file. Migration of legacy settings
    // will be a separate validated operation. Never move the current profile.
#ifdef _WIN32
    const auto* data = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const auto* data = std::getenv("RECOMPLAUNCHER_DATA");
#endif
    if (data && *data) {
      const auto layout = uno::sdk015::LauncherLayout(std::filesystem::path(data));
      if (!layout) return rex::Err(rex::ErrorCategory::kConfig, "RECOMPLAUNCHER_DATA must identify an absolute directory, not a drive root");
      const std::pair<std::string_view,std::filesystem::path> paths[]{
        {"app.root",layout->root}, {"app.config_file",layout->config},
        {"app.user_root",layout->saves}, {"app.cache_root",layout->cache},
        {"title.metadata_root",layout->metadata}
      };
      for (const auto& [key,value] : paths)
        REX_TRY_VOID(s.SetText(rex::SettingLayer::kTitle,key,rex::string::PathToUTF8(value)));
    }
    // Title defaults, never override explicit config/env/CLI layers.
    // No entitlement override. Unknown 0.10 cvars are deliberately not copied.
    constexpr std::pair<std::string_view,std::string_view> values[]{
      {"gpu.xenos.swap_post_effect", "fxaa"},
      {"gpu.anisotropic_override", "-1"},
      {"hid.mnk_mode", "true"},
      {"hid.keybind_a", "Space"},
      {"hid.keybind_b", "R,Backspace"},
      {"hid.keybind_x", "U"},
      {"hid.keybind_y", "H"},
      {"hid.keybind_start", "Escape"},
      {"ui.video_mode_refresh_rate", "60.0"},
      {"hid.guide_button", "true"}
    };
    for (const auto& [key,value] : values)
      REX_TRY_VOID(s.SetText(rex::SettingLayer::kTitle,key,value));
    return rex::Ok();
  }
};
REX_TITLE_APP(Uno2006Tu5App)

