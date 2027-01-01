// UNO 2.0: official 0.15 title lifecycle, isolated candidate.
#include <toml++/toml.hpp>
#include <vector>
#include <fstream>
#include "thirdparty/rexglue_guide/src/uno_cross_game.h"
#include "../thirdparty/rexglue_guide/lang/guide_lang.h"
#include <SDL3/SDL_locale.h>
#include <rex/app/title_app.h>
#include <rex/ui/ui_system.h>
#include <rex/platform/file.h>
#include <rex/xam/content_manager.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/log_category.h>
#include <rl_achievements.h>
#include "uno_main_menu.h"
#include "uno_steam_pointer015.h"
#include "uno_wii_runtime.h"
#include "uno_progression.h"
#include "uno_download_content.h"
#include "uno_avatars.h"
#include "uno_recent_players.h"
#include "thirdparty/rexglue_guide/src/live_stats.h"
#include "thirdparty/rexglue_guide/src/live_sessions.h"
#include "thirdparty/rexglue_guide/src/net.h"
#include <rexglue_guide/guide.h>
#include <rex/settings_registry.h>
#include <array>
#include <rex/string/text.h>
#include <cstdlib>
#include "uno_sdk015_paths.h"
#include "uno_legacy_settings015.h"
#include "uno_guide_settings015.h"
#include <string_view>
#include <utility>
#include "uno_2006_tu5_init.h"

#if !defined(UNO_ANDROID_PORT) && !defined(__ANDROID__)
#include <SDL3/SDL_video.h>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
inline std::pair<int,int> FitDesktop16x9(int width,int height) {
  // The SDK guest display API uses 12-bit dimensions (max 4095).
  const int units = std::min({width / 16, height / 9, 4095 / 16, 4095 / 9});
  if(width<=0||height<=0||units<54) return {0,0}; // minimum guest height 480
  return {16*units,9*units};
}
#endif

#if !defined(UNO_ANDROID_PORT) && !defined(__ANDROID__)
// Whether the window (or, fullscreen, the chosen screen) is 4:3 or narrower. Runs before the settings file and
// command line are applied, so it reads the few values it needs from both itself.
inline bool NarrowWindowAtStart(rex::SettingsRegistry& s, const std::filesystem::path& launcher_root) {
  std::vector<std::string> args;
#ifdef _WIN32
  int argc = 0;
  if (wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
    for (int i = 1; i < argc; ++i) args.push_back(rex::string::PathToUTF8(std::filesystem::path(argv[i])));
    LocalFree(argv);
  }
#else
  std::ifstream line("/proc/self/cmdline", std::ios::binary);
  for (std::string arg; std::getline(line, arg, '\0');) args.push_back(arg);
#endif
  const auto argument = [&](std::string_view key) -> std::string {
    const std::string lead = "--" + std::string(key) + "=";
    std::string found;
    for (const auto& arg : args)
      if (arg.starts_with(lead)) found = arg.substr(lead.size());
    return found;
  };
  auto file = rex::string::to_path(argument("app.config_file"));
  if (file.empty() && !launcher_root.empty()) file = launcher_root / "uno_2006-v2.toml";
  if (file.empty()) file = rex::platform::GetExecutableFolder() / "uno_2006-v2.toml";
  toml::table saved;
  try {
    std::ifstream in(file, std::ios::binary);
    if (in) saved = toml::parse(in);
  } catch (const toml::parse_error&) {
  }
  const auto value = [&](const char* key) -> std::string {
    if (auto given = argument(std::string("ui.") + key); !given.empty()) return given;
    for (const auto* node : {saved.get(std::string("ui.") + key), saved.at_path(std::string("ui.") + key).node()}) {
      if (!node) continue;
      if (const auto text = node->value_exact<std::string>()) return *text;
      if (const auto flag = node->value_exact<bool>()) return *flag ? "true" : "false";
      if (const auto number = node->value_exact<int64_t>()) return std::to_string(*number);
    }
    const auto setting = s.Find(std::string("ui.") + key);
    return setting ? setting.value()->GetText() : std::string();
  };
  int width = 0, height = 0;
  if (value("fullscreen") == "false") {
    width = std::atoi(value("window_width").c_str());
    height = std::atoi(value("window_height").c_str());
  } else if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const int chosen = std::atoi(value("monitor").c_str());
    const SDL_DisplayID display = displays && chosen > 0 && chosen <= count ? displays[chosen - 1]
                                                                             : SDL_GetPrimaryDisplay();
    if (const auto* mode = SDL_GetDesktopDisplayMode(display)) { width = mode->w; height = mode->h; }
    SDL_free(displays);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }
  return width > 0 && height > 0 && width * 2 <= height * 3;
}
#endif

class Uno2006Tu5App : public rex::app::TitleApp {
 public:
  Uno2006Tu5App() : TitleApp("uno_2006_tu5", GetRecompiledModule()) {}
 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& s) override {
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock, "kernel.license_mask", "1"));
    // Settings UNO no longer offers: locked, whatever an older version saved.
    (void)s.SetText(rex::SettingLayer::kLock,"gpu.d3d12.hdr","false");  // Windows-only setting
    (void)s.SetText(rex::SettingLayer::kLock,"gpu.d3d12.allow_tearing","true");  // Windows-only setting
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock,"gpu.vsync","true"));
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock,"gpu.xenos.swap_post_effect","none"));
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock,"gpu.resolution_scale_x","1"));
    REX_TRY_VOID(s.SetText(rex::SettingLayer::kLock,"gpu.resolution_scale_y","1"));
    (void)s.SetText(rex::SettingLayer::kLock,"uno.controller_deadzone_percent","0");

    REX_TRY_VOID(TitleApp::OnConfigure(s));
    if(!uno::RegisterMenuSettings() || !rexglue_guide::RegisterSettings())
      return rex::Err(rex::ErrorCategory::kConfig,"UNO 2.0 settings registration failed");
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
      launcher_root_=layout->root;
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
      {"ui.video_mode_width", "1280"},
      {"ui.video_mode_height", "720"},
      {"hid.guide_button", "true"}
    };
    for (const auto& [key,value] : values)
      REX_TRY_VOID(s.SetText(rex::SettingLayer::kTitle,key,value));
#if !defined(UNO_ANDROID_PORT) && !defined(__ANDROID__)
    // A 4:3 or 5:4 screen (or window) gets UNO's own 4:3 layout. The mode must
    // be standard definition and a little taller than 4:3: the game treats
    // any HD mode, or exactly 4:3, as widescreen and only squeezes its 16:9 picture.
    if(NarrowWindowAtStart(s, launcher_root_)){
      REX_TRY_VOID(s.SetText(rex::SettingLayer::kTitle,"ui.video_mode_width","956"));
      REX_TRY_VOID(s.SetText(rex::SettingLayer::kTitle,"ui.video_mode_height","719"));
    }
#endif
    if(!launcher_root_.empty()) {
      legacy_imported_=uno::legacy015::Import(s,launcher_root_/"uno_2006.toml",launcher_root_/"uno_2006-v2.toml",true);
    }else{
#ifdef _WIN32
      const auto* prior=_wgetenv(L"UNO_LEGACY_SETTINGS_FILE");const auto* next=_wgetenv(L"UNO_V2_SETTINGS_FILE");
#else
      const auto* prior=std::getenv("UNO_LEGACY_SETTINGS_FILE");const auto* next=std::getenv("UNO_V2_SETTINGS_FILE");
#endif
      if(prior&&next&&*prior&&*next)legacy_imported_=uno::legacy015::Import(s,std::filesystem::path(prior),std::filesystem::path(next));
    }
    if(legacy_imported_)REXSYS_INFO("UNO queued {} supported legacy preferences; old settings untouched",legacy_imported_);
    return rex::Ok();
  }
  rex::Result<void> OnInit() override {
    // The SDK loads file/env/CLI settings before OnInit. Only the untouched
    // display mode gets a title-layer default; never rewrite saved choices.
#if !defined(UNO_ANDROID_PORT) && !defined(__ANDROID__)
    if(!GetUI().IsHeadless()){
      const auto untouched=[](const char* key){
        const auto s=REX_SETTINGS().Find(key);
        return s && s.value()->GetLayer()<=rex::SettingLayer::kTitle;
      };
      // Render at the desktop's own size until the player chooses another.
      const auto size_setting=REX_SETTINGS().Find("uno.render_resolution");
      const bool automatic=size_setting&&size_setting.value()->GetText()=="auto";
      if(automatic||untouched("uno.render_resolution")){
        if(auto native=GetUI().GetNativeWindow();native&&native->sdl){
          const auto display=SDL_GetDisplayForWindow(static_cast<SDL_Window*>(native->sdl));
          if(const auto* mode=display?SDL_GetDesktopDisplayMode(display):nullptr){
            const int lines=static_cast<int>(mode->h*(mode->pixel_density>0?mode->pixel_density:1.0f));
            const char* size=lines>=4320?"8K":lines>=2880?"5K":lines>=2160?"4K":
                             lines>=1440?"1440p":lines>=1080?"1080p":"720p";
            REX_TRY_VOID(REX_SETTINGS().SetText(automatic?rex::SettingLayer::kRuntime:rex::SettingLayer::kTitle,
                "uno.render_resolution",size));
          }
        }
      }
      if(untouched("ui.resolution")&&untouched("ui.window_width")&&
         untouched("ui.window_height")&&untouched("ui.video_mode_width")&&
         untouched("ui.video_mode_height")){
        if(auto native=GetUI().GetNativeWindow();native&&native->sdl){
          const auto display=SDL_GetDisplayForWindow(static_cast<SDL_Window*>(native->sdl));
          if(display){
            if(const auto* mode=SDL_GetDesktopDisplayMode(display)){
              const auto [width,height]=FitDesktop16x9(mode->w,mode->h);
              if(width&&height)
                REX_TRY_VOID(REX_SETTINGS().SetText(rex::SettingLayer::kTitle,"ui.resolution",
                    std::to_string(width)+"x"+std::to_string(height)));
            }
          }
        }
      }
    }
#endif
    // RexLiveless owns achievement presentation. Keep the SDK registry,
    // unlock callbacks, and launcher achievement attribution untouched.
#ifdef _WIN32
    _putenv_s("REXGLUE_HIDE_BUILTIN_ACHIEVEMENT_TOAST","1");
#else
    setenv("REXGLUE_HIDE_BUILTIN_ACHIEVEMENT_TOAST","1",1);
#endif
#if defined(__linux__) && !defined(__ANDROID__)
    // Opt in before the GPU module constructs its presenter. Saved Off wins;
    // never enable headset tracking from inherited launcher environment.
    auto vr_setting=[](std::string_view name){auto v=REX_SETTINGS().Find(name);return v?v.value()->GetText():std::string{};};
    const auto mode=vr_setting("uno.vr_input_mode");
    const auto dwell=vr_setting("uno.vr_gaze_dwell_ms");
    setenv("UNO_VR_ENABLED",vr_setting("uno.vr_enabled")=="true"?"1":"0",1);
    setenv("UNO_VR_INPUT_MODE",mode=="hands"||mode=="gaze"?mode.c_str():"controllers",1);
    setenv("UNO_VR_GAZE_DWELL_MS",dwell.c_str(),1);
#endif
    if(const auto setting=REX_SETTINGS().Find("uno.wii_enabled");setting&&setting.value()->GetText()=="true"){
      SDL_SetHint("UNO_WII_EXPERIMENTAL","1");uno::wii::runtime::ConfigureSDL();
    }
    // The saved Language decides the Guide's language and which of UNO's own languages it loads.
    // "system" is the first language the system prefers; anything unsupported is English.
    {
      std::string code="system";
      if(const auto choice=REX_SETTINGS().Find("uno.language"))code=choice.value()->GetText();
      if(code=="system"){
        int count=0;
        SDL_Locale** locales=SDL_GetPreferredLocales(&count);
        code=locales&&count>0&&locales[0]->language?std::string(locales[0]->language):std::string("en");
        code=guide_lang::SystemCode(code,locales&&count>0&&locales[0]->country?locales[0]->country:"");
        SDL_free(locales);
      }
      guide_lang::SetLanguage(code);
      // XLanguage: 1 English ... 7 Korean, in the same order as the Guide's list.
      REX_TRY_VOID(REX_SETTINGS().SetText(rex::SettingLayer::kLock,"kernel.user_language",std::to_string(guide_lang::XboxLanguage())));
    }
    REX_TRY_VOID(TitleApp::OnInit());
    if(!GetUI().IsHeadless()) rexglue_guide::ConfigureFonts(&GetUI().GetFonts());
    return rex::Ok();
  }
  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    REX_TRY_VOID(TitleApp::OnTitleLaunch(title));
    auto path=[](std::string_view name){auto v=REX_SETTINGS().Find(name);return v?rex::string::to_path(v.value()->GetText()):std::filesystem::path{};};
    auto root=launcher_root_.empty()?path("app.root"):launcher_root_;
    auto user=path("app.user_root"), cache=path("app.cache_root"), cfg=path("app.config_file");
    if(root.empty())root=rex::platform::GetExecutableFolder();
    if(user.empty())user=root/"userdata";
    if(cache.empty())cache=root/"cache";
    if(cfg.empty())cfg=root/"uno_2006-v2.toml";
    if(!root.is_absolute()||!user.is_absolute()||!cache.is_absolute()||!cfg.is_absolute())return rex::Err(rex::ErrorCategory::kConfig,"UNO 2.0 needs absolute settings and user paths");
    if(legacy_imported_){std::error_code exists_error;if(!std::filesystem::exists(cfg,exists_error)&&!exists_error){
       if(!REX_SETTINGS().Save(cfg))REXSYS_WARN("UNO could not save migrated preferences; original kept");
    }legacy_imported_=0;}
    auto game=path("title.game_root");if(game.empty())game=path("game_data_root");
    if(!game.empty()){  // signed-out match gamerpic
#ifdef _WIN32
      _wputenv_s(L"UNO_GAME_ROOT",game.wstring().c_str());
#else
      setenv("UNO_GAME_ROOT",game.c_str(),1);
#endif
    }
    SDL_SetHint("UNO_WII_CALIBRATION_STORE",rex::string::PathToUTF8(root/"Controls").c_str());
    std::error_code ec;
    const auto profile=title.GetContentManager().ResolveGameUserContentPath();
    // Preserve the user's existing avatar/gamerpic preferences. Set default only for new native profiles.
    uno::SetFreshGamerpicDefault(!profile.empty()&&!std::filesystem::exists(profile/"63E83FFF",ec)&&!ec);
    uno::LoadStartupSoundVolume(title);
    uno::InstallQuietMenuAnimation(title);
    uno::InstallIntroSkip(title);
    uno::InstallCardShapes(title);
    rl_ach_set_info(nullptr,"2.5.0");rl_ach_init("x360",nullptr,nullptr);
    achievements_started_=true;
    rexglue_guide::stats::ConfigureUnoLauncherLeaderboard(user);
    uno::SetCommunityProgressRoot(user);uno::SetProgressionRoot(user,root/"ProgressionDevice.id");
    uno::recent_players::Store().SetRoot(user);
    rexglue_guide::sessions::RegisterUnoMatchResult(uno::RecordSeasonResult);
    uno::avatars::SetRoot(root/"Avatars");
#if defined(__linux__) && !defined(__ANDROID__)
    const auto dlc=launcher_root_.empty()?root/"DLC_Mods":root/"DLC";
#else
    const auto dlc=root/"DLC";
#endif
    download_content_.Install(dlc,cache,title.GetContentManager(),user);
    if(!GetUI().IsHeadless()) {
      uno::SetCameraPreferenceTracking(true);
      main_menu_=std::make_unique<uno::MainMenuDialog>(GetUI(),cfg);
      menu_guard_=GetUI().AddDialog(*main_menu_);
      rexglue_guide::Install(GetUI(),{.title_name="UNO",.data_dir=root/"guide",.on_quit=[this]{RequestShutdown();},
        .player_for_controller=[](int controller){return controller==0?0:-1;},.config_file=cfg,.build="2.5.0",
        .sign_in_description="Sign in to play UNO online and add friends."});
      rexglue_guide::AddMenu({.id="uno.my_avatars",.title="My Avatars",.place=rexglue_guide::MenuPlace::kGamesRow,.build=uno::avatars::DrawMenu});
      auto settings_menu=std::make_shared<uno::GuideSettings015>(cfg);
      rexglue_guide::AddMenu({.id="uno.game_settings",.title="Game Settings",.place=rexglue_guide::MenuPlace::kSettingsRow,.build=[settings_menu](rexglue_guide::Menu& m){settings_menu->Draw(m);}});
      uno::InstallProgressionMenu();uno::InstallCommunicationPrivacy(cfg);
      rexglue_guide::cross_game::RecordThisGame("584107F3","UNO");
    }
    return rex::Ok();
  }
  void OnTitleExit(rex::kernel::TitleExitReason reason) override {
    rexglue_guide::CancelTitleKeyboards();
    // Return to Arcade closes the game instead of showing "The title has exited".
    if(reason==rex::kernel::TitleExitReason::kNormalExit||reason==rex::kernel::TitleExitReason::kHardExit){RequestShutdown();return;}
    TitleApp::OnTitleExit(reason);
  }
  void OnStop() override {
    // Cancel outstanding asynchronous guest keyboard requests before the SDK stops guest threads.
    rexglue_guide::CancelTitleKeyboards();TitleApp::OnStop();
  }
  void OnTitleUnload(rex::kernel::TitleRuntime& title) override {
    uno::steam015::Shutdown();
    menu_guard_.Reset();main_menu_.reset();
    uno::avatars::Stop();rexglue_guide::net::ShutdownUnoPeerFeatures();uno::SetCameraPreferenceTracking(false);
    rexglue_guide::Shutdown();download_content_.Shutdown();
    if(achievements_started_){rl_ach_shutdown();achievements_started_=false;}
    TitleApp::OnTitleUnload(title);
  }
 private:
  std::filesystem::path launcher_root_;
  uno::DownloadContent download_content_;
  std::unique_ptr<uno::MainMenuDialog> main_menu_;
  rex::ScopeGuard menu_guard_;
  size_t legacy_imported_=0;
  bool achievements_started_=false;

};
REX_TITLE_APP(Uno2006Tu5App)





