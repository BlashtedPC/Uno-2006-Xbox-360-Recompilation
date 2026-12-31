#include "../thirdparty/rexglue_guide/lang/guide_lang.h"
#include "../thirdparty/rexglue_guide/lang/guide_text.h"
#include <string>
#include "uno_clock.h"
#include "uno_key_layout.h"
#include "discord_desktop.h"
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
#include <thread>
#if defined(__ANDROID__)
#include <jni.h>
#include "discord_android_lifecycle.h"
#endif
#endif
#include "uno_credit_text.h"
#include "uno_fact_rotation.h"
#include "../thirdparty/rexglue_guide/src/live_sessions.h"
#include "uno_main_menu.h"
#include "uno_cosmetic_art.h"
#include "uno_card_counter.h"
#include "uno_turn_clock.h"
#if defined(UNO_ANDROID_PORT)
#include "uno_android_guide_button.h"
#include "uno_android_tutorial.h"
#include "uno_match_perf.h"
#include "uno_android_perf_state.h"
#include "uno_device_sample_queue.h"
#include "uno_android_boot_ready.h"
#endif
#include "uno_streamer_server.h"
#include "uno_lightbar_windows.h"
#include "uno_fps_counter.h"
#include "uno_avatars.h"
#include "uno_avatar_preferences.h"
#include "uno_custom_music.h"
#include "thirdparty/rexglue_guide/src/live_sessions.h"
#include "uno_progression.h"
#include "uno_country_flags.h"
#include "thirdparty/rexglue_guide/src/image.h"
#include "thirdparty/rexglue_guide/src/guest.h"
#include "thirdparty/rexglue_guide/src/input.h"
#include "thirdparty/rexglue_guide/src/live.h"
#include "thirdparty/rexglue_guide/src/net.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <ctime>
#include <fstream>
#include <limits>
#include <mutex>
#include <filesystem>
#include <optional>
#include <numeric>
#include <random>
#include <regex>
#include <span>
#include <string_view>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <imgui.h>
#include <SDL3/SDL_gamepad.h>
#if defined(UNO_ANDROID_PORT)
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_thread.h>
#include "uno_android_hud_insets.h"
#include "uno_android_daily_notes.h"
#include "uno_android_imports.h"
#include <sstream>
#endif
#include <rl_achievements.h>
#include <rex/settings_registry.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/object/object_pin.h>
#include <rex/xam/achievement_manager.h>
#include <rex/logging/log_category.h>
#include <rex/platform/file.h>
#include <rex/ppc/hook.h>
#include <rex/memory/endian.h>
#include "uno_native_access015.h"
#include "uno_camera015.h"
#include "uno_steam_pointer015.h"
#include "uno_wii_runtime.h"







#include <rex/ui/window.h>
#include <rexglue_guide/guide.h>

// Paths as UTF-8: path.string() throws on Windows for names outside the code page.
#ifndef UNO_PATH_UTF8
#define UNO_PATH_UTF8
inline std::string PathUtf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}
#endif

namespace uno::menu015 {
class MenuSettings final: public rex::SettingOwner {
 public:
  MenuSettings():SettingOwner("uno"){}
  REX_SETTING(bool, show_cosmetics,true,"Display earned cosmetics");
  REX_SETTING(bool, show_other_avatars,true,"Display compatible avatar portraits");
  REX_SETTING(bool, hide_remote_video,false,"Disable receiving webcam video from other players");
  REX_SETTING(std::string, render_resolution,"720p","Render resolution: 720p, 1080p, 1440p, 4K, 5K or 8K");
  REX_SETTING(std::string, language,"system","Language: system, en, ja, de, fr, es, it, ko, pt, zh, tr or another column code of guide_lang.tsv");
  REX_SETTING(bool, video_chat,false,"Allow webcam preview and video chat");
  REX_SETTING(bool, video_friends_only,false,"Limit webcam video to RexLiveless friends");
  REX_SETTING(int32_t, controller_deadzone_percent,0,"Controller left-stick deadzone (%)",rex::Range{0,99});
  REX_SETTING(bool, gamecube_enabled,true,"Enable compatible GameCube USB adapter and WaveBird ports",rex::kRequiresRestart);
  REX_SETTING(bool, wii_enabled,true,"Enable Wii Remote and optional IR pointing",rex::kRequiresRestart);
  REX_SETTING(bool, card_lightbar,true,"Match PS4 and PS5 light bars to selected card");
  REX_SETTING(bool, show_fps,true,"Show frame rate next to clock");
  REX_SETTING(bool, show_clock,true,"Show Clock");
  REX_SETTING(bool, show_ticker,true,"Show Daily Ticker");
  REX_SETTING(bool, show_active_matches,true,"Show Active Matches");
  REX_SETTING(bool, show_welcome,true,"Show Welcome Message");
  REX_SETTING(bool, show_credits,true,"Show Credits");
  REX_SETTING(bool, show_weekend_challenge,true,"Show Weekend Challenge");
  REX_SETTING(bool, show_seasonal_challenge,true,"Show Seasonal Challenge");
  REX_SETTING(bool, show_unlock_notices,true,"Show Unlock Notifications");
  REX_SETTING(bool, card_counter,false,"Show local hand count during a match");
  REX_SETTING(bool, skip_intro,false,"Skip Intro Videos",rex::kRequiresRestart);
  REX_SETTING(bool, card_shapes,false,"Card Shapes",rex::kRequiresRestart);
  REX_SETTING(bool, discord_presence,true,"Share only coarse UNO activity with Discord");
  REX_SETTING(std::string, lobby_start_key,"Enter","Start game in lobby");
  REX_SETTING(std::string, steam_trackpad,"auto","Steam trackpad mouse route: auto, steam-input, native-left, native-right");
};
MenuSettings settings;
std::string Name(std::string_view old){
 if(old.starts_with("uno_"))return "uno."+std::string(old.substr(4));
 if(old=="input_backend")return "hid.drivers";
 if(old.starts_with("keybind_")||old=="mnk_mouse")return "hid."+std::string(old);
 return std::string(old);
}
std::string Text(std::string_view old){auto f=REX_SETTINGS().Find(Name(old));return f?f.value()->GetText():std::string{};}
bool Editable(std::string_view old){auto f=REX_SETTINGS().Find(Name(old));if(!f)return false;auto* v=f.value();return !v->IsFrozen()&&v->GetLayer()!=rex::SettingLayer::kEnvironment&&v->GetLayer()!=rex::SettingLayer::kCommandLine;}
bool Set(std::string_view old,std::string_view value){return Editable(old)&&bool(REX_SETTINGS().SetText(Name(old),value));}
// The title-local SDL webcam bridge remains off until the player opts in.
std::atomic_bool lobby_controls{false};
bool CaptureDriverAvailable(){return uno::camera015::IsUsbCamHostDeviceAvailable();}
}
namespace uno { bool RegisterMenuSettings() {
  auto registered=REX_SETTINGS().Register(menu015::settings);
  return bool(registered)||bool(REX_SETTINGS().Find("uno.show_cosmetics"));
} }
// After the game's native VdSwap call, never count Android/UI redraws.
void uno_note_guest_frame() {
  uno::guest_frame_count.fetch_add(1, std::memory_order_relaxed);
}

namespace uno {
namespace {
#if defined(UNO_ANDROID_PORT)
std::atomic<uint64_t> g_android_perf_focus_epoch{1};
#endif
// Set when the window loses focus; a single-player hand then pauses.
std::atomic_bool g_pause_wanted{false};

// The TU5 scene manager writes the current scene at 0x9242E404.
constexpr uint32_t kActiveScene = 0x9242E404;
constexpr uint32_t kMainMenuVtable = 0x9205E640;
constexpr uint32_t kHelpOptionsVtable = 0x9205E708;
constexpr uint32_t kLeaderboardsVtable = 0x9205E798;
constexpr uint32_t kPlayerStatsVtable = 0x9205E808;
constexpr uint32_t kAboutVtable = 0x9205E878;
constexpr uint32_t kCreditsVtable = 0x9205E8E8;
constexpr uint32_t kHowToPlayVtable = 0x9205E958;
constexpr uint32_t kPlayerSettingsVtable = 0x9205E9C8;
constexpr uint32_t kMultiplayerVtable = 0x9205EA50;
constexpr uint32_t kPlayerMatchVtable = 0x9205EAC0;
constexpr uint32_t kQuickMatchVtable = 0x9205EB30;
constexpr uint32_t kGameConnectVtable = 0x9205EBE0;
constexpr uint32_t kGameExitVtable = 0x9205EC90;
constexpr uint32_t kGameFilterVtable = 0x9205ED00;
constexpr uint32_t kGameListVtable = 0x9205EDE8;
constexpr uint32_t kGameLobbyVtable = 0x9205EEA0;
constexpr uint32_t kGameRulesVtable = 0x9205EF50;
constexpr uint32_t kGameModeVtable = 0x9205EFC0;
constexpr uint32_t kThemeDecksVtable = 0x9205F420;
constexpr uint32_t kMatchVtable = 0x9205F0E0;
constexpr uint32_t kPauseMenuVtable = 0x9205F168;
constexpr uint32_t kCommandCardsVtable = 0x9205ED70;
constexpr uint32_t kGameSummaryVtable = 0x9205F238;
constexpr uint32_t kRoundSummaryVtable = 0x9205F370;
constexpr uint32_t kPartyConfirmVtable = 0x9205F4A8;
std::atomic_bool g_local_native_timer{false};
#if defined(UNO_ANDROID_PORT)
// This uses only established stock TU5 scene IDs. The guest pointer key is
// the stronger match check; do not present a Pause action during transitions.
// Round summary is a verified display-only native menu (no pointer layout).
enum class TouchScene { hidden, menu, match };
constexpr TouchScene ClassifyAndroidTouchScene(uint32_t display,uint64_t pointer) {
  const auto pointer_kind=uint32_t(pointer>>32);
  if(pointer&&pointer_kind!=display)return TouchScene::hidden;
  if(display==kMatchVtable)
    return pointer&&uint32_t(pointer)?TouchScene::match:TouchScene::hidden;
  switch(display) {
    case kRoundSummaryVtable: return TouchScene::menu;
    case kMainMenuVtable: case kHelpOptionsVtable: case kLeaderboardsVtable:
    case kPlayerStatsVtable: case kAboutVtable: case kCreditsVtable:
    case kHowToPlayVtable: case kPlayerSettingsVtable: case kMultiplayerVtable:
    case kPlayerMatchVtable: case kQuickMatchVtable: case kGameConnectVtable:
    case kGameExitVtable: case kGameFilterVtable: case kGameListVtable:
    case kGameLobbyVtable: case kGameRulesVtable: case kGameModeVtable:
    case kThemeDecksVtable: case kPauseMenuVtable: case kCommandCardsVtable:
    case kGameSummaryVtable:
      return pointer&&uint32_t(pointer)?TouchScene::menu:TouchScene::hidden;
    // Party confirmation owns Yes/No input; unknown/loading/intro excluded.
    default:return TouchScene::hidden;
  }
}
#endif
constexpr uint32_t kGetFocus = 0x921D36B0;
constexpr uint32_t kSetFocus = 0x921D7210;
constexpr uint32_t kContainsElement = 0x921D4730;
constexpr uint32_t kGetElementPosition = 0x921D4310;
constexpr uint32_t kFindElement = 0x921D45A0;
constexpr uint32_t kInitGetShowMessage = 0x921D5178;
constexpr uint32_t kSendXuiMessage = 0x921CB9A8;
constexpr uint32_t kMainMenuPress = 0x920A2910;
constexpr uint32_t kGetListSelection = 0x920983F0;
constexpr uint32_t kSetListSelection = 0x921E0C38;
constexpr uint32_t kDefaultFocus = 255;
constexpr uint32_t kActiveMenuUser = 0x923EDF44;

struct MenuRow {
  int left;
  int top;
  int right;
  int bottom;
  uint32_t field_offset;
  bool focusable = true;
  int list_index = -1;
  uint32_t press_field = 0;
};

// Bounds of the native controls in a 960x540 viewport and their XUI handle fields.
constexpr std::array<MenuRow, 7> kMenuRows{{
    {216, 149, 548, 184, 76}, {201, 185, 517, 224, 80}, {175, 244, 502, 282, 84},
    {162, 284, 475, 324, 88}, {154, 325, 467, 363, 92}, {153, 364, 464, 403, 96},
    {161, 404, 475, 444, 100},
}};
constexpr std::array<MenuRow, 6> kHelpOptionsRows{{
    {220, 140, 551, 178, 80}, {207, 178, 520, 215, 84}, {186, 215, 506, 255, 88},
    {168, 255, 487, 294, 92}, {157, 294, 475, 334, 96}, {172, 470, 252, 505, 100, false},
}};
// The stock Camera/Player Settings scene uses one Enable command (field 100)
 // operating on the currently focused portrait row (scene + 132).
constexpr std::array<MenuRow, 5> kPlayerSettingsRows{{
    {210, 215, 478, 279, 120, true, -1, 100},
    {210, 280, 478, 345, 124, true, -1, 100},
    {210, 346, 478, 414, 96, true, -1, 100},
    {552, 450, 730, 490, 76, false},
    {198, 450, 308, 490, 84, false},
}};
constexpr std::array<uint32_t, 4> kPlayerSettingsExtraFocus{76,84,100,108};
constexpr std::array<MenuRow, 4> kGameModeRows{{
    {204, 164, 543, 204, 84}, {186, 214, 506, 254, 88}, {164, 268, 480, 308, 92},
    {172, 470, 252, 505, 104, false},
}};
constexpr std::array<MenuRow, 5> kMultiplayerRows{{
    {238, 129, 554, 167, 104}, {189, 188, 526, 224, 80}, {175, 244, 502, 282, 76},
    {171, 353, 408, 383, 92, false}, {172, 470, 252, 505, 88, false},
}};
constexpr std::array<MenuRow, 4> kPlayerMatchRows{{
    {195, 178, 533, 214, 76}, {173, 245, 501, 280, 80}, {156, 312, 478, 348, 84},
    {172, 470, 252, 505, 88, false},
}};
constexpr uint32_t kDeckListField = 76;
// UNO exposes the standard deck and, when enabled, one additional pack.
constexpr std::array<MenuRow, 5> kThemeDeckRows{{
    {161, 172, 544, 211, kDeckListField, true, 0},
    {161, 221, 499, 261, kDeckListField, true, 1},
    {172, 442, 373, 473, 80, false},
    {172, 473, 252, 505, 84, false},
    {291, 473, 387, 505, kDeckListField, false},
}};

// The command cards dialog uses hotkey actions and leaves focus in the match scene.
constexpr std::array<MenuRow, 2> kCommandCardsRows{{
    {585, 432, 712, 471, 76, false}, {208, 432, 425, 471, 80, false},
}};

constexpr std::array<MenuRow, 6> kPauseMenuRows{{
    {294, 169, 667, 207, 76}, {294, 214, 667, 252, 80}, {294, 259, 667, 295, 84},
    {294, 304, 667, 340, 88}, {294, 349, 667, 385, 92}, {330, 400, 429, 432, 96, false},
}};

struct MenuLayout {
  uint32_t press_handler;
  std::span<const MenuRow> rows;
  bool focus_by_user = false;
  std::span<const uint32_t> extra_focus_fields{};
  uint32_t list_field = 0;
  bool uses_focus = true;
};
constexpr std::array<uint32_t, 2> kVolumeSliderFields{104, 108};
constexpr MenuLayout kMainMenuLayout{kMainMenuPress, kMenuRows};
constexpr MenuLayout kHelpOptionsLayout{0x920A0A28, kHelpOptionsRows, true, kVolumeSliderFields};
constexpr MenuLayout kGameModeLayout{0x9209F088, kGameModeRows, true};
constexpr MenuLayout kPlayerSettingsLayout{0x92096F70, kPlayerSettingsRows, true, kPlayerSettingsExtraFocus};
constexpr MenuLayout kMultiplayerLayout{0x920A41D8, kMultiplayerRows, true};
constexpr MenuLayout kPlayerMatchLayout{0x920A4660, kPlayerMatchRows, true};
constexpr MenuLayout kThemeDecksLayout{0x920A6B50, kThemeDeckRows, true, {}, kDeckListField};

constexpr MenuLayout kCommandCardsLayout{0x92098598, kCommandCardsRows, true, {}, 0, false};

constexpr MenuLayout kPauseMenuLayout{0x9209CC70, kPauseMenuRows, true};

const MenuLayout* LayoutFor(uint32_t vtable) {
  switch (vtable) {
    case kMainMenuVtable:
      return &kMainMenuLayout;
    case kHelpOptionsVtable:
      return &kHelpOptionsLayout;
    case kGameModeVtable:
      return &kGameModeLayout;
    case kPlayerSettingsVtable:
      return &kPlayerSettingsLayout;
    case kMultiplayerVtable:
      return &kMultiplayerLayout;
    case kPlayerMatchVtable:
      return &kPlayerMatchLayout;
    case kPauseMenuVtable:
      return &kPauseMenuLayout;
    case kCommandCardsVtable:
      return &kCommandCardsLayout;
    case kThemeDecksVtable:
      return &kThemeDecksLayout;
    default:
      return nullptr;
  }
}

// Publish the scene address and its vtable together across the UI and guest threads.
std::atomic<uint64_t> g_pointer_scene{0};
std::atomic<uint32_t> g_display_scene{0};
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
std::atomic<uint64_t> g_discord_activity{discord::PackActivity(discord::Scene::unknown)};
#if defined(__ANDROID__)
discord::AndroidPresenceReady g_discord_android_ready;
#endif
#endif
std::atomic<uint64_t> g_how_controls_scene{0};
using MenuPromptPositions = std::array<std::optional<ImVec2>, 6>;
struct NativeMenuPrompts {
  uint32_t scene = 0;
  uint32_t vtable = 0;
  MenuPromptPositions positions;
  std::chrono::steady_clock::time_point refresh;
  std::array<uint32_t, 6> handles{};
  ImVec2 stats_portrait_size{};
  bool settings_preview_visible = false;
};
struct NativePointerTap {
  uint64_t scene = 0;
  size_t index = 0;
  bool keyboard_back = false;
  uint32_t summary_touch_handle=0;
};
NativePointerTap g_native_pointer_tap;
std::mutex g_native_prompt_mutex;
NativeMenuPrompts g_native_prompts;
// A clicked or tapped prompt or card reaches the title as the controller
// buttons it stands for: the scene's own press handler ignores most of them.
struct PromptKeys {
  uint64_t scene = 0;
  uint32_t user = 0;
  std::vector<uint16_t> keys;  // XINPUT virtual keys, pressed in order
  size_t next = 0;
  bool release = false;
  std::chrono::steady_clock::time_point expires{};
  bool through_guide = false;  // the pause press is delivered behind an open Guide
};
PromptKeys g_prompt_keys;  // g_native_prompt_mutex
constexpr bool IsSummaryScene(uint32_t v) {
  return v == kRoundSummaryVtable || v == kGameSummaryVtable;
}
constexpr bool PulsesPrompts(uint32_t v) {
  return v == kGameListVtable || v == kGameLobbyVtable ||
         v == kRoundSummaryVtable || v == kGameSummaryVtable;
}
enum class CameraPrompts { kHidden, kZoom, kAdjustView, kAdjustViewAndPreview };
std::atomic<CameraPrompts> g_camera_prompts{CameraPrompts::kHidden};
std::mutex g_pointer_mutex;
struct MenuPointer {
  uint64_t scene = 0;
  size_t row = 0;
  bool pressed = false;
};
MenuPointer g_menu_pointer;
struct PlayerMatchPointerLayout {
  uint64_t scene = 0;
  std::array<MenuRow, kPlayerMatchRows.size()> rows = kPlayerMatchRows;
};
std::mutex g_player_match_pointer_mutex;
PlayerMatchPointerLayout g_player_match_pointer;

void ObservePlayerMatchPointer(uno::native015::Runtime& kernel, uint64_t key) {
  const bool active = (key >> 32) == kPlayerMatchVtable;
  static auto next_check = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  {
    std::lock_guard lock(g_player_match_pointer_mutex);
    if (!active) {
      if (g_player_match_pointer.scene) g_player_match_pointer = {};
      return;
    }
    if (g_player_match_pointer.scene == key && now < next_check) return;
  }
  next_check = now + std::chrono::milliseconds(150);
  PlayerMatchPointerLayout next{key};
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  constexpr uint32_t kGetExtent = 0x9209CA90;
  if (!dispatcher->GetFunction(kGetElementPosition) || !dispatcher->GetFunction(kGetExtent)) return;
  auto* state = thread;
  const auto read = [&](uint32_t address) {
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address));
  };
  if (const auto scratch = memory->SystemHeapAlloc(8)) {
    const auto pair = [&] {
      const auto* mem = memory->TranslateVirtual(scratch);
      return ImVec2{rex::memory::load_and_swap<float>(mem),
                    rex::memory::load_and_swap<float>(mem + 4)};
    };
    const uint32_t scene = uint32_t(key);
    for (auto& row : next.rows) {
      const auto button = read(scene + row.field_offset);
      if (!button) continue;
      uint64_t position[] = {button, scratch};
      if (int32_t(dispatcher->ExecuteTrap(state, kGetElementPosition, position, 2)) < 0) continue;
      const auto loc = pair();
      uint64_t extent[] = {button, scratch, scratch + 4};
      if (int32_t(dispatcher->ExecuteTrap(state, kGetExtent, extent, 3)) < 0) continue;
      const auto size = pair();
      // XUI stage coordinates; reject placeholders and uninitialized controls.
      if (!(loc.x >= 0 && loc.y >= 0 && size.x >= 16 && size.y >= 12 &&
            size.x <= 600 && size.y <= 96 && loc.x + size.x <= 1280 && loc.y + size.y <= 720))
        continue;
      row.left = std::max(0, int(loc.x * .75f) - 12);
      row.right = std::min(960, int((loc.x + size.x) * .75f) + (row.focusable ? 12 : 55));
      row.top = std::max(0, int(loc.y * .75f) - 7);
      row.bottom = std::min(540, int((loc.y + size.y) * .75f) + 7);
    }
    memory->SystemHeapFree(scratch);
  }
  std::lock_guard lock(g_player_match_pointer_mutex);
  g_player_match_pointer = next;
}

std::optional<size_t> FindPlayerMatchRow(
    const std::array<MenuRow, kPlayerMatchRows.size()>& rows, float x, float y, bool clicked) {
  std::optional<size_t> pick;
  float best = 1000.f;
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto& row = rows[i];
    if ((!clicked && !row.focusable) || x < row.left || x >= row.right ||
        y < row.top || y >= row.bottom) continue;
    const float distance = std::abs(y - .5f * (row.top + row.bottom));
    if (distance < best) { pick = i; best = distance; }
  }
  return pick;
}

struct MatchPointer {
  uint64_t scene = 0;
  float x = 0;
  float y = 0;
  bool pressed = false;
};
MatchPointer g_match_pointer;

// A first click during the stock opening animation is committed when ready.
struct PendingMouseColor {
  MatchPointer pointer;
  std::chrono::steady_clock::time_point expires;
};
PendingMouseColor g_pending_mouse_color;

std::optional<uint32_t> MatchColorDirection(float x, float y, float origin_x,
                                           float origin_y, float scale_x, float scale_y) {
  if (scale_x <= 0 || scale_y <= 0) return std::nullopt;
  // Convert the stage point to the ColorSelector's local artwork coordinates.
  const float dx = (x - origin_x) * 100 / scale_x - 143;
  const float dy = (y - origin_y) * 100 / scale_y - 145;
  const float radius2 = dx * dx + dy * dy;
  if (!(radius2 >= 30 * 30 && radius2 <= 139 * 139)) return std::nullopt;
  return std::abs(dx) > std::abs(dy) ? (dx < 0 ? 5u : 6u) : (dy < 0 ? 3u : 4u);
}

// TU5's match scene sends XInput A to the board as action 15.
constexpr uint32_t kMatchBoard = 0x92431D2C;
constexpr uint32_t kSelectMatchCard = 0x920C1038;
constexpr uint32_t kMatchAction = 0x920BD648;
constexpr uint32_t kPlayCardAction = 15;
constexpr uint32_t kReadFlashString = 0x92084390;
constexpr uint32_t kReleaseGuestString = 0x92082730;
constexpr uint32_t kSelectedCardOffset = 1596;

struct HandLightCapture {
  uint32_t board = 0, index = UINT32_MAX, count = 0;
  std::array<int,108> colors{};
};
thread_local HandLightCapture* g_hand_light_capture = nullptr;
std::mutex g_hand_light_mutex;
std::atomic<bool> g_hand_light_demand{false};
HandLightCapture g_last_hand_light;
int g_hand_light_rgb = -1;
uint64_t g_hand_light_scene = 0;
std::chrono::steady_clock::time_point g_hand_light_at;



class FlashProperties {
 public:
  FlashProperties(uno::native015::Runtime& kernel, uint32_t flash)
      : memory_(kernel), dispatcher_(kernel), flash_(flash) {
    if (auto* thread = uno::native015::ThreadState::Get()) {
      state_ = thread;
      scratch_ = memory_->SystemHeapAlloc(256);
    }
  }

  FlashProperties(const FlashProperties&) = delete;
  FlashProperties& operator=(const FlashProperties&) = delete;

  ~FlashProperties() {
    if (scratch_) memory_->SystemHeapFree(scratch_);
  }

  explicit operator bool() const { return scratch_ != 0; }

  std::string Read(std::string_view path) const {
    if (path.size() >= (256 - 32) / 2) return {};
    const auto word = [&](uint32_t address) {
      return rex::memory::load_and_swap<uint32_t>(memory_->TranslateVirtual(address));
    };
    auto* input = memory_->TranslateVirtual(scratch_ + 32);
    for (unsigned char ch : path) {
      rex::memory::store_and_swap<uint16_t>(input, ch);
      input += 2;
    }
    rex::memory::store_and_swap<uint16_t>(input, 0);
    uint64_t args[] = {scratch_, flash_, scratch_ + 32};
    dispatcher_->ExecuteTrap(state_, kReadFlashString, args, 3);

    // The guest wide-string object stores short values inline.
    const auto data = word(scratch_ + 24) < 8 ? scratch_ + 4 : word(scratch_ + 4);
    std::string value;
    for (uint32_t i = 0; i < std::min(word(scratch_ + 20), 24u); ++i) {
      value += static_cast<char>(
          rex::memory::load_and_swap<uint16_t>(memory_->TranslateVirtual(data + 2 * i)));
    }
    uint64_t release[] = {scratch_, 1, 0};
    dispatcher_->ExecuteTrap(state_, kReleaseGuestString, release, 3);
    return value;
  }

  std::optional<float> Number(std::string_view path) const {
    const auto value = Read(path);
    float result = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(result)) {
      return std::nullopt;
    }
    return result;
  }

 private:
  uno::native015::Memory memory_;
  uno::native015::Dispatcher dispatcher_;
  uno::native015::ThreadState* state_ = nullptr;
  uint32_t flash_;
  uint32_t scratch_ = 0;
};

using MatchPromptPositions = std::array<std::optional<ImVec2>, 4>;
std::mutex g_match_prompt_mutex;
MatchPromptPositions g_match_prompt_positions;
struct MatchGamerpic {
  std::optional<ImVec2> corner;
  std::string gamertag;
  float name_width = 0;
  bool picture_visible = false;
  bool video = false;  // the game is showing webcam video in this tile
};
std::array<MatchGamerpic, 4> g_match_gamerpics;
uint32_t g_match_local_seat = 4;
std::chrono::steady_clock::time_point g_match_gamerpic_refresh;
std::atomic<avatars::Mode> g_portrait_mode{avatars::Mode::kGamerpic};
std::atomic<bool> g_fresh_gamerpic_default{false};
std::atomic<bool> g_camera_portrait_active{false};
uint64_t g_match_prompt_scene = 0;
std::chrono::steady_clock::time_point g_match_prompt_refresh;

std::optional<CardCounterSample> g_card_counter;
std::optional<turn_clock::Sample> g_match_turn_clock;
std::mutex g_card_counter_mutex;
void ObserveCardCounter(FlashProperties& properties,uint64_t scene,std::chrono::steady_clock::time_point now) {
  std::optional<CardCounterSample> next;
  if (uno::menu015::Text("uno_card_counter")=="true" && properties.Read("_root.PlayerHand0._visible")=="true" &&
      properties.Read("_root.DrawDeck._visible")=="true" && properties.Read("_root.ColorSelector.Active")!="true") {
    const auto n=properties.Number("_root.PlayerHand0.ActualHandSize");
    const auto deck=properties.Number("_root.DrawDeck._x");
    const auto hand=properties.Number("_root.PlayerHand0._x");
    if(n&&deck&&hand&&std::isfinite(*n)&&*n>=1&&*n<=108&&std::floor(*n)==*n) {
      const auto first=properties.Number("_root.PlayerHand0.Card0._x");
      const auto last=properties.Number("_root.PlayerHand0.Card"+std::to_string(static_cast<unsigned>(*n)-1)+"._x");
      if(first&&last){
        const float x=std::min(1228.f,static_cast<float>(*hand+std::max(*first,*last))+40.f);
        next=CardCounterSample{scene,static_cast<unsigned>(*n),x,x+40.f,now};
      }
    }
  }
  std::lock_guard lock(g_card_counter_mutex);g_card_counter=next;
}
void ObserveHandLight(FlashProperties& properties, uint32_t board, uint32_t index,
                      uint64_t scene, std::chrono::steady_clock::time_point now) {
  if (!g_hand_light_demand.load(std::memory_order_acquire)) return;
  const auto count = properties.Number("_root.PlayerHand0.ActualHandSize");
  const auto selected = properties.Number("_root.PlayerHand0.SelectedCard");
  const bool valid = count && selected && index < 108 && *selected == float(index) &&
      properties.Read("_root.PlayerHand0.IsMyTurn") == "true" &&
      properties.Read("_root.DiscardPile.AnimationLocked") == "false" &&
      properties.Read("_root.ColorSelector.Active") != "true" &&
      properties.Read("_root.PlayerHand0.Card" + std::to_string(index) + ".InHand") == "true";
  constexpr std::array colors{0xFFBE00, 0xFF1414, 0x1860FF, 0x18E630};
  std::lock_guard lock(g_hand_light_mutex);
  g_hand_light_rgb = -1;
  if (valid && g_last_hand_light.board == board && g_last_hand_light.index == index &&
      g_last_hand_light.count <= 108 && *count == float(g_last_hand_light.count) &&
      index < g_last_hand_light.count) {
    const auto color = g_last_hand_light.colors[index];
    if (color >= 0 && color < int(colors.size())) g_hand_light_rgb = colors[color];
  }
  g_hand_light_scene = scene;
  g_hand_light_at = now;
}

void PublishHandLight(uint64_t scene, uint32_t display, bool guide,bool focused) {
  const bool active=!guide&&scene&&uint32_t(scene>>32)==kMatchVtable&&display==kMatchVtable&&focused&&uno::menu015::Text("uno_card_lightbar")=="true";
  static SdlCardLightbar output;
  const bool sdl=uno::menu015::Text("input_backend").find("sdl3")!=std::string::npos;
  const bool demand=output.Prepare(active&&sdl);
  const bool previous=g_hand_light_demand.exchange(demand,std::memory_order_acq_rel);
  int rgb=-1;
  if(demand||previous) {
    std::lock_guard lock(g_hand_light_mutex);
    if(demand!=previous){g_hand_light_rgb=-1;g_hand_light_at={};}
    if(demand&&g_hand_light_scene==scene&&std::chrono::steady_clock::now()-g_hand_light_at<std::chrono::milliseconds(220))rgb=g_hand_light_rgb;
  }
  output.SetColor(rgb);
}

std::optional<streamer::Color> PublicDiscardColor(std::string_view card) {
  // Stock TU5 sub_920BEE10 serializes the discard through sub_920ABEA8.
  // sub_920BF380 rewrites this same public Flash property on Wild confirm.
  if (card.size()<2 || card.size()>3) return {};
  const auto suffix=card.substr(1);
  constexpr std::array<std::string_view, 9> special{"S","D","R","Wi","W4","S1","S2","S3","S4"};
  const bool numeral=suffix.size()==1 && suffix[0]>='0' && suffix[0]<='9';
  if (!numeral && std::find(special.begin(),special.end(),suffix)==special.end()) return {};
  switch (card[0]) {
    case 'Y': return streamer::Color::kYellow;
    case 'R': return streamer::Color::kRed;
    case 'B': return streamer::Color::kBlue;
    case 'G': return streamer::Color::kGreen;
    default: return {};
  }
}

streamer::State g_streamer_state;
streamer::BrowserSource g_streamer_browser(g_streamer_state);
void UpdateStreamerBrowser(bool enabled) {
  g_streamer_state.Enable(enabled);
  static auto next=streamer::Clock::time_point{};
  if (!enabled) {
    // Disable/blank public state immediately. A slow local browser client
    // must never delay the game thread during the bounded socket shutdown.
    g_streamer_browser.RequestStop();
    next={};
    return;
  }
  const auto now=streamer::Clock::now();
  if (!g_streamer_browser.Listening() && now>=next) {
    next=now+std::chrono::seconds(3);
    if (!g_streamer_browser.Start()) REXLOG_WARN("UNO OBS browser source could not bind to the local port");
  }
}
void ObserveStreamerMatch(uno::native015::Runtime& kernel,uint64_t key) {
  if (!g_streamer_state.Enabled()) return;
  static auto last=streamer::Clock::time_point{};
  static uint64_t previous=0;
  if ((key>>32)!=kMatchVtable || rexglue_guide::IsOpen()) {
    if (previous) g_streamer_state.Clear();
    previous=0;
    return;
  }
  const auto now=streamer::Clock::now();
  if (previous==key && now-last<std::chrono::milliseconds(125)) return;
  if (previous!=key) g_streamer_state.Clear();
  previous=key;
  last=now;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  const auto word=[&](uint32_t a)->std::optional<uint32_t> {
    if (!a || a>UINT32_MAX-3 || a%4) return {};
    if (!memory->Readable(a,4)) return {};
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));
  };
  const auto fail=[&] {g_streamer_state.Clear();};
  const auto board=word(kMatchBoard);
  if (!board || !*board || *board>UINT32_MAX-1592) return fail();
  const auto mode=word(*board+1588);
  const auto model=mode ? word(*mode) : std::nullopt;
  if (!model || !*model || *model>UINT32_MAX-68 || word(*model)!=0x92061C78)
    return fail();
  const auto seats=word(*model+60);
  if (!seats || *seats<2 || *seats>4) return fail();
  streamer::MatchSnapshot snapshot{.seats=*seats};
  // Same active player and ordinary turn state used by ObserveUnoTimedTurn.
  if (word(*model+8)==2) {
    const auto turn=word(*model+64);
    if (turn && *turn<*seats) snapshot.turn_seat=*turn;
    // Skip during Wild choice and rendering transitions. Never read a hand.
    const auto flash=word(*board+8);
    if (flash && *flash && word(*flash)) {
      FlashProperties properties(kernel,*flash);
      if (properties && properties.Read("_root.ColorSelector.Active")!="true")
        snapshot.color=PublicDiscardColor(properties.Read("_root.DiscardPile.NewDiscardValue"));
    }
  }
  // Official cumulative score in the roster used by TU5's native summary.
  constexpr uint32_t roster=0x92431CEC;
  const auto begin=word(roster+52),end=word(roster+56);
  if (begin && *begin && end && *end>=*begin && *end-*begin==*seats*4) {
    for(uint32_t i=0;i<*seats;++i) {
      const auto player=word(*begin+i*4);
      if (player && *player && *player<=UINT32_MAX-63) {
        if (const auto points=word(*player+60);points && *points<=999999) snapshot.scores[i]=*points;
      }
    }
  }
  g_streamer_state.Publish(snapshot,now);
}



MatchPromptPositions ReadMatchTray(FlashProperties& properties) {
  MatchPromptPositions positions;
  if (properties.Read("_root.ButtonTray._visible") == "true") {
    const auto tray_x = properties.Number("_root.ButtonTray._x");
    const auto tray_y = properties.Number("_root.ButtonTray._y");
    if (tray_x && tray_y) {
      constexpr std::array<std::string_view, 4> buttons{"AButton", "BButton", "XButton", "YButton"};
      for (size_t index = 0; index < buttons.size(); ++index) {
        const std::string clip = "_root.ButtonTray." + std::string(buttons[index]) + ".";
        if (properties.Read(clip + "_visible") != "true") continue;
        const auto x = properties.Number(clip + "_x");
        const auto y = properties.Number(clip + "_y");
        if (x && y) {
          // Convert the native sprite position from the 1280x720 Flash stage.
          positions[index] = ImVec2{(*tray_x + *x - 13.5f) * 0.75f,
                                   (*tray_y + *y + 13.8f) * 0.75f};
        }
      }
    }
  }
  return positions;
}

void ObserveMatchPrompts(uno::native015::Runtime& kernel, uint64_t scene_key) {
  if ((scene_key >> 32) != kMatchVtable) {
    {std::lock_guard lock(g_card_counter_mutex);g_card_counter.reset();}
    {
      std::lock_guard lock(g_hand_light_mutex);
      g_hand_light_rgb = -1;
      // Pause is an overlay on this same hand. Every other native screen
      // invalidates the capture, including a board that later reuses memory.
      if ((scene_key >> 32) != kPauseMenuVtable) {
        g_last_hand_light = {};
        g_hand_light_scene = 0;
      }
    }
    std::optional<MatchPromptPositions> behind;
    if ((scene_key >> 32) == kCommandCardsVtable) {
      // This popup can open before the table's prompts were first read, so read them behind it.
      static auto next = std::chrono::steady_clock::time_point{};
      if (const auto now = std::chrono::steady_clock::now(); now >= next) {
        next = now + std::chrono::milliseconds(64);
        uno::native015::Memory memory(kernel);
        const auto word = [&](uint32_t a) {
          return a && a % 4 == 0 && memory.Readable(a, 4)
                     ? rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(a)) : 0u;
        };
        const auto board = word(kMatchBoard);
        const auto flash = board && board <= UINT32_MAX - 12 ? word(board + 8) : 0u;
        if (flash && word(flash)) {
          FlashProperties properties(kernel, flash);
          if (properties) behind = ReadMatchTray(properties);
        }
      }
    }
    std::lock_guard lock(g_match_prompt_mutex);
    if (behind) g_match_prompt_positions = *behind;
    g_match_prompt_scene = 0;
    g_match_turn_clock.reset();
    g_match_gamerpics = {};
    g_match_local_seat = 4;
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  std::array<MatchGamerpic, 4> gamerpics;
  uint32_t local_seat = 4;
  bool refresh_gamerpics;
  {
    std::lock_guard lock(g_match_prompt_mutex);
    // Refresh flash validity on the normal 64 ms match cadence, even if
    // the cursor hasn't moved and the native setter hasn't fired again.
    if (g_match_prompt_scene == scene_key && now < g_match_prompt_refresh) return;
    if (g_match_prompt_scene == scene_key) {
      gamerpics = g_match_gamerpics;
      local_seat = g_match_local_seat;
      refresh_gamerpics = now >= g_match_gamerpic_refresh;
    } else {
      refresh_gamerpics = true;
    }
  }

#if defined(UNO_ANDROID_PORT)
  struct MatchRefreshProbe {
    using Clock=std::chrono::steady_clock;
    Clock::time_point start=Clock::now();
    ~MatchRefreshProbe(){
      static thread_local auto window=start;
      static thread_local unsigned count=0;
      static thread_local double total=0,max=0;
      const auto end=Clock::now();
      const double ms=std::chrono::duration<double,std::milli>(end-start).count();
      ++count;total+=ms;max=std::max(max,ms);
      if(end-window>=std::chrono::seconds(30)){
        SDL_Log("UNO Android match refresh: calls=%u total_ms=%.1f max_ms=%.1f",count,total,max);
        count=0;total=max=0;window=end;
      }
    }
  } refresh_probe;
#endif
  const auto word = [&](uint32_t address) {
    return rex::memory::load_and_swap<uint32_t>(uno::native015::Memory(kernel).TranslateVirtual(address));
  };
  const auto board = word(kMatchBoard);
  const auto flash = board ? word(board + 8) : 0;
  const auto clear_gamerpics = [] {
    {std::lock_guard lock(g_card_counter_mutex);g_card_counter.reset();}
    std::lock_guard lock(g_match_prompt_mutex);
    g_match_gamerpics = {};
    g_match_local_seat = 4;
    g_match_gamerpic_refresh = {};
    g_match_turn_clock.reset();
  };
  if (!flash) return clear_gamerpics();
  FlashProperties properties(kernel, flash);
  if (!properties) return clear_gamerpics();
  ObserveHandLight(properties, board, word(board + kSelectedCardOffset), scene_key, now);
  ObserveCardCounter(properties,scene_key,now);
  if (refresh_gamerpics) {
    // Flash rotates the match tiles relative to the local native seat (TU5 sub_920BD280).
    local_seat = word(board + 4) < gamerpics.size() ? 0u : 4u;
    for (size_t seat = 0; seat < gamerpics.size(); ++seat) {
      auto& slot = gamerpics[seat];
      const auto tile = "_root.GamerTile" + std::to_string(seat);
      const auto picture = tile + ".Gamerpic";
      // A disappearing or half-initialized tile is not the previous player.
      slot = {};
      if (properties.Read(tile + "._visible") != "true") continue;
      auto tag = properties.Read(tile + ".gamertag.text");
      if (tag.empty()) continue;
      // A video feed can hide the image in the Flash tile without moving the tile.
      const auto x = properties.Number(tile + "._x");
      const auto y = properties.Number(tile + "._y");
      const auto picture_x = properties.Number(picture + "._x");
      const auto picture_y = properties.Number(picture + "._y");
      if (!x || !y || !picture_x || !picture_y) continue;
      // The gamerpic clip's registration point is above and left of the tile artwork.
      slot.corner = ImVec2{(*x + *picture_x) * 0.75f + 14, (*y + *picture_y) * 0.75f + 23};
      slot.gamertag = std::move(tag);
      slot.picture_visible = properties.Read(picture + "._visible") == "true";
      // UnoClassic_Xenon.swf labels frames 5-10 of this clip "Vision": the tile is showing webcam video.
      const auto clip_frame = properties.Number(picture + "._currentframe");
      slot.video = clip_frame && *clip_frame >= 5 && *clip_frame < 11;
      const auto width = properties.Number(tile + ".gamertag._width");
      slot.name_width = width && *width < 320 ? *width * 0.75f : 0;
    }
    // A loaded match with a local seat qualifies as play, even when
    // the first card callback is skipped. The journal deduplicates by day.
    if (local_seat < gamerpics.size()) RecordProgressionPlay();
  }

  std::optional<turn_clock::Sample> timer;
  if(local_seat==0 && gamerpics[0].corner){
    uno::native015::Memory checked(kernel);
    const auto rd=[&](uint32_t addr)->std::optional<uint32_t>{
      if(!addr || addr%4 || !checked.Readable(addr,4))return {};
      return rex::memory::load_and_swap<uint32_t>(checked.TranslateVirtual(addr));
    };
    // TU5 sub_920BC910 state+2256, expiry+2260; sub_9215DE88 loads
    // the stock tick count through 0x92000804 + 16.
    if(board && board<=UINT32_MAX-2264){
      const auto mode=rd(board+1588);const auto state=rd(board+2256),deadline=rd(board+2260),seat=rd(board+4);
      const auto clock=rd(0x92000804);
      if(mode&&*mode&&*mode<UINT32_MAX-4&&clock&&*clock&&*clock<UINT32_MAX-16&&state&&deadline&&seat){
        const auto model=rd(*mode),online=rd(*mode+4),tick=rd(*clock+16);
        if(model&&*model&&*model<UINT32_MAX-64&&online&&tick&&rd(*model)==0x92061C78){
          const auto seats=rd(*model+60),active=rd(*model+64),ordinary=rd(*model+8);
          if(seats&&active&&ordinary){
            if(auto sec=turn_clock::Seconds(*state,*tick,*deadline,*seats,*seat,*active,*ordinary==2,*online!=0);sec){
              const bool native_visible=properties.Read("_root.GamerTile0.Timer._visible")=="true" ||
                                        properties.Read("_root.GamerTile0.timer._visible")=="true";
              if(!native_visible)timer=turn_clock::Sample{scene_key,*sec,now};
            }
          }
        }
      }
    }
  }
  const MatchPromptPositions positions = ReadMatchTray(properties);

  if (uno::menu015::Text("uno_voice_chat") == "true") (void)uno::menu015::Set("uno_voice_chat", "false");
  g_local_native_timer.store(properties.Read("_root.GamerTile0.Timer._visible")=="true" ||
                             properties.Read("_root.GamerTile0.timer._visible")=="true");
  std::lock_guard lock(g_match_prompt_mutex);
  g_match_prompt_scene = scene_key;
  g_match_prompt_positions = positions;
  g_match_turn_clock=timer;
  g_match_prompt_refresh = now + std::chrono::milliseconds(64);
  if (refresh_gamerpics) {
    g_match_gamerpics = std::move(gamerpics);
    g_match_local_seat = local_seat;
    g_match_gamerpic_refresh = now + std::chrono::milliseconds(200);
  }
}
#if defined(UNO_ANDROID_PORT)
uint64_t g_touch_pause_scene=0; // protected by g_pointer_mutex
void ApplyAndroidPause(uno::native015::Runtime& kernel,uint64_t scene_key) {
  uint64_t requested;{std::lock_guard lock(g_pointer_mutex);requested=std::exchange(g_touch_pause_scene,0);}
  if(!requested||requested!=scene_key||uint32_t(scene_key>>32)!=kMatchVtable||rexglue_guide::IsOpen())return;
  auto* thread=uno::native015::ThreadState::Get();if(!thread)return;
  uno::native015::Memory storage(kernel);auto* memory=&storage;
  uno::native015::Dispatcher dispatcher(kernel);
  const auto scratch=memory->SystemHeapAlloc(32);if(!scratch)return;
  auto* event=memory->TranslateVirtual(scratch);std::memset(event,0,32);
  constexpr uint32_t kMatchKeyDown=0x9209D1B8,kActiveController=0x923EDF44;
  if(memory->Readable(kActiveController,4)&&dispatcher.GetFunction(kMatchKeyDown)) {
    const auto controller=rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(kActiveController));
    if(controller<4){rex::memory::store_and_swap<uint32_t>(event,0x5814);event[12]=static_cast<uint8_t>(controller);
      uint64_t args[]={static_cast<uint32_t>(scene_key),scratch,scratch+16};dispatcher.ExecuteTrap(thread,kMatchKeyDown,args,3);}
  }
  memory->SystemHeapFree(scratch);
}
#endif
void ApplyMatchPointer(uno::native015::Runtime& kernel, uint64_t scene_key) {
  MatchPointer pointer;
  {
    std::lock_guard lock(g_pointer_mutex);
    pointer = g_match_pointer;
    g_match_pointer = {};
  }
  const auto now = std::chrono::steady_clock::now();
  if ((scene_key >> 32) != kMatchVtable || rexglue_guide::IsOpen()) {
    g_pending_mouse_color = {};
    return;
  }
  if (g_pending_mouse_color.pointer.scene != scene_key ||
      now >= g_pending_mouse_color.expires || pointer.pressed)
    g_pending_mouse_color = {};
  const bool replay_color = g_pending_mouse_color.pointer.scene != 0;
  if (replay_color) pointer = g_pending_mouse_color.pointer;
  if (pointer.scene != scene_key) return;

  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  auto* state = thread;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  const auto word = [&](uint32_t address) {
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address));
  };
  const auto board = word(kMatchBoard);
  if (!board) return;
  const auto flash = word(board + 8);
  if (!flash) return;

  FlashProperties flash_properties(kernel, flash);
  if (!flash_properties) return;
  const auto read_property = [&](std::string_view path) { return flash_properties.Read(path); };
  const auto number = [&](std::string_view path) { return flash_properties.Number(path); };
  // The color wheel takes priority over overlapping prompts and card targets.
  const bool wheel_active = read_property("_root.ColorSelector.Active") == "true";
  if (!wheel_active) {
    g_pending_mouse_color = {};
    if (replay_color) return;
  } else {
    if (!pointer.pressed) return;
    const auto frame = number("_root.ColorSelector._currentframe");
    const auto x = number("_root.ColorSelector._x");
    const auto y = number("_root.ColorSelector._y");
    const auto sx = number("_root.ColorSelector._xscale");
    const auto sy = number("_root.ColorSelector._yscale");
    if (frame && *frame < 82 && x && y && sx && sy) {
      if (const auto direction = MatchColorDirection(pointer.x, pointer.y, *x, *y, *sx, *sy)) {
        if (*frame < 63) {
          if (!replay_color)
            g_pending_mouse_color = {pointer, now + std::chrono::milliseconds(2500)};
          return;
        }
        g_pending_mouse_color = {};
        uint64_t select_color[] = {board, *direction};
        dispatcher->ExecuteTrap(state, kMatchAction, select_color, 2);
        uint64_t confirm_color[] = {board, kPlayCardAction};
        dispatcher->ExecuteTrap(state, kMatchAction, confirm_color, 2);
        return;
      }
    }
    if (replay_color) return;  // Never let a buffered click activate another control.
  }
  const bool over_draw_pile = [&]() {
    // The stock DrawDeck fans down and left of its Flash registration point.
    // Restrict the added target to that corner and only the active local turn.
    if (wheel_active || !pointer.pressed || pointer.x < 140 || pointer.x > 375 ||
        pointer.y < 570 || pointer.y > 720 ||
        read_property("_root.DrawDeck._visible") != "true") return false;
    const auto x = number("_root.DrawDeck._x");
    const auto y = number("_root.DrawDeck._y");
    if (!x || !y) return false;
    const float dx = pointer.x - *x, dy = pointer.y - *y;
    return dy >= -12 && dy <= 165 &&
           dx >= -75 - 0.74f * std::max(0.0f, dy) &&
           dx <= 25 - 0.34f * std::max(0.0f, dy) &&
           read_property("_root.PlayerHand0.IsMyTurn") == "true" &&
           read_property("_root.DiscardPile.AnimationLocked") == "false";
  }();
  // The TU5 match key-down dispatcher routes the physical A/B/X/Y buttons
  // to this same board handler with actions 15..18. It resolves the actual
  // action in the current board state (Play, Challenge, Don't Challenge,
  // Call UNO, etc.), so do not hard-code a localized caption or bypass rules.
  if (pointer.pressed && read_property("_root.ButtonTray._visible") == "true") {
    const auto tray_x = number("_root.ButtonTray._x");
    const auto tray_y = number("_root.ButtonTray._y");
    if (tray_x && tray_y) {
      constexpr std::array<std::string_view, 4> names{"AButton", "BButton", "XButton", "YButton"};
      constexpr std::array<uint32_t, 4> actions{15, 16, 17, 18};
      std::optional<size_t> target;
      float best = std::numeric_limits<float>::infinity();
      for (size_t index = 0; index < names.size(); ++index) {
        const std::string clip = "_root.ButtonTray." + std::string(names[index]) + ".";
        if (read_property(clip + "_visible") != "true") continue;
        // The same controller action can play, pass, or challenge. Dispatch
        // from the pile only if this exact visible prompt says Draw.
        if (over_draw_pile) {
          const auto caption = read_property(clip + "label.text");
          if (caption == "Draw Card" || caption == "Draw" || caption == "DRAW CARD") {
            target = index;
            break;
          }
        }
        const auto x = number(clip + "_x");
        const auto y = number(clip + "_y");
        if (!x || !y) continue;
        const auto width = number(clip + "_width");
        const auto text_width = number(clip + "label.textWidth");
        const auto height = number(clip + "_height");
        // Flash can report glyph-only bounds even when it draws the caption.
        // Keep both the glyph and the whole caption clickable, and prefer the
        // closest visible row if the vertical padding overlaps another action.
        const float icon_x = *tray_x + *x - 13.5f;
        const float icon_y = *tray_y + *y + 13.8f;
        const float right = icon_x + std::clamp(
            std::max(width.value_or(0.0f) - 9.0f, text_width.value_or(90.0f) + 30.0f),
            84.0f, 242.0f) + 8.0f;
        const float half_height = std::clamp(height.value_or(0.0f) / 2, 25.0f, 33.0f);
        if (pointer.x < icon_x - 26.0f || pointer.x >= right ||
            pointer.y < icon_y - half_height || pointer.y >= icon_y + half_height) continue;
        const float distance = std::abs(pointer.y - icon_y);
        if (distance < best) {
          best = distance;
          target = index;
        }
      }
      if (target) {
        uint64_t press[] = {board, actions[*target]};
        dispatcher->ExecuteTrap(state, kMatchAction, press, 2);
        return;
      }
    }
  }
  if (wheel_active) return;  // Do not click through to the hand.
  const auto hit_test = [&]() -> std::optional<uint32_t> {
    if (read_property("_root.DiscardPile.AnimationLocked") != "false" ||
        read_property("_root.PlayerHand0.IsMyTurn") != "true") return std::nullopt;
    const auto count = number("_root.PlayerHand0.ActualHandSize");
    const auto hand_x = number("_root.PlayerHand0._x");
    const auto hand_y = number("_root.PlayerHand0._y");
    if (!count || *count < 1 || *count > 108 || !hand_x || !hand_y) return std::nullopt;

    // The Flash stage is 1280x720. Deck clips start at their top-left corner and
    // the hand creates them at ascending depths in card index order.
    constexpr float kDeckCardWidth = 80.0f;
    constexpr float kDeckCardHeight = 122.0f;
    constexpr float kDegreesToRadians = 0.01745329252f;
    for (int card = static_cast<int>(*count) - 1; card >= 0; --card) {
      const std::string clip = "_root.PlayerHand0.Card" + std::to_string(card) + ".";
      if (read_property(clip + "InHand") != "true") continue;
      const auto x = number(clip + "_x");
      const auto y = number(clip + "_y");
      const auto degrees = number(clip + "_rotation");
      const auto x_scale = number(clip + "_xscale");
      const auto y_scale = number(clip + "_yscale");
      if (!x || !y || !degrees || !x_scale || !y_scale) continue;
      const float dx = pointer.x - *hand_x - *x;
      const float dy = pointer.y - *hand_y - *y;
      const float angle = *degrees * kDegreesToRadians;
      const float cosine = std::cos(angle);
      const float sine = std::sin(angle);
      const float local_x = cosine * dx + sine * dy;
      const float local_y = -sine * dx + cosine * dy;
      if (local_x >= 0 && local_x < kDeckCardWidth * *x_scale / 100 &&
          local_y >= 0 && local_y < kDeckCardHeight * *y_scale / 100) {
        return static_cast<uint32_t>(card);
      }
    }
    return std::nullopt;
  };
  const auto selected = hit_test();
  if (!selected) return;

  const auto selection = board + kSelectedCardOffset;
  if (word(selection) != *selected) {
    rex::memory::store_and_swap<uint32_t>(memory->TranslateVirtual(selection), *selected);
    uint64_t select[] = {board};
    dispatcher->ExecuteTrap(state, kSelectMatchCard, select, 1);
  }
  if (pointer.pressed) {
    uint64_t play[] = {board, kPlayCardAction};
    dispatcher->ExecuteTrap(state, kMatchAction, play, 2);
  }
}
// Lobby teardown can clear the saved controller index before returning to a
// menu. Pointer input still belongs to the primary local player. Recover from
// live scene focus rather than writing a new guest-wide controller assignment.
template <class Disp, class State>
std::optional<uint32_t> PointerMenuUser(Disp* dispatcher, State* state,
                                        uint32_t root, uint32_t preferred) {
  if (!root) return std::nullopt;
  const auto belongs = [&](uint32_t user) {
    uint64_t query[]{user};
    const auto focus = dispatcher->ExecuteTrap(state, kGetFocus, query, 1);
    uint64_t contains[]{root, focus};
    return focus && (focus == root ||
                     dispatcher->ExecuteTrap(state, kContainsElement, contains, 2) == 1);
  };
  if ((preferred < 4 || preferred == kDefaultFocus) && belongs(preferred)) return preferred;
  if (belongs(0)) return 0;
  if (belongs(kDefaultFocus)) return kDefaultFocus;
  // No controller focus is also legitimate on return. Don't click through a
  // modal with focus in a different scene.
  const uint32_t fallback = preferred < 4 ? preferred : 0;
  uint64_t query[]{fallback};
  if (dispatcher->ExecuteTrap(state, kGetFocus, query, 1)) return std::nullopt;
  uint64_t global[]{kDefaultFocus};
  if (dispatcher->ExecuteTrap(state, kGetFocus, global, 1)) return std::nullopt;
  return fallback;
}

#if defined(UNO_ANDROID_PORT)
uno::android_tutorial::Owner TutorialOwner() {
  const auto profile=rexglue_guide::live::Snapshot();
  if(profile.signed_in&&profile.me.xuid)return {profile.me.xuid,true};
  return {rexglue_guide::live::ObservedUnoLocalXuid(),false};
}
std::filesystem::path TutorialData(){
  const auto* value=std::getenv("UNO_ANDROID_DATA");return value?std::filesystem::path(value):std::filesystem::path{};
}
bool NativeTutorialDismissalSet(uno::native015::Memory& memory){
  constexpr uint32_t profile=0x923EDF40,flag_id=0x9242E918;
  if(!memory.Readable(flag_id,8)||!memory.Readable(profile+696,1))return false;
  const auto id=rex::memory::load_and_swap<uint64_t>(memory.TranslateVirtual(flag_id));
  const auto offset=108u+((uint32_t(id)>>5u)*4u);
  if(offset>=684||!memory.Readable(profile+offset,4))return false;
  const auto bits=rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(profile+offset));
  return (bits&(1u<<(uint32_t(id)&31u)))!=0;
}
#endif
void ApplyMenuPointer(uno::native015::Runtime& kernel, uint64_t scene_key) {
  MenuPointer pointer;
  {
    std::lock_guard lock(g_pointer_mutex);
    pointer = g_menu_pointer;
    g_menu_pointer = {};
  }
#if defined(UNO_ANDROID_PORT)
  bool auto_tutorial=false;
  static uint64_t previous_tutorial_scene=0;
  static auto retry_tutorial=std::chrono::steady_clock::time_point{};
  const auto owner=TutorialOwner();
  if(uint32_t(scene_key>>32)!=kCommandCardsVtable){previous_tutorial_scene=0;}
  else if(!pointer.pressed&&!rexglue_guide::IsOpen()&&owner){
    const auto now=std::chrono::steady_clock::now();
    if(previous_tutorial_scene!=scene_key||now>=retry_tutorial){
      previous_tutorial_scene=scene_key;retry_tutorial=now+std::chrono::seconds(1);
      if(uno::android_tutorial::Dismissed(TutorialData(),owner)){
        pointer={scene_key,1,true};auto_tutorial=true;
      }
    }
  }
#endif
  if (!scene_key || pointer.scene != scene_key || rexglue_guide::IsOpen()) return;
  const auto* layout = LayoutFor(static_cast<uint32_t>(scene_key >> 32));
  if (!layout || pointer.row >= layout->rows.size()) return;
  const auto& row = layout->rows[pointer.row];
  const auto scene = static_cast<uint32_t>(scene_key);

  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  auto* state = thread;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  const auto read_word = [&](uint32_t address) {
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address));
  };
  if (layout == &kPlayerSettingsLayout &&
      (!memory->Readable(scene,192) || read_word(scene) != kPlayerSettingsVtable ||
       !memory->Readable(kPlayerSettingsVtable+28,4) ||
       read_word(kPlayerSettingsVtable+28) != kPlayerSettingsLayout.press_handler)) return;
  const auto control = [&](uint32_t offset) {
    const auto field = read_word(scene + offset);
    // The deck list field contains a wrapper with its XUI handle at +4.
    return field && offset == layout->list_field ? read_word(field + 4) : field;
  };
  const uint32_t button = control(row.field_offset);
  if (!button) return;

  // Submenus scope focus to the user who opened the scene.
  const uint32_t preferred = layout->focus_by_user
      ? read_word(kActiveMenuUser) & 0xFF
      : kDefaultFocus;
  const auto pointer_user = PointerMenuUser(dispatcher, state, read_word(scene + 4), preferred);
  if (!pointer_user) return;
  const uint32_t focus_user = *pointer_user;
  if (layout->uses_focus) {
    uint64_t get_focus[] = {focus_user};
    const auto focused = dispatcher->ExecuteTrap(state, kGetFocus, get_focus, 1);
    // Modal dialogs can take focus while the main menu still owns the scene.
    if (pointer.pressed && !layout->list_field && !row.press_field) {
      // Menu presses dispatch by handle. Do not require the lobby's old row
      // to retain focus, or run XUI latches just to press an unfocusable glyph.
    } else {
    if (!focused) return;
    const bool found_in_rows = std::any_of(layout->rows.begin(), layout->rows.end(),
                                          [&](const MenuRow& candidate) {
      return candidate.focusable && control(candidate.field_offset) == focused;
    });
    const bool found_in_extra = std::any_of(
        layout->extra_focus_fields.begin(), layout->extra_focus_fields.end(),
        [&](uint32_t offset) { return control(offset) == focused; });
    bool list_focused = false;
    if (layout->list_field) {
      if (const auto list = control(layout->list_field)) {
        // Native XUI puts focus on a child of the list when a deck row is selected.
        uint64_t contains[] = {list, focused};
        list_focused = list == focused ||
                       dispatcher->ExecuteTrap(state, kContainsElement, contains, 2) == 1;
      }
    }
    if (!found_in_rows && !found_in_extra && !list_focused) return;
    const bool already_focused = focused == button ||
                                 (layout->list_field == row.field_offset && list_focused);
    if (row.focusable && !already_focused) {
      uint64_t set_focus[] = {button, focus_user};
      if (dispatcher->ExecuteTrap(state, kSetFocus, set_focus, 2) != 0 ||
          dispatcher->ExecuteTrap(state, kGetFocus, get_focus, 1) != button) {
        return;
      }
    }
    if (row.list_index >= 0) {
      uint64_t get_selection[] = {button};
      const auto index = static_cast<uint64_t>(row.list_index);
      if (dispatcher->ExecuteTrap(state, kGetListSelection, get_selection, 1) != index) {
        uint64_t set_selection[] = {button, index};
        dispatcher->ExecuteTrap(state, kSetListSelection, set_selection, 2);
        // XUI clamps requests beyond the end. An empty row cannot start a match.
        if (dispatcher->ExecuteTrap(state, kGetListSelection, get_selection, 1) != index) return;
      }
    }
  }
  }  // focus and list handling
  if (!pointer.pressed) return;
  auto pressed_button=button;
  if (row.press_field) {
    // Never dispatch the shared Enable command against the wrong portrait.
    if (layout != &kPlayerSettingsLayout || read_word(scene+132)!=button ||
        !(pressed_button=control(row.press_field))) return;
  }

  // The scene handler reads the pressing user byte and writes a handled flag.
  const uint32_t event = memory->SystemHeapAlloc(8);
  if (!event) return;
  auto* packet = memory->TranslateVirtual(event);
  std::memset(packet, 0, 8);
  packet[0] = focus_user == kDefaultFocus ? 0 : static_cast<uint8_t>(focus_user);
  uint64_t press[] = {scene, pressed_button, event, event + 4};
  dispatcher->ExecuteTrap(state, layout->press_handler, press, 4);
#if defined(UNO_ANDROID_PORT)
  if(!auto_tutorial&&layout==&kCommandCardsLayout&&row.field_offset==80&&owner&&
     NativeTutorialDismissalSet(*memory)) {
    (void)uno::android_tutorial::Remember(TutorialData(),owner);
  }
#endif
  memory->SystemHeapFree(event);
}

// TU5 stores the committed Video selection at byte 0x260 of profile setting
// 0x63E83FFF. The Player Settings dialog updates it on Save & Exit.
constexpr uint32_t kSavedVideoEnabled = 0x923EE1AC;
// In TU5's persisted profile 0x63E83FFF, byte 0x271 is the opposite
// of the native portrait getter: 1 = Avatar (stock default), 0 = Gamerpic.
// The independently opted-in Video preference still controls webcam capture.
constexpr uint32_t kSavedAvatarEnabled = 0x923EE1BD;
std::mutex g_camera_preference_mutex;
bool g_track_camera_preference = false;
bool g_video_capture_allowed = false;

constexpr char kWelcome[] =
    "Welcome to the UNO (Xbox 360) Recompilation! Enjoy your time reliving the golden "
    "days of the Xbox Live Arcade and be sure to leave feedback!";
using uno::credits::kCreator;
using uno::credits::kThanks;

constexpr std::array<std::string_view, 3> kEventDays{"Friday", "Saturday", "Sunday"};
enum class ChallengeGoal {
  None, Cards, CommandCards, Wilds, Reverses, CallUno, WinRounds, NumberCards,
  Zeroes, LowCards, MiddleCards, HighCards, PlainWilds, WildDrawFours, FinishMatches,
};

struct Challenge {
  ChallengeGoal goal = ChallengeGoal::None;
  unsigned target = 0;
  unsigned reward_id = 0;
  bool badge_reward = false;
  std::string reward_name;
  std::string description;
};

using EventCalendar = std::array<std::vector<Challenge>, kEventDays.size()>;

EventCalendar LoadEventCalendar() {
  constexpr std::array<std::string_view, 15> goal_keys{
      "", "cards", "commands", "wilds", "reverses", "call_uno", "win_rounds", "numbers",
      "zeroes", "low_cards", "middle_cards", "high_cards", "plain_wilds", "wild_draw_fours",
      "finish_matches"};
  std::array<bool, kLastChallengeCosmetic + 1> reward_seen{};
  EventCalendar calendar;
  const auto path = rex::platform::GetExecutableFolder() / "CommunityEvents.txt";
  std::error_code ec;
  if (std::filesystem::file_size(path, ec) > 16 * 1024 || ec) return calendar;
  std::ifstream file(path);
  for (std::string line; std::getline(file, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto separator = line.find('|');
    if (separator == std::string::npos) continue;
    const auto day = std::string_view(line).substr(0, separator);
    const auto position = std::find(kEventDays.begin(), kEventDays.end(), day);
    if (position == kEventDays.end()) continue;
    auto entry = std::string_view(line).substr(separator + 1);
    Challenge challenge;
    const auto goal_end = entry.find('|');
    if (goal_end != std::string_view::npos) {
      const auto key = entry.substr(0, goal_end);
      const auto goal = std::find(goal_keys.begin() + 1, goal_keys.end(), key);
      entry.remove_prefix(goal_end + 1);
      const auto target_end = entry.find('|');
      if (goal == goal_keys.end() || target_end == std::string_view::npos) continue;
      const auto target = entry.substr(0, target_end);
      const auto parsed = std::from_chars(target.data(), target.data() + target.size(),
                                          challenge.target);
      if (parsed.ec != std::errc{} || parsed.ptr != target.data() + target.size() ||
          challenge.target == 0 || challenge.target > 1000) continue;
      challenge.goal = static_cast<ChallengeGoal>(goal - goal_keys.begin());
      entry.remove_prefix(target_end + 1);
      if (const auto id_end = entry.find('|'); id_end != std::string_view::npos) {
        const auto id = entry.substr(0, id_end);
        const auto parsed_id = std::from_chars(id.data(), id.data() + id.size(), challenge.reward_id);
        if (parsed_id.ec != std::errc{} || parsed_id.ptr != id.data() + id.size() ||
            challenge.reward_id < kFirstChallengeCosmetic ||
            challenge.reward_id > kLastChallengeCosmetic || reward_seen[challenge.reward_id]) continue;
        entry.remove_prefix(id_end + 1);
        const auto kind_end = entry.find('|');
        const auto kind = entry.substr(0, kind_end);
        if (kind_end == std::string_view::npos || (kind != "badge" && kind != "frame")) continue;
        challenge.badge_reward = kind == "badge";
        entry.remove_prefix(kind_end + 1);
        const auto name_end = entry.find('|');
        if (name_end == std::string_view::npos || !name_end || name_end > 42) continue;
        challenge.reward_name = entry.substr(0, name_end);
        entry.remove_prefix(name_end + 1);
      }
    }
    if (entry.empty() || entry.size() > 120) continue;
    if (challenge.reward_id) reward_seen[challenge.reward_id] = true;
    challenge.description = entry;
    calendar[position - kEventDays.begin()].push_back(std::move(challenge));
  }
  return calendar;
}

const EventCalendar& GetEventCalendar() {
  static const auto calendar = LoadEventCalendar();
  return calendar;
}

struct CommunityEvent {
  std::string_view status;
  const Challenge* challenge = nullptr;
  int64_t day = 0;
  bool live = false;
};

CommunityEvent GetCommunityEvent(std::time_t now) {
  using namespace std::chrono;
  const auto& calendar = GetEventCalendar();
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return {};
#else
  if (!localtime_r(&now, &local)) return {};
#endif
  const sys_days today = year{local.tm_year + 1900} /
                         month{static_cast<unsigned>(local.tm_mon + 1)} /
                         day{static_cast<unsigned>(local.tm_mday)};
  constexpr sys_days first_friday = year{1970}/January/2;
  const auto weekday_number = weekday(today).c_encoding();
  if (weekday_number >= 1 && weekday_number <= 4) return {};

  const size_t day_index = (weekday_number + 2) % 7;
  const auto& challenges = calendar[day_index];
  if (challenges.empty()) return {};
  const auto week = floor<weeks>(today - first_friday).count();
  const auto count = static_cast<int64_t>(challenges.size());
  const auto challenge = static_cast<size_t>((week % count + count) % count);
  // Only a running challenge is shown; there is no preview of an upcoming one.
  if (local.tm_hour < 18) return {};
  return {"Live", &challenges[challenge], today.time_since_epoch().count(), true};
}

std::mutex g_event_progress_mutex;
std::filesystem::path g_event_progress_root;
std::filesystem::path g_event_progress_file;
unsigned g_event_progress = 0;
bool g_event_progress_valid = false;
std::chrono::steady_clock::time_point g_event_progress_retry{};

// Stock history is at most 1000 short numeric lines. Bound reads of a
// malformed or externally restored file and do not mutate it or grant a
// reward while its contents cannot be trusted.
constexpr size_t kMaxCommunityProgressBytes = 16 * 1024;
std::optional<unsigned> ReadCommunityProgressFile(const std::filesystem::path& path,
                                                   unsigned target) {
  if (path.empty() || !target || target > 1000) return {};
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  if (status.type() == std::filesystem::file_type::not_found &&
      (!ec || ec == std::errc::no_such_file_or_directory)) return 0u;
  if (ec || !std::filesystem::is_regular_file(status)) return {};
  std::ifstream file(path, std::ios::binary);
  if (!file) return {};
  std::array<char, kMaxCommunityProgressBytes + 1> bytes{};
  file.read(bytes.data(), bytes.size());
  const auto size = file.gcount();
  if (file.bad() || (file.fail() && !file.eof()) ||
      size < 0 || size > static_cast<std::streamsize>(kMaxCommunityProgressBytes)) return {};
  const char* cursor = bytes.data();
  const auto end = cursor + size;
  unsigned maximum = 0;
  const auto space = [](char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
  };
  while (cursor < end) {
    while (cursor < end && space(*cursor)) ++cursor;
    if (cursor == end) break;
    unsigned saved = 0;
    const auto parsed = std::from_chars(cursor, end, saved);
    if (parsed.ec != std::errc{} || (parsed.ptr != end && !space(*parsed.ptr))) return {};
    if (saved <= target) maximum = std::max(maximum, saved);
    cursor = parsed.ptr;
  }
  return maximum;
}


void LoadEventProgress(const CommunityEvent& event, ProgressionOwner owner) {
  const auto name = std::to_string(event.day) + "-" +
                    std::to_string(static_cast<unsigned>(event.challenge->goal)) + "-" +
                    std::to_string(event.challenge->target) +
                    (event.challenge->reward_id ? "-" + std::to_string(event.challenge->reward_id) : "") +
                    ".txt";
  auto dir = g_event_progress_root;
  if (event.challenge->reward_id && !dir.empty()) {
    dir /= owner.signed_in ? std::to_string(owner.xuid) : "offline";
  }
  const auto path = dir.empty() ? std::filesystem::path{} : dir / name;
  const auto now = std::chrono::steady_clock::now();
  const bool same_path = path == g_event_progress_file;
  if (same_path && (g_event_progress_valid || now < g_event_progress_retry)) return;
  g_event_progress_file = path;
  const auto progress = ReadCommunityProgressFile(path, event.challenge->target);
  g_event_progress_valid = progress.has_value();
  g_event_progress = progress.value_or(0);
  g_event_progress_retry = now + std::chrono::seconds(5);
}

void RecordCommunityProgress(ChallengeGoal action, unsigned card = 0) {
  const auto event = GetCommunityEvent(std::time(nullptr));
  if (!event.live) return;
  const auto goal = event.challenge->goal;
  const bool qualifies = action == goal ||
      (action == ChallengeGoal::Cards &&
       ((goal == ChallengeGoal::CommandCards && card >= 10 && card <= 14) ||
        (goal == ChallengeGoal::Wilds && (card == 13 || card == 14)) ||
        (goal == ChallengeGoal::Reverses && card == 12) ||
        (goal == ChallengeGoal::NumberCards && card <= 9) ||
        (goal == ChallengeGoal::Zeroes && card == 0) ||
        (goal == ChallengeGoal::LowCards && card >= 1 && card <= 3) ||
        (goal == ChallengeGoal::MiddleCards && card >= 4 && card <= 6) ||
        (goal == ChallengeGoal::HighCards && card >= 7 && card <= 9) ||
        (goal == ChallengeGoal::PlainWilds && card == 13) ||
        (goal == ChallengeGoal::WildDrawFours && card == 14)));
  if (!qualifies) return;

  const auto owner = ProgressionOwner::From(rexglue_guide::live::Identity());
  std::lock_guard lock(g_event_progress_mutex);
  if (owner != ProgressionOwner::From(rexglue_guide::live::Identity())) return;
  LoadEventProgress(event, owner);
  if (!g_event_progress_valid) return;
  if (g_event_progress < event.challenge->target) {
    if (g_event_progress_file.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(g_event_progress_file.parent_path(), ec);
    if (ec) return;
    std::ofstream file(g_event_progress_file, std::ios::app);
    const auto progress = g_event_progress + 1;
    if (!(file << progress << '\n' << std::flush)) return;
    g_event_progress = progress;
  }
  if (g_event_progress == event.challenge->target) {
    RecordProgressionChallenge(event.day, event.challenge->reward_id, owner);
  }
}

unsigned ReadChallengeProgress(const CommunityEvent& event) {
  std::lock_guard lock(g_event_progress_mutex);
  LoadEventProgress(event, ProgressionOwner::From(rexglue_guide::live::Identity()));
  return g_event_progress;
}
std::string FormatClock(std::time_t now) {
  return uno::ClockText(now);
}
[[maybe_unused]] std::string FormatClockUnused(std::time_t now) {
  std::tm local{};
  bool use_24_hour = true;
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return {};
  DWORD time_mode = 0;
  use_24_hour = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME | LOCALE_RETURN_NUMBER,
                               reinterpret_cast<wchar_t*>(&time_mode),
                               sizeof(time_mode) / sizeof(wchar_t)) && time_mode != 0;
#else
  if (!localtime_r(&now, &local)) return {};
#endif
  char buffer[16];
  const int hour = local.tm_hour;
  if (use_24_hour) {
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", hour, local.tm_min);
  } else {
    std::snprintf(buffer, sizeof(buffer), "%d:%02d%s", (hour + 11) % 12 + 1, local.tm_min,
                  hour < 12 ? "am" : "pm");
  }
  return buffer;
}

std::string PrimaryKeyLabel(std::string_view binding) {
  auto label = uno::menu015::Text(binding);
  if (const auto comma = label.find(','); comma != std::string::npos) label.resize(comma);
  if (label == "Ctrl+Control") return "Ctrl";
  if (label == "Return") return "Enter";
  return label.empty() ? "Unbound" : uno::keys::ToLayout(label);
}

std::span<const std::u16string_view> NativePromptNames(uint32_t vtable) {
  // The slots follow A, B, X, Y, RB, Start. A control missing in a scene variant is skipped.
  using namespace std::literals;
  static constexpr std::array back{u""sv, u"btnBack"sv};
  static constexpr std::array player_stats{u"ipgamerpic"sv, u"btnBack"sv};
  static constexpr std::array select_back{u"btnSelect"sv, u"btnBack"sv};
  static constexpr std::array boards{u"btnSelect"sv, u"btnBack"sv, u"btnFilter"sv};
  static constexpr std::array rules{u"btnSelect"sv, u"btnBack"sv, u"btnDefaultRules"sv};
  static constexpr std::array how_to_play{u""sv, u"btnBack"sv, u"btnCommandCards"sv, u""sv,
                                           u"btnLess"sv, u"btnMore"sv};
  static constexpr std::array match_list{u"btnJoin"sv, u"btnBack"sv, u"btnCreateGame"sv, u"btnRefresh"sv};
  static constexpr std::array lobby{u"btnGamercard"sv, u"btnBack"sv, u"btnDrop"sv, u"btnHouseRules"sv,
                                     u"btnShiftClockwise"sv, u"btnStart"sv};
  static constexpr std::array summary{u"btnSelect"sv, u""sv, u"btnGamercard"sv, u"btnPlayerReview"sv};
  static constexpr std::array confirm{u"btnYes"sv, u"btnNo"sv};
  static constexpr std::array camera{u""sv, u"btnBack"sv, u""sv, u"btnCameraEnable"sv};
  static constexpr std::array multiplayer{u"btnSelect"sv, u"btnBack"sv, u"btnPrivacySettings"sv,
                                          u"btnEnableVideo"sv};
  switch (vtable) {
    case kHelpOptionsVtable:
    case kQuickMatchVtable:
    case kGameConnectVtable:
    case kAboutVtable:
    case kCreditsVtable:
      return back;
    case kPlayerStatsVtable:
      return player_stats;
    case kHowToPlayVtable:
      return how_to_play;
    case kGameFilterVtable:
    case kGameExitVtable:
      return select_back;
    case kGameRulesVtable:
      return rules;
    case kGameListVtable:
      return match_list;
    case kLeaderboardsVtable:
      return boards;
    case kGameLobbyVtable:
      return lobby;
    case kGameSummaryVtable:
    case kRoundSummaryVtable:
      return summary;
    case kPartyConfirmVtable:
      return confirm;
    case kPlayerSettingsVtable:
      return camera;
    case kMultiplayerVtable:
      return multiplayer;
    default:
      return {};
  }
}

void ObserveNativeMenuPrompts(uno::native015::Runtime& kernel, uint32_t scene, uint32_t vtable) {
  const auto names = NativePromptNames(vtable);
  if (names.empty()) {
    if (!NativePromptNames(g_display_scene.load(std::memory_order_relaxed)).empty()) {
      std::lock_guard lock(g_native_prompt_mutex);
      g_native_prompts = {};
    }
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  {
    std::lock_guard lock(g_native_prompt_mutex);
    if (g_native_prompts.scene == scene && g_native_prompts.vtable == vtable &&
        now < g_native_prompts.refresh) return;
  }
  NativeMenuPrompts next{scene, vtable, {}, now + std::chrono::milliseconds(100)};
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  const auto read_word = [&](uint32_t address) {
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address));
  };
  const auto root = read_word(scene + 4);
  if (!root) return;
  constexpr uint32_t kNameOffset = 48;
  constexpr uint32_t kNameSpace = 48;
  const auto scratch = memory->SystemHeapAlloc(kNameOffset + kNameSpace);
  if (!scratch) return;
  const auto output = scratch + 32;
  const auto name = scratch + kNameOffset;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  auto* state = thread;
  for (size_t i = 0; i < names.size(); ++i) {
    if (names[i].empty() || (names[i].size() + 1) * sizeof(char16_t) > kNameSpace) continue;
    std::memset(memory->TranslateVirtual(name), 0, kNameSpace);
    rex::memory::store_and_swap<std::u16string_view>(memory->TranslateVirtual(name), names[i]);
    uint32_t handle=0;
    if(i==1&&(vtable==kHelpOptionsVtable||vtable==kPlayerSettingsVtable)){
      // TU5 native Help & Options 0x920A0A28 field +100 completes
      // the volume save/back path; Player Settings 0x92096F70 +84 is
      // Cancel (restores previous portrait), not Save & Exit (+76).
      const uint32_t offset=vtable==kHelpOptionsVtable?100u:84u;
      const uint32_t press=vtable==kHelpOptionsVtable?kHelpOptionsLayout.press_handler:kPlayerSettingsLayout.press_handler;
      if(!memory->Readable(scene,offset+4)||read_word(scene)!=vtable||
         !memory->Readable(vtable+28,4)||read_word(vtable+28)!=press)continue;
      handle=read_word(scene+offset);
    }else{
      uint64_t find_args[] = {root, name, output};
      if(dispatcher->ExecuteTrap(state,kFindElement,find_args,3)!=0)continue;
      handle=read_word(output);
    }
    if (!handle) continue;

    // Query the native control's show flag before painting its replacement.
    std::memset(memory->TranslateVirtual(scratch), 0, 48);
    uint64_t show_args[] = {scratch, output};
    dispatcher->ExecuteTrap(state, kInitGetShowMessage, show_args, 2);
    uint64_t send_args[] = {handle, scratch};
    dispatcher->ExecuteTrap(state, kSendXuiMessage, send_args, 2);
    const bool stats_portrait = vtable == kPlayerStatsVtable && i == 0;
    // The stock Avatar branch may hide this widget even when there is no
    // avatar. Our signed-in gamerpic fallback uses the authored bounds.
    if (!stats_portrait && !read_word(output)) continue;

    uint64_t position_args[] = {handle, output};
    if (dispatcher->ExecuteTrap(state, kGetElementPosition, position_args, 2) != 0) continue;
    const auto x = rex::memory::load_and_swap<float>(memory->TranslateVirtual(output));
    const auto y = rex::memory::load_and_swap<float>(memory->TranslateVirtual(output + 4));
    if (stats_portrait) {
      constexpr uint32_t kGetExtent = 0x9209CA90;
      if (!dispatcher->GetFunction(kGetExtent)) continue;
      uint64_t extent_args[]{handle, output, output + 4};
      if (int32_t(dispatcher->ExecuteTrap(state, kGetExtent, extent_args, 3)) < 0) continue;
      const auto w = rex::memory::load_and_swap<float>(memory->TranslateVirtual(output));
      const auto h = rex::memory::load_and_swap<float>(memory->TranslateVirtual(output + 4));
      if (!(x >= 0 && y >= 0 && w >= 12 && h >= 12 && w <= 200 && h <= 200 &&
            x + w <= 1280 && y + h <= 720)) continue;
      next.positions[i] = ImVec2{x * .75f, y * .75f};
      next.stats_portrait_size = {w * .75f, h * .75f};
      continue;
    }
    // The prompt icons sit 16 pixels inside their 1280x720 XUI controls.
    if (x > 0 && x < 1280 && y > 0 && y < 720) {
      next.positions[i] = ImVec2{(x + 16) * 0.75f, (y + 16) * 0.75f};
      next.handles[i] = handle;
    }
  }
  if (vtable == kPlayerSettingsVtable) {
    constexpr std::u16string_view preview = u"ipgamerpic";
    std::memset(memory->TranslateVirtual(name), 0, kNameSpace);
    rex::memory::store_and_swap<std::u16string_view>(memory->TranslateVirtual(name), preview);
    uint64_t find_args[] = {root, name, output};
    if (dispatcher->ExecuteTrap(state, kFindElement, find_args, 3) == 0) {
      const auto handle = read_word(output);
      if (handle) {
        std::memset(memory->TranslateVirtual(scratch), 0, 48);
        uint64_t show_args[] = {scratch, output};
        dispatcher->ExecuteTrap(state, kInitGetShowMessage, show_args, 2);
        uint64_t send_args[] = {handle, scratch};
        dispatcher->ExecuteTrap(state, kSendXuiMessage, send_args, 2);
        // The child has its own show flag even when an ancestor is hidden.
        // The stock scnCamera refresh uses the title's current portrait getter
        // (0x920AA048, 0 = Avatar, 1 = Gamerpic) and the live Video flag.
        constexpr uint32_t kPortraitGetter = 0x920AA048;
        constexpr uint32_t kPortraitTable = 0x924A8688, kActiveUserObject = 0x923EDF40;
        const auto readable = [&](uint32_t address) {
          return memory->Readable(address,1);
        };
        if (read_word(output) && dispatcher->GetFunction(kPortraitGetter) &&
            readable(kActiveUserObject + 4) && readable(kPortraitTable) &&
            readable(scene + 172)) {
          const auto user = read_word(kActiveUserObject + 4);
          if (user < 4) {
            uint64_t args[] = {kPortraitTable, user, 1};
            const auto mode = dispatcher->ExecuteTrap(state, kPortraitGetter, args, 3);
            next.settings_preview_visible = mode == 1 && *memory->TranslateVirtual(scene + 172) == 0;
          }
        }
      }
    }
  }
  memory->SystemHeapFree(scratch);

  std::lock_guard lock(g_native_prompt_mutex);
  g_native_prompts = next;
}



// Match the native list's visible row instances, not a fixed table grid. XUI
// recycles the instances while scrolling, so bind a queued click to the row,
// absolute index and XUID observed on screen.

struct LobbyCosmeticTile {
  uint64_t xuid = 0;
  ImVec2 row_min{}, row_max{}, photo{}, photo_extent{}, tag{}, tag_extent{};
};
std::mutex g_lobby_cosmetics_mutex;
std::array<LobbyCosmeticTile, 4> g_lobby_cosmetic_tiles{};
uint32_t g_lobby_cosmetic_scene = 0;

void ObserveLobbyCosmetics(uno::native015::Runtime& kernel, uint32_t scene) {
  {
    std::lock_guard lock(g_lobby_cosmetics_mutex);
    if (!scene) {
      if (g_lobby_cosmetic_scene) { g_lobby_cosmetic_scene = 0; g_lobby_cosmetic_tiles = {}; }
      return;
    }
  }
  static uint32_t previous = 0;
  static auto next = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (scene == previous && now < next) return;
  previous = scene;
  next = now + std::chrono::milliseconds(100);
  std::array<LobbyCosmeticTile, 4> tiles{};
  const auto probe = [&] {
    constexpr uint32_t kLobbyManager = 0x9242E4B0, kLobbySeatOrder = 0x923EDF04;
    constexpr uint32_t kVisualItem = 0x9209CB00, kItemRoot = 0x921D6098, kGetExtent = 0x9209CA90;
    auto* thread = uno::native015::ThreadState::Get();
    uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
    uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
    if (!thread) return;
    auto* state = thread;
    const auto mapped = [&](uint32_t a, uint32_t n) {
      return memory->Readable(a,n);
    };
    const auto word = [&](uint32_t a) {
      return mapped(a, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a)) : 0u;
    };
    const auto call = [&](uint32_t fn, auto... args) {
      uint64_t a[]{uint64_t(args)...};
      return dispatcher->ExecuteTrap(state, fn, a, sizeof...(args));
    };
    for (auto f : {kVisualItem, kItemRoot, kGetExtent, kGetElementPosition, kFindElement})
      if (!dispatcher->GetFunction(f)) return;
    if (!mapped(scene, 124) || word(scene) != kGameLobbyVtable) return;
    const uint32_t wrapper = word(scene + 120);
    const auto list = mapped(wrapper, 8) ? word(wrapper + 4) : 0;
    const auto manager = word(kLobbyManager), boss = word(manager);
    const auto find_player = mapped(boss, 208) ? word(boss + 204) : 0;
    if (!list || !find_player || !dispatcher->GetFunction(find_player)) return;

    const uint32_t scratch = memory->SystemHeapAlloc(96);
    if (!scratch) return;
    struct Scratch { decltype(memory) mem; uint32_t p; ~Scratch() { mem->SystemHeapFree(p); } } scoped{memory, scratch};
    const auto point = [&](uint32_t h, bool extent = false) -> std::optional<ImVec2> {
      if (!h) return {};
      std::memset(memory->TranslateVirtual(scratch), 0, 16);
      const auto r = extent ? call(kGetExtent, h, scratch, scratch + 4)
                            : call(kGetElementPosition, h, scratch);
      if (int32_t(r) < 0) return {};
      const auto f = [&](uint32_t a) { return rex::memory::load_and_swap<float>(memory->TranslateVirtual(a)); };
      const ImVec2 v{f(scratch), f(scratch + 4)};
      if (!std::isfinite(v.x) || !std::isfinite(v.y)) return {};
      return v;
    };
    const auto find_child = [&](uint32_t h, std::u16string_view name) -> uint32_t {
      std::memset(memory->TranslateVirtual(scratch + 32), 0, 64);
      rex::memory::store_and_swap<std::u16string_view>(memory->TranslateVirtual(scratch + 48), name);
      return int32_t(call(kFindElement, h, scratch + 48, scratch + 32)) >= 0 ? word(scratch + 32) : 0;
    };
    const auto origin = point(list);
    if (!origin) return;
    const auto absolute = [](ImVec2 a, ImVec2 b = {}) {
      return ImVec2{(a.x + b.x) * .75f, (a.y + b.y) * .75f};
    };
    for (uint32_t i = 0; i < tiles.size(); ++i) {
      const uint32_t visual = uint32_t(call(kVisualItem, list, i));
      if (!visual) continue;
      const auto row = point(visual), extent = point(visual, true);
      if (!row || !extent || extent->x < 12 || extent->x > 1280 || extent->y < 12 || extent->y > 720) continue;
      // Native Gamer Card uses this exact seat mapping and participant XUID virtual.
      const auto player = uint32_t(call(find_player, manager, word(kLobbySeatOrder + 4 * i)));
      const auto vtable = word(player);
      const auto get_xuid = mapped(vtable, 16) ? word(vtable + 12) : 0;
      if (!get_xuid || !dispatcher->GetFunction(get_xuid)) continue;
      const auto xuid = uint64_t(call(get_xuid, player));
      if (!xuid || xuid == UINT64_MAX) continue;
      std::memset(memory->TranslateVirtual(scratch + 32), 0, 4);
      if (int32_t(call(kItemRoot, visual, scratch + 32)) < 0) continue;
      const auto item_root = word(scratch + 32);
      if (!item_root) continue;
      const auto pic = find_child(item_root, u"graphic_GamerPic"), title = find_child(item_root, u"graphic_GamerTag");
      const auto pic_pos = point(pic), pic_size = point(pic, true);
      if (!pic_pos || !pic_size || pic_size->x < 8 || pic_size->y < 8 ||
          pic_size->x > extent->x || pic_size->y > extent->y) continue;
      const ImVec2 row_at{origin->x + row->x, origin->y + row->y};
      auto& tile = tiles[i];
      tile = {xuid, absolute(row_at), absolute(row_at, *extent),
              absolute(row_at, *pic_pos), absolute(*pic_size)};
      const auto name_at = point(title), name_size = point(title, true);
      if (name_at && name_size && name_size->x >= 20 && name_size->x <= extent->x &&
          name_size->y >= 8 && name_size->y <= extent->y) {
        tile.tag = absolute(row_at, *name_at);
        tile.tag_extent = absolute(*name_size);
      }
    }
  };
  probe();
  std::lock_guard lock(g_lobby_cosmetics_mutex);
  g_lobby_cosmetic_scene = scene;
  g_lobby_cosmetic_tiles = tiles;
}

}  // namespace
extern "C" uint32_t UnoMyScoreRank(uint64_t* xuid);
extern "C" uint32_t UnoBoardView();
namespace {
struct LeaderboardPointerRow {
  uint32_t index = 0, handle = 0;
  uint64_t xuid = 0;
  ImVec2 min{}, max{};
};
struct LeaderboardPointerFrame {
  uint64_t key = 0;
  uint32_t list = 0;
  std::vector<LeaderboardPointerRow> rows;
  ImVec2 min{}, max{};
  std::optional<unsigned> tab;
};
struct LeaderboardPointerClick { uint64_t key = 0; uint32_t list = 0; LeaderboardPointerRow row; };
std::mutex g_leaderboard_pointer_mutex;
LeaderboardPointerFrame g_leaderboard_pointer_frame;
LeaderboardPointerClick g_leaderboard_pointer_click;
struct LeaderboardPointerScroll { uint64_t key = 0; uint32_t list = 0; int step = 0; };
LeaderboardPointerScroll g_leaderboard_pointer_scroll;
#if defined(UNO_ANDROID_PORT)
struct NativeLeaderboardTabRequest { uint64_t key = 0; unsigned view = 0; };
NativeLeaderboardTabRequest g_android_board_tab_request;

// TU5 native event 22547 increments the board index; 22546 decrements it.
struct AndroidBoardNavigation { uint32_t event = 0; unsigned steps = 0; };
constexpr AndroidBoardNavigation AndroidBoardRoute(unsigned active, unsigned target) {
  if (active >= 4 || target >= 4 || active == target) return {};
  const unsigned forward = (target + 4 - active) % 4;
  return forward <= 2 ? AndroidBoardNavigation{22547, forward}
                      : AndroidBoardNavigation{22546, 1};
}

#endif


void ObserveLeaderboardPointer(uno::native015::Runtime& kernel, uint64_t key) {
  LeaderboardPointerClick tap;
  LeaderboardPointerScroll scroll;
  NativeLeaderboardTabRequest tab;
  {
    std::lock_guard lock(g_leaderboard_pointer_mutex);
    tab=std::exchange(g_android_board_tab_request,{});
    tap = std::exchange(g_leaderboard_pointer_click, {});
    scroll = std::exchange(g_leaderboard_pointer_scroll, {});
    if (!key || uint32_t(key >> 32) != kLeaderboardsVtable) {
      if (g_leaderboard_pointer_frame.key) g_leaderboard_pointer_frame = {};
      return;
    }
  }
  static uint64_t previous_key = 0;
  static auto next_update = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (!tap.key && !scroll.key && !tab.key && key == previous_key && now < next_update) return;
  previous_key = key;
  next_update = now + std::chrono::milliseconds(120);
  LeaderboardPointerFrame frame;
  const auto probe = [&] {
    constexpr uint32_t kPressed = 0x920A18D0, kItemCount = 0x920A27A8;
    constexpr uint32_t kTopItem = 0x9209ED80, kVisibleCount = 0x9209EDD0, kVisualItem = 0x9209CB00;
    constexpr uint32_t kGetRowData = 0x920938B8, kGetExtent = 0x9209CA90, kSetTopItem = 0x9209EE78;
    constexpr uint32_t kBoardModel = 0x923EFC88;
    auto* thread = uno::native015::ThreadState::Get();
    uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
    uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
    if (!thread || rexglue_guide::IsOpen()) return;
    auto* state = thread;
    const auto readable = [&](uint32_t addr, uint32_t size) {
      return memory->Readable(addr,size);
    };
    const auto word = [&](uint32_t a) {
      return readable(a, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a)) : 0u;
    };
    const auto call = [&](uint32_t fn, auto... args) -> uint32_t {
      uint64_t a[]{uint64_t(args)...};
      return uint32_t(dispatcher->ExecuteTrap(state, fn, a, sizeof...(args)));
    };
    for (auto fn : {kPressed, kItemCount, kTopItem, kVisibleCount, kVisualItem, kGetRowData, kGetExtent,
                    kGetElementPosition, kGetListSelection, kSetListSelection})
      if (!dispatcher->GetFunction(fn)) return;
    const uint32_t scene = uint32_t(key);
    if (scene > UINT32_MAX - 140 || word(scene) != kLeaderboardsVtable ||
        word(kLeaderboardsVtable + 28) != kPressed) return;
    const auto wrapper = word(scene + 136);
    if (!wrapper || wrapper > UINT32_MAX - 7) return;
    const auto list = word(wrapper + 4);
    if (!list) return;
    frame.key = key;
    frame.list = list;
#if defined(UNO_ANDROID_PORT)
    // Stock TU5 bumper handler maps native indices 0..3 to views
    // Single Player, Player Match, Ranked Match and TrueSkill respectively.
    constexpr uint32_t kBoardIndex = kBoardModel + 32092, kStockBrowse = 0x920A1AA0;
    const uint32_t tab_scratch = memory->SystemHeapAlloc(24);
    if (tab_scratch) {
      std::memset(memory->TranslateVirtual(tab_scratch), 0, 24);
      const auto active = word(kBoardIndex);
      if (readable(kBoardIndex, 4) && active < 4) {
        frame.tab = active;
        if (tab.key == key && tab.view < 4 && tab.view != active &&
            word(kLeaderboardsVtable + 36) == kStockBrowse && dispatcher->GetFunction(kStockBrowse)) {
          const auto route = AndroidBoardRoute(active, tab.view);
          for (unsigned i = 0; i < route.steps; ++i) {
            std::memset(memory->TranslateVirtual(tab_scratch), 0, 24);
            rex::memory::store_and_swap<uint32_t>(memory->TranslateVirtual(tab_scratch), route.event);
            call(kStockBrowse, scene, tab_scratch);
          }
          const auto selected = word(kBoardIndex);
          if (selected < 4) frame.tab = selected;
          memory->SystemHeapFree(tab_scratch);
          return;  // The native event may have switched to a different list instance.
        }
      }
      memory->SystemHeapFree(tab_scratch);
    }
#endif
    const int count = int32_t(call(kItemCount, list)), visible = int32_t(call(kVisibleCount, list));
    int top = int32_t(call(kTopItem, list));
    if (count <= 0 || top < 0 || top >= count || visible <= 0 || visible > 48) return;
    if (scroll.key == key && scroll.list == list && scroll.step && dispatcher->GetFunction(kSetTopItem)) {
      const auto next = std::clamp(int64_t(top) + scroll.step, int64_t(0),
                                   std::max(int64_t(top), int64_t(count) - visible));
      if (next != top) {
        call(kSetTopItem, list, next);
        top = int32_t(call(kTopItem, list));
        if (top < 0 || top >= count) return;
      }
    }
    const int end = top + std::min(visible, count - top);
    const auto xuid_at = [&](uint32_t index) {
      const auto data = call(kGetRowData, kBoardModel, index);
      return data && data <= UINT32_MAX - 32 && readable(data + 24, 8)
          ? rex::memory::load_and_swap<uint64_t>(memory->TranslateVirtual(data + 24)) : uint64_t(0);
    };

    const uint32_t scratch = memory->SystemHeapAlloc(32);
    if (!scratch) return;
    struct Scratch {
      decltype(memory) mem;
      uint32_t address;
      ~Scratch() { mem->SystemHeapFree(address); }
    } scoped{memory, scratch};
    const auto xy = [&](uint32_t handle, bool extent) -> std::optional<ImVec2> {
      std::memset(memory->TranslateVirtual(scratch), 0, 16);
      const auto ret = extent ? call(kGetExtent, handle, scratch, scratch + 4)
                              : call(kGetElementPosition, handle, scratch);
      if (int32_t(ret) < 0) return {};
      const float x = rex::memory::load_and_swap<float>(memory->TranslateVirtual(scratch));
      const float y = rex::memory::load_and_swap<float>(memory->TranslateVirtual(scratch + 4));
      if (!std::isfinite(x) || !std::isfinite(y)) return {};
      return ImVec2{x, y};
    };
    const auto origin = xy(list, false), list_extent = xy(list, true);
    if (!origin || !list_extent || list_extent->x <= 0 || list_extent->x > 1280 ||
        list_extent->y <= 0 || list_extent->y > 720) return;
    frame.min = {origin->x * 0.75f, origin->y * 0.75f};
    frame.max = {(origin->x + list_extent->x) * 0.75f, (origin->y + list_extent->y) * 0.75f};
    for (int i = top; i < end; ++i) {
      const uint32_t handle = call(kVisualItem, list, i);
      if (!handle) continue;
      const auto at = xy(handle, false), extent = xy(handle, true);
      if (!at || !extent || extent->x <= 5 || extent->y <= 4) continue;
      const auto left = std::max(at->x, 0.f), upper = std::max(at->y, 0.f);
      const auto right = std::min(at->x + extent->x, list_extent->x);
      const auto lower = std::min(at->y + extent->y, list_extent->y);
      if (right <= left || lower <= upper) continue;
      const auto xuid = xuid_at(uint32_t(i));
      // My Score: your row is first and was sent as rank 1; show the real one.
      if (i == 0 && xuid) {
        uint64_t mine = 0;
        const uint32_t rank = UnoMyScoreRank(&mine);
        const auto data = call(kGetRowData, kBoardModel, 0u);
        if (rank > 1 && xuid == mine && word(data) == 1)
          rex::memory::store_and_swap<uint32_t>(memory->TranslateVirtual(data), rank);
      }
      if (!xuid) continue;
      constexpr float scale = 0.75f;
      frame.rows.push_back({uint32_t(i), handle, xuid,
          {(origin->x + left) * scale, (origin->y + upper) * scale},
          {(origin->x + right) * scale, (origin->y + lower) * scale}});
    }
    if (tap.key != key || tap.list != list) return;
    const auto matches = [&](const LeaderboardPointerRow& row) {
      return row.index == tap.row.index && row.handle == tap.row.handle && row.xuid == tap.row.xuid;
    };
    if (std::none_of(frame.rows.begin(), frame.rows.end(), matches)) return;
    const uint32_t user = word(kActiveMenuUser) & 0xff;
    if (user >= 4) return;
    if (call(kGetListSelection, list) != tap.row.index)
      call(kSetListSelection, list, tap.row.index);
    if (call(kGetListSelection, list) != tap.row.index || xuid_at(tap.row.index) != tap.row.xuid) return;
    std::memset(memory->TranslateVirtual(scratch), 0, 8);
    *memory->TranslateVirtual(scratch) = uint8_t(user);
    call(kPressed, scene, list, scratch, scratch + 4);
  };
  probe();
  std::lock_guard lock(g_leaderboard_pointer_mutex);
  g_leaderboard_pointer_frame = std::move(frame);
}

bool QueueLeaderboardPointerRow(uint64_t key, float x, float y) {
  std::lock_guard lock(g_leaderboard_pointer_mutex);
  if (!key || key != g_leaderboard_pointer_frame.key) return false;
  const LeaderboardPointerRow* hit = nullptr;
  for (const auto& row : g_leaderboard_pointer_frame.rows) {
    if (x < row.min.x || x >= row.max.x || y < row.min.y || y >= row.max.y) continue;
    if (hit) return false;  // No action for overlapping native controls.
    hit = &row;
  }
  if (!hit) return false;
  g_leaderboard_pointer_click = {key, g_leaderboard_pointer_frame.list, *hit};
  return true;
}

#if defined(UNO_ANDROID_PORT)
bool QueueAndroidLeaderboardTab(uint64_t key,float x,float y) {
  if (!uno::android_ui::TouchControlsEnabled()) return false;
  std::lock_guard lock(g_leaderboard_pointer_mutex);
  const auto& f = g_leaderboard_pointer_frame;
  if (!key || key != f.key || !f.tab || *f.tab >= 4 ||
      !std::isfinite(x) || !std::isfinite(y)) return false;
  // Stock TU5 leaderboard tabs, observed in the original 1280x720 menu.
  // Menu coordinates are 960x540. Use the visible interiors only; never
  // intercept the native Next View filter directly beneath them.
  constexpr std::array<std::array<float, 2>, 4> stock_tabs{{
      {326.f*.75f, 500.f*.75f}, {518.f*.75f, 675.f*.75f},
      {691.f*.75f, 848.f*.75f}, {865.f*.75f, 1023.f*.75f}}};
  if (y < 112.f*.75f || y >= 177.f*.75f) return false;
  unsigned tab = 4;
  for (unsigned i = 0; i < stock_tabs.size(); ++i)
    if (x >= stock_tabs[i][0] && x < stock_tabs[i][1]) { tab = i; break; }
  if (tab == 4) return false;
  if (tab == *f.tab) {
    if (g_android_board_tab_request.key == key) g_android_board_tab_request = {};
  } else {
    g_android_board_tab_request = {key, tab};
  }
  return true;
}
#endif

void QueueLeaderboardPointerScroll(uint64_t key, float x, float y, float wheel) {
  if (!std::isfinite(wheel) || std::abs(wheel) < 0.01f) return;
  std::lock_guard lock(g_leaderboard_pointer_mutex);
  const auto& f = g_leaderboard_pointer_frame;
  if (!key || key != f.key || x < f.min.x || x >= f.max.x || y < f.min.y || y >= f.max.y) return;
#if defined(UNO_ANDROID_PORT)
  // A finger drag sends many small deltas; move one row per half detent.
  static float travel = 0.f;
  travel += wheel;
  const int rows = static_cast<int>(travel / 0.5f);
  if (!rows) return;
  travel -= rows * 0.5f;
  const int step = -rows;
#else
  const int step = wheel < 0 ? 1 : -1;
#endif
  auto& scroll = g_leaderboard_pointer_scroll;
  const bool same = scroll.key == key && scroll.list == f.list;
  scroll = {key, f.list, std::clamp((same ? scroll.step : 0) + step, -3, 3)};
}

// The stock TU5 leaderboard footer shows the A prompt on btnSelect, but the
// press virtual opens a gamer card only for the active leaderboard list.
uint32_t NativeLeaderboardCardTarget(uno::native015::Runtime& kernel, uint32_t scene) {
  constexpr uint32_t kNativeBoardCount = 0x920A27A8;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  auto* thread = uno::native015::ThreadState::Get();
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  if (!thread || !dispatcher->GetFunction(kNativeBoardCount) ||
      !dispatcher->GetFunction(kGetListSelection)) return 0;
  const auto read = [&](uint32_t address) -> uint32_t {
    if (!address || address > UINT32_MAX - 3 || address % sizeof(uint32_t)) return 0;
    if (!memory->Readable(address,4)) return 0;
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address));
  };
  if (!scene || scene > UINT32_MAX - 140 || read(scene) != kLeaderboardsVtable) return 0;
  const uint32_t wrapper = read(scene + 136);
  const uint32_t list = wrapper && wrapper <= UINT32_MAX - 7 ? read(wrapper + 4) : 0;
  if (!list) return 0;
  uint64_t args[]{list};
  auto* state = thread;
  const auto count = uint32_t(dispatcher->ExecuteTrap(state, kNativeBoardCount, args, 1));
  if (!count || count > INT32_MAX) return 0;
  const auto selected = uint32_t(dispatcher->ExecuteTrap(state, kGetListSelection, args, 1));
  return selected < count ? list : 0;
}

// TU5's Continue action uses the roster list handle rather than the
// visible Select caption. Invalid or not-yet-populated rows are not actionable.
uint32_t NativeSummaryContinueTarget(uno::native015::Runtime& kernel, uint32_t scene) {
  auto* thread = uno::native015::ThreadState::Get();
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  constexpr uint32_t kSummaryRoster = 0x92431CEC;
  constexpr uint32_t kSummarySeatForRow = 0x920A63B0;
  if (!thread || !dispatcher->GetFunction(kGetListSelection) ||
      !dispatcher->GetFunction(kSummarySeatForRow) || !scene || scene > UINT32_MAX - 87) return 0;
  const auto readable = [&](uint32_t a, uint32_t bytes) {
    if (!a || a % 4 || a > UINT32_MAX - (bytes - 1)) return false;
    return memory->Readable(a,bytes);
  };
  const auto word = [&](uint32_t a) {
    return readable(a, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a)) : 0u;
  };
  const auto wrapper = word(scene + 84);
  if (!readable(wrapper, 8)) return 0;
  const auto list = word(wrapper + 4);
  const auto first = word(kSummaryRoster + 52), last = word(kSummaryRoster + 56);
  if (!list || !first || last <= first || (last - first) % 4 || last - first > 16 ||
      !readable(first, last - first)) return 0;
  const auto count = (last - first) / 4;
  uint64_t select[]{list, 0};
  auto* state = thread;
  const auto selected = dispatcher->ExecuteTrap(state, kGetListSelection, select, 2);
  if (selected >= count) return 0;
  uint64_t order[]{wrapper, selected};
  const auto seat = dispatcher->ExecuteTrap(state, kSummarySeatForRow, order, 2);
  if (seat >= count || !readable(word(first + uint32_t(seat) * 4), 56)) return 0;
  return list;
}

bool DesktopEscapeBack(uint32_t vtable) {
  return vtable == kPlayerStatsVtable || vtable == kHowToPlayVtable ||
         vtable == kCreditsVtable || vtable == kAboutVtable ||
         vtable == kHelpOptionsVtable || vtable == kPlayerSettingsVtable;
}

bool DesktopMenuGlyphs(uint32_t vtable) {
  switch (vtable) {
#if defined(UNO_ANDROID_PORT)
    case kRoundSummaryVtable:
#endif
    case kHowToPlayVtable: case kGameSummaryVtable: case kLeaderboardsVtable:
    case kQuickMatchVtable: case kGameConnectVtable: case kGameListVtable:
    case kGameFilterVtable: case kGameLobbyVtable: case kGameRulesVtable:
    case kMultiplayerVtable: case kGameExitVtable:
      return true;
    default: return false;
  }
}

// Clickable rows of the lobby browser and player cards of the lobby and the
// summaries, read from the title's own XUI lists as they are on screen.
struct ListRow { uint32_t index = 0; ImVec2 min{}, max{}; };
struct ListRows { uint64_t key = 0; uint32_t list = 0; std::vector<ListRow> rows; };
std::mutex g_list_rows_mutex;
ListRows g_list_rows;
struct ListRowClick { uint64_t key = 0; uint32_t list = 0, index = 0; };
ListRowClick g_list_row_click;

bool QueueListRow(uint64_t key, float x, float y) {
  std::lock_guard lock(g_list_rows_mutex);
  if (!key || key != g_list_rows.key) return false;
  for (const auto& row : g_list_rows.rows) {
    if (x < row.min.x || x >= row.max.x || y < row.min.y || y >= row.max.y) continue;
    g_list_row_click = {key, g_list_rows.list, row.index};
    return true;
  }
  return false;
}

void ObserveListRows(uno::native015::Runtime& kernel, uint64_t key) {
  const auto vtable = uint32_t(key >> 32);
  const auto scene = uint32_t(key);
  ListRowClick click;
  {
    std::lock_guard lock(g_list_rows_mutex);
    click = std::exchange(g_list_row_click, {});
    if (!key || !PulsesPrompts(vtable)) {
      g_list_rows = {};
      return;
    }
  }
  static uint64_t previous = 0;
  static auto next = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (!click.key && key == previous && now < next) return;
  previous = key;
  next = now + std::chrono::milliseconds(150);
  ListRows frame{key, 0, {}};
  const auto probe = [&] {
    constexpr uint32_t kVisualItem = 0x9209CB00, kGetExtent = 0x9209CA90, kItemCount = 0x920A27A8;
    auto* thread = uno::native015::ThreadState::Get();
    uno::native015::Memory memory(kernel);
    uno::native015::Dispatcher dispatcher(kernel);
    if (!thread || rexglue_guide::IsOpen()) return;
    for (auto fn : {kVisualItem, kGetExtent, kItemCount, kGetElementPosition, kFindElement,
                    kGetListSelection, kSetListSelection})
      if (!dispatcher.GetFunction(fn)) return;
    const auto word = [&](uint32_t a) {
      return memory.Readable(a, 4) ? rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(a)) : 0u;
    };
    const auto call = [&](uint32_t fn, auto... args) -> uint32_t {
      uint64_t a[]{uint64_t(args)...};
      return uint32_t(dispatcher.ExecuteTrap(thread, fn, a, sizeof...(args)));
    };
    if (word(scene) != vtable) return;
    const uint32_t root = word(scene + 4);
    if (!root) return;
    const uint32_t scratch = memory.SystemHeapAlloc(96);
    if (!scratch) return;
    struct Scratch { uno::native015::Memory& mem; uint32_t p; ~Scratch() { mem.SystemHeapFree(p); } } scoped{memory, scratch};
    const auto find = [&](uint32_t parent, std::u16string_view name) -> uint32_t {
      std::memset(memory.TranslateVirtual(scratch + 32), 0, 64);
      rex::memory::store_and_swap<std::u16string_view>(memory.TranslateVirtual(scratch + 48), name);
      return int32_t(call(kFindElement, parent, scratch + 48, scratch + 32)) >= 0 ? word(scratch + 32) : 0;
    };
    const auto point = [&](uint32_t h, bool extent) -> std::optional<ImVec2> {
      std::memset(memory.TranslateVirtual(scratch), 0, 16);
      const auto result = extent ? call(kGetExtent, h, scratch, scratch + 4)
                                 : call(kGetElementPosition, h, scratch);
      if (int32_t(result) < 0) return {};
      const auto read = [&](uint32_t a) { return rex::memory::load_and_swap<float>(memory.TranslateVirtual(a)); };
      const ImVec2 v{read(scratch), read(scratch + 4)};
      if (!std::isfinite(v.x) || !std::isfinite(v.y)) return {};
      return v;
    };
    frame.list = find(root, vtable == kGameListVtable ? u"lstGames" : u"lstPlayers");
    if (!frame.list) return;
    const auto origin = point(frame.list, false);
    const int count = int32_t(call(kItemCount, frame.list));
    if (!origin || count <= 0 || count > 64) return;
    for (int i = 0; i < count; ++i) {
      const uint32_t visual = call(kVisualItem, frame.list, i);
      if (!visual) continue;
      const auto at = point(visual, false), size = point(visual, true);
      if (!at || !size || size->x < 12 || size->x > 1280 || size->y < 12 || size->y > 720) continue;
      const ImVec2 min{(origin->x + at->x) * .75f, (origin->y + at->y) * .75f};
      frame.rows.push_back({uint32_t(i), min, {min.x + size->x * .75f, min.y + size->y * .75f}});
    }
    if (click.key != key || click.list != frame.list || click.index >= uint32_t(count)) return;
    if (call(kGetListSelection, frame.list) != click.index)
      call(kSetListSelection, frame.list, click.index);
    if (call(kGetListSelection, frame.list) != click.index || vtable != kGameListVtable) return;
    // A click on a lobby joins it; a player card is only highlighted.
    const uint32_t user = word(kActiveMenuUser) & 0xff;
    std::lock_guard lock(g_native_prompt_mutex);
    if (!g_prompt_keys.scene)
      g_prompt_keys = {key, user < 4 ? user : 0u, {uint16_t(0x5800)}, 0, false,
                       std::chrono::steady_clock::now() + std::chrono::milliseconds(600)};
  };
  probe();
  std::lock_guard lock(g_list_rows_mutex);
  g_list_rows = std::move(frame);
}

void ApplyNativePointerTap(uno::native015::Runtime& kernel, uint64_t key) {
  NativePointerTap tap;
  uint32_t target = 0;
  {
    std::lock_guard lock(g_native_prompt_mutex);
    tap = std::exchange(g_native_pointer_tap, {});
    if (!key || tap.scene != key || g_native_prompts.scene != uint32_t(key) ||
        g_native_prompts.vtable != uint32_t(key >> 32) || tap.index >= g_native_prompts.handles.size()) return;
    target = g_native_prompts.handles[tap.index];
  }
  if (!target || rexglue_guide::IsOpen()) return;
  const auto vtable = uint32_t(key >> 32);
  if (!tap.keyboard_back && PulsesPrompts(vtable)) {
    // Prompt slots are A, B, X, Y, right bumper, Start.
    static constexpr std::array<uint16_t, 6> kPadKeys{0x5800, 0x5801, 0x5802, 0x5803, 0x5804, 0x5814};
    uno::native015::Memory memory(kernel);
    if (tap.index >= kPadKeys.size() || !memory.Readable(kActiveMenuUser, 4)) return;
    const uint32_t user = rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(kActiveMenuUser)) & 0xff;
    std::lock_guard lock(g_native_prompt_mutex);
    if (!g_prompt_keys.scene)
      g_prompt_keys = {key, user < 4 ? user : 0u, {kPadKeys[tap.index]}, 0, false,
                       std::chrono::steady_clock::now() + std::chrono::milliseconds(600)};
    return;
  }
  if (tap.keyboard_back ? !DesktopEscapeBack(vtable) : !DesktopMenuGlyphs(vtable)) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  const auto read = [memory](uint32_t a) {
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));
  };
  uint32_t method = 0;
  for (uint32_t off = 0; off < 0x58; off += 4) {
    if (read(kMainMenuVtable + off) == kMainMenuPress &&
        read(kHelpOptionsVtable + off) == kHelpOptionsLayout.press_handler) {
      method = read(vtable + off);
      break;
    }
  }
  if (!method || !dispatcher->GetFunction(method)) return;
  if(tap.keyboard_back&&(vtable==kHelpOptionsVtable||vtable==kPlayerSettingsVtable)){
    const uint32_t offset=vtable==kHelpOptionsVtable?100u:84u;
    const uint32_t press=vtable==kHelpOptionsVtable?kHelpOptionsLayout.press_handler:kPlayerSettingsLayout.press_handler;
    if(method!=press||!memory->Readable(uint32_t(key),offset+4)||
       read(uint32_t(key))!=vtable||read(uint32_t(key)+offset)!=target)return;
  }
  if (vtable == kLeaderboardsVtable && tap.index == 0) {
    if (method != 0x920A18D0 || !(target = NativeLeaderboardCardTarget(kernel, uint32_t(key)))) return;
  }
  const auto user = read(kActiveMenuUser) & 0xff;
  const bool game_continue = vtable == kGameSummaryVtable && tap.index == 0;
  if (game_continue && (method != 0x920A0230 || !(target = NativeSummaryContinueTarget(kernel, uint32_t(key)))))
    return;
  const auto menu_user = PointerMenuUser(dispatcher, thread, read(uint32_t(key) + 4), user);
  if (!menu_user && !game_continue) return;
  const uint32_t event = memory->SystemHeapAlloc(8);
  if (!event) return;
  std::memset(memory->TranslateVirtual(event), 0, 8);
  *memory->TranslateVirtual(event) = static_cast<uint8_t>(menu_user && *menu_user < 4 ? *menu_user : 0u);
  uint64_t args[]{uint32_t(key), target, event, event + 4};
  dispatcher->ExecuteTrap(thread, method, args, 4);
  memory->SystemHeapFree(event);
}


struct PrivateSeatsControl {
  uint64_t scene = 0;
  uint32_t handle = 0;
  ImVec2 position{};
  ImVec2 extent{};
  int minimum = 0, maximum = 0, current = 0;
  bool focused = false;
};
std::mutex g_private_seats_mutex;
PrivateSeatsControl g_private_seats;
struct PrivateSeatsAction {
  uint64_t scene = 0;
  std::optional<int> value;
  bool focus = false;
};
PrivateSeatsAction g_private_seats_action;

void ObservePrivateSeats(uno::native015::Runtime& kernel, uint64_t scene_key) {
  PrivateSeatsAction action;
  {
    std::lock_guard lock(g_private_seats_mutex);
    action = std::exchange(g_private_seats_action, {});
    if (uint32_t(scene_key >> 32) != kGameModeVtable) {
      g_private_seats = {};
      return;
    }
  }
  static uint64_t seen_scene = 0;
  static auto refresh_at = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (scene_key == seen_scene && !action.focus && !action.value && now < refresh_at) return;
  seen_scene = scene_key;
  refresh_at = now + std::chrono::milliseconds(80);
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  const auto mapped = [&](uint32_t ptr, uint32_t bytes) {
    if (!ptr || !bytes || ptr > UINT32_MAX - bytes) return false;
    return memory->Readable(ptr,bytes);
  };
  const auto word = [&](uint32_t ptr) {
    return mapped(ptr, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(ptr)) : 0u;
  };
  const auto real = [&](uint32_t ptr) {
    return mapped(ptr, 4) ? rex::memory::load_and_swap<float>(memory->TranslateVirtual(ptr)) : 0.0f;
  };
  PrivateSeatsControl control;
  const uint32_t scene = uint32_t(scene_key), root = word(scene + 4);
  if (!root) return;
  constexpr uint32_t kXuiCast = 0x921D3360;
  constexpr uint32_t kXuiSliderClass = 0x923FAD24;
  constexpr uint32_t kXuiElementClass = 0x923F9428;
  constexpr uint32_t kSetSlider = 0x921D4CD8;
  constexpr std::u16string_view name = u"sliPrivateSeats";
  const auto scratch = memory->SystemHeapAlloc(96);
  if (!scratch) return;
  auto* state = thread;
  const auto probe = [&] {
    std::memset(memory->TranslateVirtual(scratch), 0, 96);
    rex::memory::store_and_swap<std::u16string_view>(memory->TranslateVirtual(scratch + 48), name);
    uint64_t find[]{root, scratch + 48, scratch + 32};
    if (dispatcher->ExecuteTrap(state, kFindElement, find, 3) != 0) return;
    const auto handle = word(scratch + 32);
    if (!handle || !word(kXuiSliderClass) || !word(kXuiElementClass)) return;
    uint64_t slider_cast[]{handle, word(kXuiSliderClass)};
    uint64_t element_cast[]{handle, word(kXuiElementClass)};
    const auto slider = uint32_t(dispatcher->ExecuteTrap(state, kXuiCast, slider_cast, 2));
    const auto element = uint32_t(dispatcher->ExecuteTrap(state, kXuiCast, element_cast, 2));
    if (!mapped(slider, 28) || !mapped(element, 20)) return;

    uint64_t init[]{scratch, scratch + 32};
    dispatcher->ExecuteTrap(state, kInitGetShowMessage, init, 2);
    uint64_t show[]{handle, scratch};
    dispatcher->ExecuteTrap(state, kSendXuiMessage, show, 2);
    if (!word(scratch + 32)) return;
    uint64_t pos[]{handle, scratch + 32};
    if (dispatcher->ExecuteTrap(state, kGetElementPosition, pos, 2) != 0) return;
    const float x = real(scratch + 32), y = real(scratch + 36);
    const float w = real(element + 12), h = real(element + 16);
    const int min = int32_t(word(slider + 16)), max = int32_t(word(slider + 20));
    const int current = int32_t(word(slider + 24));
    if (!(x >= 0 && y >= 0 && w >= 24 && w <= 430 && h >= 6 && h <= 120 &&
          x + w <= 1280 && y + h <= 720) ||
        min < 0 || max > 4 || max <= min || current < min || current > max) return;
    const auto user = word(kActiveMenuUser) & 0xFF;
    if (user >= 4) return;
    uint64_t focus_arg[]{user};
    const auto focused = uint32_t(dispatcher->ExecuteTrap(state, kGetFocus, focus_arg, 1));
    uint64_t contains[]{handle, focused};
    bool focused_here = focused == handle ||
        (focused && dispatcher->ExecuteTrap(state, kContainsElement, contains, 2) == 1);
    if (action.scene == scene_key && !rexglue_guide::IsOpen()) {
      if (action.focus && !focused_here) {
        uint64_t focus[]{handle, user};
        focused_here = dispatcher->ExecuteTrap(state, kSetFocus, focus, 2) == 0;
      }
      if (action.value && focused_here) {
        const int next = std::clamp(*action.value, min, max);
        if (next != current) {
          uint64_t set[]{handle, static_cast<uint32_t>(next)};
          dispatcher->ExecuteTrap(state, kSetSlider, set, 2);
        }
      }
    }
    control = {scene_key, handle, {x * .75f, y * .75f}, {w * .75f, h * .75f},
               min, max, int32_t(word(slider + 24)), focused_here};
  };
  probe();
  memory->SystemHeapFree(scratch);
  std::lock_guard lock(g_private_seats_mutex);
  g_private_seats = control;
}

bool HandlePrivateSeatsPointer(uint64_t scene, float x, float y, bool clicked, bool down) {
  static uint64_t drag = 0;
  static int prior_stick = 0;
  if (drag != scene || !down) drag = 0;
  std::lock_guard lock(g_private_seats_mutex);
  const auto& c = g_private_seats;
  if (!scene || c.scene != scene || !c.handle || c.extent.x <= 0) {
    prior_stick = 0;
    return false;
  }
  const bool hover = x >= c.position.x - 12 && x <= c.position.x + c.extent.x + 12 &&
                     y >= c.position.y - 12 && y <= c.position.y + c.extent.y + 12;
  if (clicked && hover) drag = scene;
  if (drag) {
    const float t = std::clamp((x - c.position.x) / c.extent.x, 0.0f, 1.0f);
    g_private_seats_action = {scene, int(std::lround(c.minimum + t * (c.maximum - c.minimum))), true};
    return true;
  }
  if (hover && !c.focused) g_private_seats_action = {scene, {}, true};
  if (c.focused) {
    int count = 0, stick = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&count);
    for (int i = 0; pads && i < count && !stick; ++i) {
      if (auto* pad = SDL_GetGamepadFromID(pads[i])) {
        const auto value = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX);
        stick = value < -18000 ? -1 : value > 18000 ? 1 : 0;
      }
    }
    SDL_free(pads);
    if (stick && stick != prior_stick) g_private_seats_action = {scene, c.current + stick, false};
    prior_stick = stick;
  } else {
    prior_stick = 0;
  }
  return false;
}


// Native Help & Options volume slider input. The guest owns the actual value,
// range, focus, and change notification. No direct writes to saved settings.
struct VolumeSliderControl {
  uint32_t handle = 0;
  ImVec2 pos{}, extent{};
  int minimum = 0, maximum = 0, current = 0;
};
struct VolumeSliderAction {
  uint64_t scene = 0;
  uint32_t handle = 0;
  size_t index = 0;
  int value = 0;
};
std::mutex g_volume_mutex;
uint64_t g_volume_scene = 0;
std::array<VolumeSliderControl, 2> g_volume_sliders{};
VolumeSliderAction g_volume_action;
VolumeSliderAction g_volume_drag;

void ReleaseVolumeSliderPointer() {
  std::lock_guard lock(g_volume_mutex);
  g_volume_drag = {};
}

void CancelVolumeSliderPointer() {
  std::lock_guard lock(g_volume_mutex);
  g_volume_drag = {};
  g_volume_action = {};
}

void ObserveVolumeSliders(uno::native015::Runtime& kernel, uint64_t key) {
  VolumeSliderAction action;
  {
    std::lock_guard lock(g_volume_mutex);
    action = std::exchange(g_volume_action, {});
    if (uint32_t(key >> 32) != kHelpOptionsVtable) {
      g_volume_scene = 0;
      g_volume_sliders = {};
      g_volume_drag = {};
      return;
    }
  }
  static uint64_t previous = 0;
  static auto refresh = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (key == previous && !action.handle && now < refresh) return;
  const bool trace=std::getenv("UNO_015_MENU_TRACE")&&(key!=previous||action.handle);
  previous = key;
  refresh = now + std::chrono::milliseconds(80);
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  auto* state = thread;
  const auto mapped = [&](uint32_t ptr, uint32_t bytes) {
    if (!ptr || !bytes || ptr > UINT32_MAX - bytes) return false;
    return memory->Readable(ptr,bytes);
  };
  const auto word = [&](uint32_t ptr) {
    return mapped(ptr, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(ptr)) : 0u;
  };
  const auto real = [&](uint32_t ptr) {
    return mapped(ptr, 4) ? rex::memory::load_and_swap<float>(memory->TranslateVirtual(ptr)) : 0.0f;
  };
  const uint32_t scene = uint32_t(key);
  if (!mapped(scene, 112) || !word(scene + 4)) return;
  const uint32_t root = word(scene + 4);
  constexpr uint32_t kXuiCast = 0x921D3360;
  constexpr uint32_t kXuiSliderClass = 0x923FAD24;
  constexpr uint32_t kXuiElementClass = 0x923F9428;
  // Both native Help/Options initializers use this same stock value setter;
  // it clamps and emits the native value-changed message when the value differs.
  constexpr uint32_t kSetVolumeSlider = 0x921D4CD8;
  const auto scratch = memory->SystemHeapAlloc(64);
  if (!scratch) return;
  std::array<VolumeSliderControl, 2> controls{};
  for (size_t i = 0; i < controls.size(); ++i) {
    const auto handle=word(scene+kVolumeSliderFields[i]);
    if(trace)REXSYS_INFO("UNO volume trace: slot={} handle={:08X} root={:08X} sliderclass={:08X} elementclass={:08X}",i,handle,root,word(kXuiSliderClass),word(kXuiElementClass));
    if (!handle || !word(kXuiSliderClass) || !word(kXuiElementClass)) continue;
    uint64_t contains[]{root, handle};
    const auto contained=dispatcher->ExecuteTrap(state,kContainsElement,contains,2);
    if(trace)REXSYS_INFO("UNO volume trace: contains={:X}",contained);
    if (contained!=1)continue;
    uint64_t slider_cast[]{handle, word(kXuiSliderClass)};
    uint64_t element_cast[]{handle, word(kXuiElementClass)};
    const auto slider = uint32_t(dispatcher->ExecuteTrap(state, kXuiCast, slider_cast, 2));
    const auto element = uint32_t(dispatcher->ExecuteTrap(state, kXuiCast, element_cast, 2));
    if (!mapped(slider, 28) || !mapped(element, 20)) continue;
    std::memset(memory->TranslateVirtual(scratch), 0, 64);
    uint64_t init[]{scratch, scratch + 32};
    dispatcher->ExecuteTrap(state, kInitGetShowMessage, init, 2);
    uint64_t show[]{handle, scratch};
    dispatcher->ExecuteTrap(state, kSendXuiMessage, show, 2);
    if (!word(scratch + 32)) continue;
    uint64_t pos[]{handle, scratch + 32};
    if (dispatcher->ExecuteTrap(state, kGetElementPosition, pos, 2) != 0) continue;
    const float x = real(scratch + 32), y = real(scratch + 36);
    const float w = real(element + 12), h = real(element + 16);
    const int min = int32_t(word(slider + 16)), max = int32_t(word(slider + 20));
    const int cur = int32_t(word(slider + 24));
    if (!(x >= 0 && y >= 0 && w >= 20 && w <= 640 && h >= 5 && h <= 160 &&
          x + w <= 1280 && y + h <= 720) || min < 0 || max <= min ||
          max > 1000 || cur < min || cur > max) continue;
    if(trace)REXSYS_INFO("UNO volume trace: pos={} {} size={} {} value={} range={} {} queued={}",x,y,w,h,cur,min,max,action.value);
    if (action.scene == key && action.index == i && action.handle == handle &&
        !rexglue_guide::IsOpen()) {
      const auto user = PointerMenuUser(dispatcher, state, root, word(kActiveMenuUser) & 0xff);
      if (user) {
        uint64_t query[]{*user};
        const auto current_focus = uint32_t(dispatcher->ExecuteTrap(state, kGetFocus, query, 1));
        uint64_t child[]{handle,current_focus};
        uint64_t focus[]{handle,*user};
        const bool focused = current_focus == handle ||
            (current_focus && dispatcher->ExecuteTrap(state,kContainsElement,child,2) == 1) ||
            dispatcher->ExecuteTrap(state,kSetFocus,focus,2) == 0;
        if (focused) {
          int next = std::clamp(action.value, min, max);
          if (next != cur) {
            uint64_t set[]{handle, static_cast<uint32_t>(next)};
            const auto result=dispatcher->ExecuteTrap(state,kSetVolumeSlider,set,2);
            if(trace)REXSYS_INFO("UNO volume trace: applied={} result={:X}",next,result);
          }
        }
      }
    }
    controls[i] = {handle, {x * .75f, y * .75f}, {w * .75f, h * .75f}, min, max,
                   int32_t(word(slider + 24))};
  }
  memory->SystemHeapFree(scratch);
  std::lock_guard lock(g_volume_mutex);
  g_volume_scene = key;
  g_volume_sliders = controls;
}

bool HandleVolumeSliderPointer(uint64_t key, float x, float y, bool clicked, bool down) {
  std::lock_guard lock(g_volume_mutex);
  if (!key || g_volume_scene != key || uint32_t(key >> 32) != kHelpOptionsVtable) {
    g_volume_drag = {};
    return false;
  }
  if (!down || g_volume_drag.scene != key) g_volume_drag = {};
  if (clicked) {
    if(std::getenv("UNO_015_MENU_TRACE"))REXSYS_INFO("UNO volume pointer x={} y={} control0={:08X} at {} {} size {} {}",x,y,g_volume_sliders[0].handle,g_volume_sliders[0].pos.x,g_volume_sliders[0].pos.y,g_volume_sliders[0].extent.x,g_volume_sliders[0].extent.y);
    for (size_t i = 0; i < g_volume_sliders.size(); ++i) {
      const auto& c = g_volume_sliders[i];
      if (c.handle && x >= c.pos.x - 8 && x <= c.pos.x + c.extent.x + 8 &&
          y >= c.pos.y - 8 && y <= c.pos.y + c.extent.y + 8) {
        g_volume_drag = {key, c.handle, i, c.current};
        break;
      }
    }
  }
  if (!g_volume_drag.handle) return false;
  const auto& c = g_volume_sliders[g_volume_drag.index];
  if (c.handle != g_volume_drag.handle || c.extent.x <= 0) {
    g_volume_drag = {};
    return false;
  }
  // TU5 slider extent includes the label and border. The visible track is the
  // inner 245 of 295 native pixels: measured at x304..549 within x277..572.
  const float left=c.pos.x+c.extent.x*(27.f/295.f);
  const float width=c.extent.x*(245.f/295.f);
  const float t=std::clamp((x-left)/width,0.0f,1.0f);
  // Native UNO volume values advance in 5% increments on the 0-100 widget.
  const int step = c.minimum == 0 && c.maximum == 100 ? 5 : 1;
  const int next = std::clamp(c.minimum + int(std::lround(t * (c.maximum - c.minimum) / step)) * step,
                              c.minimum, c.maximum);
  if (clicked || next != g_volume_drag.value) {
    g_volume_drag.value = next;
    g_volume_action = g_volume_drag;
  }
  return true;
}


struct RuleChooserProbe {
  uint32_t handle = 0;
  ImVec2 start{}, extent{};
};
std::mutex g_rule_pointer_mutex;
uint64_t g_rule_pointer_scene = 0;
std::array<RuleChooserProbe, 10> g_rule_pointers{};
struct RulePointerTap { uint64_t scene = 0; uint32_t handle = 0; int step = 0; };
RulePointerTap g_rule_tap;

void ObserveRuleChoosers(uno::native015::Runtime& kernel, uint64_t key) {
  RulePointerTap tap;
  {
    std::lock_guard lock(g_rule_pointer_mutex);
    tap = std::exchange(g_rule_tap, {});
    if (uint32_t(key >> 32) != kGameRulesVtable && uint32_t(key >> 32) != kGameFilterVtable) {
      g_rule_pointer_scene = 0;
      return;
    }
  }
  static uint64_t previous = 0;
  static auto next_refresh = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (key == previous && !tap.step && now < next_refresh) return;
  previous = key;
  next_refresh = now + std::chrono::milliseconds(100);
  constexpr std::array<std::u16string_view, 10> rows{
      u"lstGameType", u"lstGameScore", u"lstCallUno", u"lstForcedPlay", u"lstDrawType",
      u"lstProgressivePenalties", u"lstScoringType", u"lstSpecials", u"lstThemes", u"lstWildDrawFour"};
  std::array<RuleChooserProbe, rows.size()> observed{};
  auto* thread = uno::native015::ThreadState::Get();
  if (!thread) return;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  const auto mapped = [&](uint32_t address, uint32_t bytes) {
    return memory->Readable(address,bytes);
  };
  const auto word = [&](uint32_t address) {
    return mapped(address, 4) ? rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(address)) : 0u;
  };
  const auto real = [&](uint32_t address) {
    return mapped(address, 4) ? rex::memory::load_and_swap<float>(memory->TranslateVirtual(address)) : 0.0f;
  };
  const auto root = word(uint32_t(key) + 4);
  if (!root) return;
  const auto scratch = memory->SystemHeapAlloc(96);
  if (!scratch) return;
  auto* state = thread;
  for (size_t i = 0; i < rows.size(); ++i) {
    std::memset(memory->TranslateVirtual(scratch), 0, 96);
    rex::memory::store_and_swap<std::u16string_view>(memory->TranslateVirtual(scratch + 48), rows[i]);
    uint64_t find[]{root, scratch + 48, scratch + 32};
    if (dispatcher->ExecuteTrap(state, kFindElement, find, 3) != 0) continue;
    const uint32_t handle = word(scratch + 32);
    if (!handle) continue;
    uint64_t init[]{scratch, scratch + 32};
    dispatcher->ExecuteTrap(state, kInitGetShowMessage, init, 2);
    uint64_t show[]{handle, scratch};
    dispatcher->ExecuteTrap(state, kSendXuiMessage, show, 2);
    if (!word(scratch + 32)) continue;

    uint64_t pos[]{handle, scratch + 32};
    if (dispatcher->ExecuteTrap(state, kGetElementPosition, pos, 2) != 0) continue;
    uint64_t element_cast[]{handle, word(0x923F9428)};
    const auto element = uint32_t(dispatcher->ExecuteTrap(state, 0x921D3360, element_cast, 2));
    if (!mapped(element, 20)) continue;
    const float x = real(scratch + 32), y = real(scratch + 36);
    const float w = real(element + 12), h = real(element + 16);
    if (!(x >= 0 && y >= 0 && w >= 35 && w <= 700 && h >= 10 && h <= 100 &&
          x + w <= 1280 && y + h <= 720)) continue;
    observed[i] = {handle, {x * 0.75f, y * 0.75f}, {w * 0.75f, h * 0.75f}};
    if (tap.scene != key || tap.handle != handle ||
        (tap.step != -1 && tap.step != 1) || rexglue_guide::IsOpen()) continue;
    const auto user = word(kActiveMenuUser) & 0xFF;
    if (user >= 4) continue;
    constexpr uint32_t kRulesChoiceCount = 0x920A27A8, kSetRulesChooserAndRefresh = 0x9209EC80;
    if (!dispatcher->GetFunction(kRulesChoiceCount) || !dispatcher->GetFunction(kGetListSelection) ||
        !dispatcher->GetFunction(kSetRulesChooserAndRefresh) || !dispatcher->GetFunction(kSetFocus)) continue;
    uint64_t get[]{handle};
    const uint32_t count = uint32_t(dispatcher->ExecuteTrap(state, kRulesChoiceCount, get, 1));
    const uint32_t current = uint32_t(dispatcher->ExecuteTrap(state, kGetListSelection, get, 1));
    if (!count || count > 64 || current >= count) continue;
    const auto next = int(current) + tap.step;
    // Commit the chooser before focusing it; the focus notification then
    // reads the updated value when refreshing the selected rule's detail.
    if (next >= 0 && next < int(count)) {
      uint64_t set[]{handle, uint32_t(next)};
      dispatcher->ExecuteTrap(state, kSetRulesChooserAndRefresh, set, 2);
    }
    uint64_t focus[]{handle, user};
    dispatcher->ExecuteTrap(state, kSetFocus, focus, 2);
  }
  memory->SystemHeapFree(scratch);
  std::lock_guard lock(g_rule_pointer_mutex);
  g_rule_pointer_scene = key;
  g_rule_pointers = observed;
}

bool QueueRuleArrow(uint64_t key, float x, float y, bool touch) {
  std::lock_guard lock(g_rule_pointer_mutex);
  if (!key || key != g_rule_pointer_scene) return false;
#if defined(UNO_ANDROID_PORT)
  touch = true;  // phone taps arrive as mouse clicks
#endif
  // Let touch land anywhere in an arrow's side, instead of requiring a
  // precise hit on the tiny triangle. Vertical routing still picks the
  // nearest row, and desktop mouse targets stay narrow.
  const float outer_x = touch ? 70.0f : 5.0f;
  const bool filter = uint32_t(key >> 32) == kGameFilterVtable;
  const float outer_y = touch ? 16.0f : 5.0f;
  uint32_t best_handle = 0;
  float best_distance = 200.0f;
  int step = 0;
  for (const auto& row : g_rule_pointers) {
    if (!row.handle || y < row.start.y - outer_y || y > row.start.y + row.extent.y + outer_y) continue;
    const float edge = touch ? row.extent.x * 0.46f : std::min(row.extent.x * 0.28f, 20.0f);
    const float right = row.start.x + row.extent.x;
    if (x < row.start.x - outer_x || x > right + outer_x) continue;
    // A filter row spans its label too: its left arrow sits just past the middle.
    const float left_from = filter ? row.start.x + row.extent.x * 0.51f : row.start.x - outer_x;
    const float left_to = filter ? row.start.x + row.extent.x * (touch ? 0.72f : 0.56f) : row.start.x + edge;
    const float right_from = filter && touch ? row.start.x + row.extent.x * 0.82f : right - edge;
    const int direction = x >= left_from && x <= left_to ? -1 : x >= right_from ? 1 : 0;
    const float distance = std::abs(y - (row.start.y + row.extent.y * 0.5f));
    if (direction && distance < best_distance) {
      best_handle = row.handle;
      best_distance = distance;
      step = direction;
    }
  }
  if (!best_handle) return false;
  g_rule_tap = {key, best_handle, step};
  return true;
}

// Use only the active RexLiveless account. A signed-out view never
// inherits a cached gamerpic; unavailable database pictures are left blank
// rather than silently substituting another identity.
// Display the exact profile's available picture; an unavailable custom tile
// stays blank rather than temporarily showing the stock bubblegum picture.
bool StillDisplayOwner(rexglue_guide::AccountIdentity expected) {
  const auto current=rexglue_guide::live::Identity();
  return expected.signed_in && expected.xuid && expected.generation &&
      current.signed_in && current.xuid==expected.xuid && current.generation==expected.generation;
}
rexglue_guide::ui::TextureRef OwnedMenuGamerpic(rexglue_guide::ui::Textures& textures,
                   const rexglue_guide::AccountDisplay& profile,const char* cache_key) {
  if (!StillDisplayOwner(profile.identity)) return {};
  if (const auto pixels = rexglue_guide::live::LocalUnoGamerpicRgba(profile.identity)) {
    const auto picture=textures.RgbaShared(cache_key,pixels,pixels->data(),64,64,profile.identity.xuid);
    if (picture && StillDisplayOwner(profile.identity)) return picture;
  }
  if(!StillDisplayOwner(profile.identity)) return {};
  const int id=profile.gamerpic;
  return id>=0 && id<rexglue_guide::assets::kGamerpicCount ? textures.Gamerpic(id) : rexglue_guide::ui::TextureRef{};
}
rexglue_guide::ui::TextureRef CurrentMenuGamerpic(rexglue_guide::ui::Textures& textures) {
  return OwnedMenuGamerpic(textures,rexglue_guide::live::Display(),"uno-stats-current-profile");
}

void DrawMenuGamerpicRect(const ImGuiViewport& viewport, rexglue_guide::ui::TextureRef picture,
                         ImVec2 pos, ImVec2 extent) {
  if (!picture || extent.x <= 0 || extent.y <= 0) return;
  const float scale = std::min(viewport.Size.x / 960.0f, viewport.Size.y / 540.0f);
  if (scale <= 0) return;
  const ImVec2 origin{viewport.Pos.x + (viewport.Size.x - 960 * scale) / 2,
                      viewport.Pos.y + (viewport.Size.y - 540 * scale) / 2};
  const auto side = std::min(extent.x, extent.y) * scale;
  const ImVec2 lo(origin.x + pos.x * scale + (extent.x * scale - side) * .5f,
                  origin.y + pos.y * scale + (extent.y * scale - side) * .5f);
  const ImVec2 hi(lo.x + side, lo.y + side);
  ImGui::GetBackgroundDrawList()->AddImage(picture, lo, hi);
}

void DrawStatsGamerpic(const ImGuiViewport& viewport, rexglue_guide::ui::Textures& textures) {
  // Original TU5 Stats frame was observed at x406..498, y288..380 on the
  // native 1280x720 canvas. The XUI image can be hidden or relative while
  // the empty authored frame is visible; use its interior as the safe fallback.
  ImVec2 portrait{411.f*.75f, 293.f*.75f}, extent{82.f*.75f, 82.f*.75f};
  {
    std::lock_guard lock(g_native_prompt_mutex);
    if (g_native_prompts.vtable == kPlayerStatsVtable) {
      const auto at = g_native_prompts.positions[0];
      const auto size = g_native_prompts.stats_portrait_size;
      if (at && size.x >= 20 && size.y >= 20 &&
          at->x >= 406.f*.75f && at->y >= 288.f*.75f &&
          at->x+size.x <= 500.f*.75f && at->y+size.y <= 382.f*.75f) {
        portrait = *at; extent = size;
      }
    }
  }
  DrawMenuGamerpicRect(viewport, CurrentMenuGamerpic(textures), portrait, extent);
}

void DrawPlayerSettingsGamerpic(const ImGuiViewport& viewport, rexglue_guide::ui::Textures& textures) {
  const auto picture = CurrentMenuGamerpic(textures);
  if (!picture) return;
  // Original Player Settings gamerpic row icon, preserving its native border.
  DrawMenuGamerpicRect(viewport, picture, {298.f*.75f,388.f*.75f}, {58.f*.75f,58.f*.75f});
  // Trust the native preview image's current visibility, not the saved
  // portrait mode: the user may be editing a different mode before saving.
  bool preview = false;
  {
    std::lock_guard lock(g_native_prompt_mutex);
    preview = g_native_prompts.vtable == kPlayerSettingsVtable &&
              g_native_prompts.settings_preview_visible;
  }
  if (preview && !g_camera_portrait_active.load(std::memory_order_relaxed))
    DrawMenuGamerpicRect(viewport, picture, {786.f*.75f,378.f*.75f}, {80.f*.75f,80.f*.75f});
}

void DrawPrompts(const ImGuiViewport& viewport, uint64_t scene, uint32_t display_scene,
                 const rexglue_guide::PromptInput& input, rexglue_guide::ui::Textures& textures) {
  using rexglue_guide::PadFamily;
  const bool is_playstation = input.style.family == PadFamily::kPlayStation;
  const bool is_switch = input.style.family == PadFamily::kSwitch;
  const bool is_gamecube = input.style.family == PadFamily::kGameCube;
  const bool is_steam = input.style.family == PadFamily::kSteamController;
  const bool is_wii = input.style.family == PadFamily::kWii;
  if ((!scene && display_scene != kPlayerSettingsVtable && NativePromptNames(display_scene).empty()) ||
      (!input.keyboard && !is_playstation && !is_switch && !is_gamecube && !is_wii && !is_steam)) return;

  constexpr std::array<std::string_view, 6> bindings{
      "keybind_a", "keybind_b", "keybind_x", "keybind_y", "keybind_right_shoulder", "keybind_start"};
  const std::array<std::string_view, 6> playstation{
      "playstation_button_color_cross", "playstation_button_color_circle",
      "playstation_button_color_square", "playstation_button_color_triangle",
      "playstation_trigger_r1",
      input.style.type == SDL_GAMEPAD_TYPE_PS3 ? "playstation3_button_start" :
      input.style.type == SDL_GAMEPAD_TYPE_PS4 ? "playstation4_button_options" :
                                               "playstation5_button_options"};
  // Face button positions are south, east, west, and north.
  constexpr std::array<std::string_view, 6> nintendo{
      "switch_button_b", "switch_button_a", "switch_button_y", "switch_button_x",
      "switch_button_r", "switch_button_plus"};
  const float scale = std::min(viewport.Size.x / 960.0f, viewport.Size.y / 540.0f);
  if (scale <= 0) return;
  const ImVec2 origin{viewport.Pos.x + (viewport.Size.x - 960 * scale) / 2,
                      viewport.Pos.y + (viewport.Size.y - 540 * scale) / 2};
  auto* font = guide_lang::Current()==0?ImGui::GetFont():rexglue_guide::ui::Semibold();
  auto* draw = ImGui::GetBackgroundDrawList();
  const auto icon_fill = IM_COL32(23, 17, 27, 255);
  const auto draw_icon = [&](std::string_view name, float x, float y, float half_height = 12,
                             bool cover_native_icon = true) {
    const rexglue_guide::ui::TextureRef texture = textures.KeyIcon(name);
    if (!texture) return;
    const ImVec2 center{origin.x + x * scale, origin.y + y * scale};
    const float half = std::min(half_height, 15.0f) * scale;
    if (cover_native_icon) {
      if (half_height == 12) {
        // Fill the icon's cutout so the underlying Xbox letter cannot show through.
        draw->AddCircleFilled(center, half, icon_fill);
      } else {
        draw->AddRectFilled({center.x - 12 * scale, center.y - half_height * scale},
                            {center.x + 12 * scale, center.y + half_height * scale},
                            icon_fill, 12 * scale);
      }
    }
    // Trim the transparent outer border of the embedded controller assets.
    draw->AddImage(texture, {center.x - half, center.y - half}, {center.x + half, center.y + half},
                   {0.125f, 0.125f}, {0.875f, 0.875f});
  };
  bool table_style = display_scene == kMatchVtable;  // also set while drawing the table behind the pause menu
  const auto draw_label = [&](std::string_view label, float x, float y, float half_height = 12) {
    label = guide_lang::Tr(label);
    const float size = 11 * scale;
    const ImVec2 center{origin.x + x * scale, origin.y + y * scale};
    const auto text = font->CalcTextSizeA(size, FLT_MAX, 0, label.data(), label.data() + label.size());
    const bool match_prompt = table_style;
    const float right = center.x + (match_prompt ? 6 : 12) * scale;
    const float width = std::max(24 * scale, text.x + 8 * scale);
    if (match_prompt) {
      // Cover the original face icon while leaving space before the native action text.
      draw->AddCircleFilled(center, 12 * scale, icon_fill);
    }
    draw->AddRectFilled({right - width, center.y - half_height * scale},
                        {right, center.y + half_height * scale},
                        IM_COL32(23, 17, 27, 255), 4 * scale);
    guide_lang::AddText(*draw, font, size, {right - (width + text.x) / 2, center.y - text.y / 2},
                  IM_COL32(255, 249, 229, 255), label.data(), label.data() + label.size());
  };
  const auto replace = [&](int position, float x, float y) {
    const bool lobby_bumper = !is_wii && display_scene == kGameLobbyVtable && position == 4;
    if (lobby_bumper) {
      // Match the lobby tray gradient behind the original wide RB skin. The
      // replacement controller glyph already has its own transparent outline.
      const ImVec2 min{origin.x + (x - 18) * scale, origin.y + (y - 12) * scale};
      const ImVec2 max{origin.x + (x + 36) * scale, origin.y + (y + 12) * scale};
      draw->AddRectFilledMultiColor(min, max, IM_COL32(8, 50, 166, 255),
                                   IM_COL32(8, 53, 170, 255), IM_COL32(8, 46, 162, 255),
                                   IM_COL32(8, 44, 157, 255));
      x += 15;
    }
    if (input.keyboard) {
      const auto binding = display_scene == kGameLobbyVtable && position == 5 ?
          "uno_lobby_start_key" : bindings[position];
      draw_label((position == 1 && !table_style) ||
                 (position == 2 && display_scene == kCommandCardsVtable && !table_style) ? "Esc" :
#if !defined(UNO_ANDROID_PORT)
                 lobby_bumper ? uno::keys::ToLayout("J") :
#endif
                 PrimaryKeyLabel(binding), x, y);
    } else {
      if (lobby_bumper && is_switch && textures.KeyIcon(nintendo[position])) {
        // The R asset cuts the letter out of the white button. Fill only its interior.
        draw->AddRectFilled({origin.x + (x - 5) * scale, origin.y + (y - 6) * scale},
                            {origin.x + (x + 5) * scale, origin.y + (y + 6) * scale},
                            IM_COL32_BLACK);
      }
      if (is_wii) {
        constexpr char actions[] = {'A', 'B', 'X', 'Y', 0, '+'};
        const auto glyph = rexglue_guide::WiiFaceIcon(input.style, actions[position]);
        if (!glyph.empty()) draw_icon(glyph, x, y, 12, !lobby_bumper);
        // Untouched native prompt if an action has no Wii physical binding.
        return;
      }
      if (is_steam) {
        constexpr char actions[] = {'A','B','X','Y','Z','+'};
        draw_icon(rexglue_guide::SteamControllerIcon(input.style, actions[position]), x, y, 12, !lobby_bumper);
        return;
      }
      if (is_gamecube) {
        constexpr char actions[] = {'A', 'B', 'X', 'Y', 'Z', '+'};
        draw_icon(rexglue_guide::GameCubeFaceIcon(input.style, actions[position]), x, y, 12, !lobby_bumper);
        return;
      }
      const auto& icons = is_playstation ? playstation : nintendo;
      draw_icon(icons[position], x, y, 12, !lobby_bumper);
    }
  };
  if (display_scene==kHowToPlayVtable && input.keyboard &&
      scene && g_how_controls_scene.load(std::memory_order_acquire)==scene) {
    // Same native blue panel and exact controls-page geometry. The stock
    // controller diagram remains for controllers; show the player's actual
    // current keyboard bindings only when keyboard/mouse is the active input.
    const auto point=[&](float x,float y){return ImVec2{origin.x+x*scale,origin.y+y*scale};};
    draw->AddRectFilledMultiColor(point(199,134),point(760,445),
        IM_COL32(8,32,115,255),IM_COL32(8,32,115,255),
        IM_COL32(11,49,144,255),IM_COL32(11,49,144,255));
    draw->PushClipRect(point(203,136),point(756,442),true);
    const auto white=IM_COL32(242,245,255,255), gold=IM_COL32(255,184,55,255);
    auto* regular=rexglue_guide::ui::Regular();
    auto* semibold=rexglue_guide::ui::Semibold();
    if(!regular) regular=font;
    if(!semibold) semibold=regular;
    rexglue_guide::ui::Text(draw,semibold,19*scale,point(218,140),white,"KEYBOARD & MOUSE CONTROLS");
    const auto key=[](std::string_view name){return PrimaryKeyLabel(name);};
    const auto pair=[&](std::string_view a,std::string_view b){return key(a)+" / "+key(b);};
    const std::array<std::pair<const char*,std::string>,8> items{{
      {"Select Card / Color","Mouse / "+key("keybind_lstick_up")+"/"+key("keybind_lstick_left")+"/"+key("keybind_lstick_down")+"/"+key("keybind_lstick_right")},
      {"Play Selected Card",key("keybind_a")+" / Left click"},
      {"Draw Card",key("keybind_b")+" / Click deck"},
      {"Call UNO",key("keybind_x")+" / Click UNO"},
      {"Challenge",key("keybind_y")+" / Click challenge"},
      {"View / Shift Cards",pair("keybind_left_shoulder","keybind_right_shoulder")},
      {"Hide / Show Deck",key("keybind_back")},
      {"Pause",key("keybind_start")},
    }};
    for(size_t i=0;i<items.size();++i) {
      const auto x=218.f+277.f*float(i/4),y=171.f+65.f*float(i%4);
      draw->AddRect(point(x,y),point(x+253,y+58),gold,2*scale,0,1.5f*scale);
      rexglue_guide::ui::Text(draw,regular,15.5f*scale,point(x+10,y+8),white,items[i].first);
      auto label=items[i].second;float fs=14*scale;
      const float width=rexglue_guide::ui::Measure(semibold,fs,label).x;
      if(width>231*scale)fs*=std::max(.65f,231*scale/width);
      draw->AddRectFilled(point(x+9,y+30),point(x+244,y+50),IM_COL32(20,18,38,255),3*scale);
      draw->PushClipRect(point(x+10,y+29),point(x+243,y+51),true);
      rexglue_guide::ui::TextFit(draw,semibold,fs,point(x+15,y+33),gold,label,222*scale);
      draw->PopClipRect();
    }
    draw->PopClipRect();
  }
  const auto draw_native = [&] {
    NativeMenuPrompts prompts;
    {
      std::lock_guard lock(g_native_prompt_mutex);
      if (g_native_prompts.vtable != display_scene) return;
      prompts = g_native_prompts;
    }
    for (size_t i = 0; i < prompts.positions.size(); ++i) {
      if (display_scene==kHowToPlayVtable && i>=4) {
        // The original arrow art is valid for controllers. Keyboard users
        // see the actual native left-stick page binding instead.
        if(input.keyboard && prompts.positions[i]) {
          const auto pos=*prompts.positions[i];
          draw_label(PrimaryKeyLabel(i==4?"keybind_lstick_up":"keybind_lstick_down"),pos.x,pos.y);
        }
        continue;
      }
      if ((display_scene == kPlayerStatsVtable && i == 0) ||
          (display_scene == kPlayerSettingsVtable && i == 1)) continue; // portrait or already drawn Cancel glyph
      if (const auto& pos = prompts.positions[i]) replace(static_cast<int>(i), pos->x, pos->y);
    }
  };

  if (display_scene == kPlayerSettingsVtable) {
    replace(0, 581, 465);
    replace(1, 214, 465);
    draw_native();
    const auto camera = g_camera_prompts.load(std::memory_order_relaxed);
    if (camera != CameraPrompts::kHidden) {
      replace(2, 365, 435);
    }
    if (camera == CameraPrompts::kAdjustViewAndPreview) {
      if (input.keyboard) {
        draw_label(PrimaryKeyLabel("keybind_right_trigger"), 582, 435, 17);
      } else {
        draw_icon(is_steam ? "steam_controller_right_trigger" : is_gamecube ? "gamecube_button_r" : is_playstation ? "playstation_trigger_r2" : "switch_button_zr", 582, 435, 17);
      }
    }
    if (camera == CameraPrompts::kAdjustView || camera == CameraPrompts::kAdjustViewAndPreview) {
      if (!input.keyboard) {
        const ImVec2 center{origin.x + 213 * scale, origin.y + 435 * scale};
        const auto color = IM_COL32(255, 249, 229, 255);
        draw->AddCircleFilled(center, 15 * scale, icon_fill);
        draw->AddCircle(center, 9 * scale, color, 0, 1.5f * scale);
        const auto size = font->CalcTextSizeA(12 * scale, FLT_MAX, 0, "R");
        guide_lang::AddText(*draw, font, 12 * scale, {center.x - size.x / 2, center.y - size.y / 2}, color, "R");
      } else if (uno::menu015::Text("mnk_mouse") == "true") {
        draw_label("Mouse", 213, 435);
      } else {
        draw_label(PrimaryKeyLabel("keybind_rstick_left") + "/" +
                       PrimaryKeyLabel("keybind_rstick_up") + "/" +
                       PrimaryKeyLabel("keybind_rstick_down") + "/" +
                       PrimaryKeyLabel("keybind_rstick_right"),
                   213, 435);
      }
    }
  } else if(display_scene==kHelpOptionsVtable){
    // The back action is now native, but both original prompt locations
    // must keep their keyboard/controller glyph replacement.
    replace(0,306,486);replace(1,187,486);
  } else if (!NativePromptNames(display_scene).empty()) {
    draw_native();
  } else if (display_scene == kMatchVtable) {
    MatchPromptPositions positions;
    {
      std::lock_guard lock(g_match_prompt_mutex);
      if (g_match_prompt_scene != scene) return;
      positions = g_match_prompt_positions;
    }
    for (size_t i = 0; i < positions.size(); ++i) {
      if (const auto& pos = positions[i]) replace(static_cast<int>(i), pos->x, pos->y);
    }
  } else if (display_scene == kPauseMenuVtable) {
    MatchPromptPositions behind;
    {
      std::lock_guard lock(g_match_prompt_mutex);
      behind = g_match_prompt_positions;
    }
    table_style = true;
    for (size_t i = 0; i < behind.size(); ++i) {
      if (const auto& pos = behind[i]) replace(static_cast<int>(i), pos->x, pos->y);
    }
    table_style = false;
    replace(0, 537, 415);
    replace(1, 348, 415);
  } else if (display_scene == kCommandCardsVtable) {
    MatchPromptPositions behind;
    {
      std::lock_guard lock(g_match_prompt_mutex);
      behind = g_match_prompt_positions;
    }
    table_style = true;
    for (size_t i = 0; i < behind.size(); ++i) {
      if (const auto& pos = behind[i]) replace(static_cast<int>(i), pos->x, pos->y);
    }
    table_style = false;
    replace(0, 602, 451);
    replace(2, 226, 451);
  } else {
    replace(0, 306, 486);
    if (display_scene != kMainMenuVtable) replace(1, 187, 486);
    if (display_scene == kThemeDecksVtable) replace(2, 187, 456);
  }
}
constexpr ImU32 kPanelGold = IM_COL32(255, 217, 133, 255);
constexpr ImU32 kPanelCream = IM_COL32(255, 245, 223, 255);
constexpr ImU32 kPanelMuted = IM_COL32(225, 196, 156, 255);

void DrawUnoPanel(ImDrawList& draw, ImVec2 start, ImVec2 end, float radius, float opacity = 1) {
  draw.AddRectFilled(start, end, IM_COL32(36, 12, 20, int(245 * opacity)), radius);
  draw.AddRect(start, end, IM_COL32(209, 154, 79, int(132 * opacity)), radius);
}

struct DailyNotes {
  std::vector<std::string> facts;
  std::string leap;
};

const DailyNotes& LoadDailyNotes() {
  static const auto notes = [] {
    const auto parse=[](std::istream& input) {
      DailyNotes data;
      std::unordered_set<std::string> seen;
      for (std::string line; std::getline(input, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 3 || line.size() > 180 || line[1] != '|') continue;
        if(line[0]=='F' && line.find_first_not_of(" \t",2)!=std::string::npos && data.facts.size()<4096) {
          auto fact=line.substr(2);
          if(seen.emplace(fact).second)data.facts.push_back(std::move(fact));
        }
        else if (line[0] == 'L') data.leap = line.substr(2);
      }
      return data;
    };
    DailyNotes data;
    const auto path = rex::platform::GetExecutableFolder() / "UNO-Daily-Notes.txt";
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) <= 128 * 1024 && !ec) {
      std::ifstream file(path);
      data=parse(file);
    }
#if defined(UNO_ANDROID_PORT)
    if(data.facts.empty()) {
      std::istringstream bundled{std::string(uno::android_hud::kBundledDailyNotes)};
      data=parse(bundled);
    }
#endif
    return data;
  }();
  return notes;
}

struct HudSafeArea {
  float left{}, top{}, right{}, bottom{}, clock_top{}, menu_panel_bottom{};
  bool clock_top_physical_known=false;
};
#if defined(UNO_ANDROID_PORT)
constexpr float kHudEnlargement = 1.20f * 1.15f;
#else
constexpr float kHudEnlargement = 1.0f;
#endif
HudSafeArea GetHudSafeArea(const ImGuiViewport& viewport, rex::ui::IUISystem& ui) {
  HudSafeArea result{};
#if defined(UNO_ANDROID_PORT)
  // Rounded panel corners are not always included in Android's cutout inset.
  // Leave 5.5% of the short edge as a minimum, even if SDL reports zero.
  const float guard = std::max(0.f, std::min(viewport.Size.x, viewport.Size.y) * .055f);
  const auto packed=uno::android_hud::insets.load(std::memory_order_acquire);
  const auto published=uno::android_hud::Resolve(packed,viewport.Size.x,viewport.Size.y,guard);
  result = {published[0],published[1],published[2],published[3]};
  // The clock's top-right lies inside the guest image, well away from
  // physical rounded corners when side pillarboxes are wider than guard.
  // Retain every actual published cutout inset; only relax fallback rounding.
  const auto content_only=uno::android_hud::ContentInsets(viewport.Size.x,viewport.Size.y,{});
  const bool clear_of_corners=content_only[0]>=guard && content_only[2]>=guard;
  result.clock_top=uno::android_hud::Resolve(packed,viewport.Size.x,viewport.Size.y,clear_of_corners?0.f:guard)[1];
  // Decorative main-menu cards can sit close to the actual content bottom
  // once pillarboxes clear physical corners. Preserve actual OS insets, and
  // use the conservative guard when Java has not published valid geometry.
  result.menu_panel_bottom=uno::android_hud::Resolve(packed,viewport.Size.x,viewport.Size.y,
      clear_of_corners&&uno::android_hud::Known(packed)?0.f:guard)[3];
  // SDL's window query is main-thread-only. Fall back to the guard when the
  // renderer is on another thread, instead of querying from an unsafe thread.
  if (SDL_IsMainThread()) {
    if (auto native = ui.GetNativeWindow(); native && native->sdl) {
      auto* window = static_cast<SDL_Window*>(native->sdl);
      SDL_Rect safe{};
      int w=0,h=0;
      if (SDL_GetWindowSize(window,&w,&h) && w>0 && h>0 &&
          SDL_GetWindowSafeArea(window,&safe) && safe.w>0 && safe.h>0) {
        const float sx=viewport.Size.x/float(w), sy=viewport.Size.y/float(h);
        result.left=std::max(result.left,std::max(0,safe.x)*sx);
        result.top=std::max(result.top,std::max(0,safe.y)*sy);
        result.clock_top=std::max(result.clock_top,std::max(0,safe.y)*sy);
        result.right=std::max(result.right,std::max(0,w-safe.x-safe.w)*sx);
        result.bottom=std::max(result.bottom,std::max(0,h-safe.y-safe.h)*sy);
        result.menu_panel_bottom=std::max(result.menu_panel_bottom,std::max(0,h-safe.y-safe.h)*sy);
      }
    }
  }
#endif
#if defined(UNO_ANDROID_PORT)
  const auto content=uno::android_hud::ContentInsets(viewport.Size.x,viewport.Size.y,
      {result.left,result.top,result.right,result.bottom});
  result.left=content[0];result.top=content[1];result.right=content[2];result.bottom=content[3];
  const auto letterbox_top=content_only[1];
  // This strip is a noninteractive display, not a touch target. Android's
  // mandatory swipe band is not physical obstruction; keep all other HUD/button
  // safe-area behavior intact. Use the existing physical-cutout query already
  // used for Guide buttons, at most twice per second, and fall back to the
  // conservative combined published/SDL inset whenever it is unavailable.
  static float cutout_fraction=-1.f;
  static auto next_cutout_query=std::chrono::steady_clock::time_point{};
  static ImVec2 last_cutout_size{};
  const auto cutout_now=std::chrono::steady_clock::now();
  if(cutout_now>=next_cutout_query || last_cutout_size.x!=viewport.Size.x || last_cutout_size.y!=viewport.Size.y) {
    last_cutout_size=viewport.Size;
    next_cutout_query=cutout_now+std::chrono::milliseconds(500);
    cutout_fraction=uno::android_ui::TopCutoutFraction();
  }
  if(std::isfinite(cutout_fraction) && cutout_fraction>=0.f && cutout_fraction<=.5f) {
    result.clock_top=std::max(clear_of_corners?0.f:guard,cutout_fraction*viewport.Size.y);
    result.clock_top_physical_known=true;
  }
  result.clock_top=std::max(result.clock_top,letterbox_top);
  result.menu_panel_bottom=std::max(result.menu_panel_bottom,content_only[3]);
#endif
  return result;
}
ImGuiViewport GetHudSafeViewport(const ImGuiViewport& viewport,const HudSafeArea& safe){
  auto result=viewport;
#if defined(UNO_ANDROID_PORT)
  const float x=std::max(viewport.WorkPos.x,viewport.Pos.x+safe.left);
  const float y=std::max(viewport.WorkPos.y,viewport.Pos.y+safe.top);
  const float right=std::min(viewport.WorkPos.x+viewport.WorkSize.x,viewport.Pos.x+viewport.Size.x-safe.right);
  const float bottom=std::min(viewport.WorkPos.y+viewport.WorkSize.y,viewport.Pos.y+viewport.Size.y-safe.bottom);
  result.WorkPos={x,y};result.WorkSize={std::max(0.f,right-x),std::max(0.f,bottom-y)};
#endif
  return result;
}
struct TickerItem {
  std::string_view label;
  std::string_view text;
  float start;
  float label_width;
  float end;
};

void DrawDailyTicker(const ImGuiViewport& viewport, ImVec2 clock_start, float height, float scale,
                     std::time_t now, const HudSafeArea& safe) {
#if defined(UNO_ANDROID_PORT)
  ImVec2 start{viewport.Pos.x + safe.left + 4 * scale, clock_start.y};
  const ImVec2 end{clock_start.x - 4 * scale, start.y + height};
  if(end.y > viewport.Pos.y+viewport.Size.y-safe.bottom) return;
  // Main-menu touch Guide is anchored at the top too. Reserve its exact
  // drawn/hit geometry only when vertically overlapping the ticker row.
  if(uno::android_ui::TouchControlsEnabled()) {
    const auto guide=uno::android_ui::GuideTouchBox(viewport,0,{true,start.x,end.y+2*scale});
    if(guide.scale>0.f && guide.lo.y<end.y && guide.hi.y>start.y)
      start.x=std::max(start.x,guide.hi.x+4*scale);
  }
#else
  const ImVec2 start{viewport.Pos.x + safe.left + 16 * scale, clock_start.y};
  const ImVec2 end{clock_start.x - 8 * scale, start.y + height};
#endif
  if (end.x - start.x < 240 * scale) return;
  const auto& notes = LoadDailyNotes();
  if (notes.facts.empty()) return;

  std::tm date{};
#if defined(_WIN32)
  if (localtime_s(&date, &now) != 0) return;
#else
  if (!localtime_r(&now, &date)) return;
#endif
  const int day_key = date.tm_year * 366 + date.tm_yday;
  static int displayed_day = -1;
  static uno::DailyFactRotation facts;
  static double visible_time = 0;
  static double next_feedback = 60;
  static double last_shown = -1;
  static double distance = 0;
  static float tail = 0;
  static std::deque<TickerItem> items;
  // A steady clock, so uneven frame times do not show up as uneven scrolling.
  const double time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();

  if (displayed_day != day_key) {
    displayed_day = day_key;
    // Same shuffled order throughout a local day; advance it as the ticker fills.
    facts.Reset(static_cast<uint32_t>(day_key), notes.facts.size());
    items.clear();
    distance = tail = 0;
  }
  const auto elapsed = time - last_shown;
  last_shown = time;
  if (elapsed > 0 && elapsed < 0.5) {
    visible_time += elapsed;
    distance += elapsed * 34;
  }

  auto* draw = ImGui::GetBackgroundDrawList();
  auto* semibold = rexglue_guide::ui::Semibold();
  auto* regular = rexglue_guide::ui::Regular();
  constexpr float kSize = 11.0f;
  const float size = kSize * scale;
  const float y = start.y + (height - size) / 2;
  constexpr char label[] = "UNO DAILY";
  const float label_x = start.x + 9 * scale;
  const float clip_x = label_x + semibold->CalcTextSizeA(size, FLT_MAX, 0, label).x + 11 * scale;
  const float width = (end.x - clip_x - 6 * scale) / scale;

  while (!items.empty() && items.front().end < distance) items.pop_front();
  while (tail < distance + width) {
    std::string_view prefix, text;
    if (visible_time >= next_feedback) {
      prefix = "FEEDBACK";
      text = "Leave feedback on RecompLauncher or GitHub!";
      next_feedback += 60;
    } else {
      prefix = "FACT";
      text = notes.facts[facts.Next()];
    }
    const float prefix_width = rexglue_guide::ui::Measure(semibold, kSize, prefix).x;
    const float text_width = rexglue_guide::ui::Measure(regular, kSize, text).x;
    const float item_end = tail + prefix_width + 8 + text_width;
    items.push_back({prefix, text, tail, prefix_width, item_end});
    tail = item_end + 42;
  }

  DrawUnoPanel(*draw, start, end, 5 * scale);
  guide_lang::AddText(*draw, semibold, size, {label_x, y}, kPanelGold, label);
  draw->AddLine({clip_x - 5 * scale, start.y + 4 * scale},
                {clip_x - 5 * scale, end.y - 4 * scale}, IM_COL32(209, 154, 79, 105));
  draw->PushClipRect({clip_x, start.y}, {end.x - 6 * scale, end.y}, true);
  for (const auto& item : items) {
    const float x = clip_x + float(item.start - distance) * scale;
    // ImGui snaps text to whole pixels, which makes a slow scroll judder: move it back.
    const int first = draw->VtxBuffer.Size;
    rexglue_guide::ui::Text(draw, semibold, size, {x, y}, kPanelGold, item.label);
    rexglue_guide::ui::Text(draw, regular, size, {x + (item.label_width + 8) * scale, y},
                           kPanelCream, item.text);
    for (int v = first; v < draw->VtxBuffer.Size; ++v) draw->VtxBuffer[v].pos.x += x - std::trunc(x);
  }
  draw->PopClipRect();
}

void DrawTurnCountdown(const ImGuiViewport& viewport,uint64_t scene){
  std::optional<turn_clock::Sample> sample;std::optional<ImVec2> corner;
  {std::lock_guard lock(g_match_prompt_mutex);
   if(g_match_prompt_scene!=scene||g_match_local_seat!=0)return;
   sample=g_match_turn_clock;corner=g_match_gamerpics[0].corner;}
  if(!corner||!sample||!sample->Fresh(scene,std::chrono::steady_clock::now()))return;
  const float scale=std::min(viewport.Size.x/960.f,viewport.Size.y/540.f);
  if(scale<=0)return;
  const float ox=viewport.Pos.x+(viewport.Size.x-960.f*scale)*.5f;
  const float oy=viewport.Pos.y+(viewport.Size.y-540.f*scale)*.5f;
  const auto label=std::to_string(sample->seconds);
  auto* font=rexglue_guide::ui::Semibold();const float fs=12.f*scale,pad=5.f*scale;
  const float width=font->CalcTextSizeA(fs,FLT_MAX,0,label.c_str()).x+2*pad,height=18.f*scale;
  const ImVec2 start{ox+(corner->x+37.5f)*scale-width*.5f,oy+std::max(0.f,corner->y-20.f)*scale};
  auto* draw=ImGui::GetBackgroundDrawList();
  DrawUnoPanel(*draw,start,{start.x+width,start.y+height},4.f*scale);
  guide_lang::AddText(*draw, font,fs,{start.x+pad,start.y+2.f*scale},
                sample->seconds<=5?IM_COL32(255,100,75,255):IM_COL32(255,237,196,255),label.c_str());
}
void DrawCardCounter(const ImGuiViewport& viewport,uint64_t scene) {
  if (!(uno::menu015::Text("uno_card_counter")=="true")) return;
  std::optional<CardCounterSample> sample;
  { std::lock_guard lock(g_card_counter_mutex);sample=g_card_counter; }
  if(!sample||!sample->Fresh(scene,std::chrono::steady_clock::now()))return;
  const float scale=std::min(viewport.Size.x/1280.f,viewport.Size.y/720.f);
  if(scale<=0)return;
  const float ox=viewport.Pos.x+(viewport.Size.x-1280.f*scale)*.5f;
  const float oy=viewport.Pos.y+(viewport.Size.y-720.f*scale)*.5f;
  const float font_size=14.f*scale,pad=3.f*scale,height=22.f*scale;
  const auto label=std::to_string(sample->count);
  auto* font=rexglue_guide::ui::Semibold();
  const float width=font->CalcTextSizeA(font_size,FLT_MAX,0,label.c_str()).x+pad*2;
  if(width>(sample->right-sample->left)*scale)return;
  const ImVec2 start{ox+(sample->left+sample->right)*scale*.5f-width*.5f,oy+687.f*scale};
  auto* draw=ImGui::GetBackgroundDrawList();
  DrawUnoPanel(*draw,start,{start.x+width,start.y+height},5.f*scale);
  guide_lang::AddText(*draw, font,font_size,{start.x+pad,start.y+(height-font_size)*.5f},kPanelGold,label.c_str());
}

// The player's show/hide switch for one on-screen element.
// Size of the clock, ticker and info panels: smaller when the game is in a window.
float HudWindowScale() {
#if defined(UNO_ANDROID_PORT)
  return 1.0f;
#else
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  const bool windowed = windows && count > 0 && !(SDL_GetWindowFlags(windows[0]) & SDL_WINDOW_FULLSCREEN);
  SDL_free(windows);
  return windowed ? 0.7f : 1.0f;
#endif
}

bool HudShown(const char* setting) { return uno::menu015::Text(setting) != "false"; }

void DrawClock(const ImGuiViewport& viewport, bool show_ticker, bool show_clock, const HudSafeArea& safe) {
  show_ticker = show_ticker && HudShown("uno_show_ticker");
  const bool fps = show_clock && HudShown("uno_show_fps");
  const bool time = show_clock && HudShown("uno_show_clock");
  show_clock = fps || time;
  const auto now = std::time(nullptr);
  static std::time_t previous_minute = -1;
  static std::string clock;
  if (const auto minute = now / 60; minute != previous_minute) {
    previous_minute = minute;
    clock = FormatClock(now);
  }
  if (!show_ticker && (!show_clock || clock.empty())) return;

#if defined(UNO_ANDROID_PORT)
  const float panel_scale = std::clamp(std::min(viewport.Size.x/960.f,viewport.Size.y/540.f),0.6f,4.0f)*kHudEnlargement;
#else
  const float panel_scale = std::clamp(viewport.Size.y / 540.0f, 0.6f, 4.0f) * kHudEnlargement;
#endif
  // The clock and ticker are 15% smaller than the info panels.
  const float scale = panel_scale * 0.85f;
#if !defined(UNO_ANDROID_PORT)
  const float inset = 16.0f * panel_scale;
#endif
  const float pad_x = 9.0f * scale;
  const float pad_y = 4.0f * scale;
  const float font_size = 13.0f * scale;
  auto* font = rexglue_guide::ui::Semibold();
  auto* draw = ImGui::GetBackgroundDrawList();
#if defined(UNO_ANDROID_PORT)
  const ImVec2 edge{viewport.Pos.x + viewport.Size.x - safe.right - 2.0f * scale,
                    viewport.Pos.y + safe.clock_top + 2.0f * scale};
#else
  const ImVec2 edge{viewport.Pos.x + viewport.Size.x - safe.right - inset, viewport.Pos.y + safe.top + 10.0f * scale};
#endif
  // Report the visible fresh-frame ceiling, not a 60 Hz guest counter on a 30 FPS
  // presenter. The overlay runs once per presentation; cap its rate by guest
  // submissions to avoid counting redisplayed frames as additional game frames.
  static FrameRateSample guest_fps;
  static FrameRateSample presentation_fps;
  static uint32_t presentation_count = 0;
  const auto sample_time = FrameRateSample::Clock::now();
  const auto guest_rate = guest_fps.Update(sample_time,
      guest_frame_count.load(std::memory_order_relaxed));
  const auto presentation_rate = presentation_fps.Update(sample_time, ++presentation_count);
  const std::optional<unsigned> rate = guest_rate && presentation_rate
      ? std::optional<unsigned>(std::min(*guest_rate, *presentation_rate))
      : std::nullopt;
  std::string text = time ? clock : std::string();
  if (fps) {
    if (!text.empty()) text += "  |  ";
    text += rate ? std::to_string(*rate) + " FPS" : "-- FPS";
  }
  const auto size = font->CalcTextSizeA(font_size, FLT_MAX, 0, text.c_str());
  const ImVec2 start{edge.x - size.x - 2 * pad_x, edge.y};
  const float height = font_size + 2 * pad_y;
#if defined(UNO_ANDROID_PORT)
  if(start.x < viewport.Pos.x+safe.left || edge.y+height > viewport.Pos.y+viewport.Size.y-safe.bottom) return;
#endif
#if defined(UNO_ANDROID_PORT)
  // Same exact row and shared height as clock/FPS; preserve the ticker font size.
  if(show_ticker) DrawDailyTicker(viewport,show_clock?start:edge,height,scale/1.15f,now,safe);
#else
  if (show_ticker) DrawDailyTicker(viewport, show_clock ? start : edge, height, scale, now, safe);
#endif
  if (!show_clock || clock.empty()) return;
  DrawUnoPanel(*draw, start, {edge.x, edge.y + height}, 5 * scale);
  guide_lang::AddText(*draw, font, font_size, {start.x + pad_x, start.y + pad_y}, kPanelGold, text.c_str());
}

void DrawProgressBar(ImDrawList& draw, ImFont* font, float size, ImVec2 at, float right,
                     float scale, unsigned count, unsigned target) {
  count = std::min(count, target);
  const auto label = std::to_string(count) + "/" + std::to_string(target);
  const auto count_size = font->CalcTextSizeA(size, FLT_MAX, 0, label.c_str());
  const float count_x = right - count_size.x;
  const float bar_width = count_x - at.x - 6 * scale;
  const float bar_y = at.y + (count_size.y - 4 * scale) / 2;
  if (bar_width > 0 && target) {
    const float bar_end = bar_y + 4 * scale;
    draw.AddRectFilled({at.x, bar_y}, {at.x + bar_width, bar_end},
                       IM_COL32(80, 48, 49, 255), 2 * scale);
    if (count) {
      draw.AddRectFilled({at.x, bar_y}, {at.x + bar_width * count / target, bar_end},
                         kPanelGold, 2 * scale);
    }
  }
  guide_lang::AddText(draw, font, size, {count_x, at.y}, kPanelGold, label.c_str());
}

float DrawCommunityEvent(const ImGuiViewport& viewport, ImVec2 edge, float width, float scale) {
  const auto event = GetCommunityEvent(std::time(nullptr));
  if (!event.challenge) return edge.y;

  auto* regular = rexglue_guide::ui::Regular();
  auto* semibold = rexglue_guide::ui::Semibold();
  auto* draw = ImGui::GetBackgroundDrawList();
  const float pad = 7 * scale;
  const float gap = 3 * scale;
  const float title_size = 12 * scale;
  const float body_size = 11 * scale;
  const float schedule_size = 10 * scale;
  const float wrap = width - 2 * pad;
  if (wrap <= 0) return edge.y;
  const auto translated_title = guide_lang::Trs("Tonight's Challenge");
  const char* title = translated_title.c_str();
  const auto schedule = guide_lang::Trs(std::string(event.status) + " \u00b7 6 p.m.\u2013midnight");
  const auto heading = semibold->CalcTextSizeA(title_size, FLT_MAX, 0, title);
  const auto time = regular->CalcTextSizeA(schedule_size, FLT_MAX, wrap, schedule.c_str());
  if (std::max(heading.x, time.x) > wrap) return edge.y;
  const auto challenge = guide_lang::Trs(event.challenge->description);
  const auto body = regular->CalcTextSizeA(body_size, FLT_MAX, wrap, challenge.c_str());
  const bool show_progress = event.live && event.challenge->target > 0;
  auto reward = event.challenge->reward_id ?
      "Unlock: " + event.challenge->reward_name + (event.challenge->badge_reward ? " badge" : " frame") : std::string{};
  reward = guide_lang::Trs(reward);
  const auto reward_size = regular->CalcTextSizeA(schedule_size, FLT_MAX, wrap, reward.c_str());
  const float height = 2 * pad + heading.y + time.y + body.y + 2 * gap +
                       (reward.empty() ? 0 : reward_size.y + gap) +
                       (show_progress ? schedule_size + 2 * gap : 0);
  const ImVec2 start{edge.x - width, edge.y - height};
  if (start.y < viewport.WorkPos.y) return edge.y;
  DrawUnoPanel(*draw, start, edge, 5 * scale);

  const float x = start.x + pad;
  float y = start.y + pad;
  guide_lang::AddText(*draw, semibold, title_size, {x, y}, kPanelGold, title);
  y += heading.y + gap;
  guide_lang::AddText(*draw, regular, schedule_size, {x, y}, kPanelMuted, schedule.c_str(), nullptr, wrap);
  y += time.y + gap;
  guide_lang::AddText(*draw, regular, body_size, {x, y}, kPanelCream, challenge.c_str(), nullptr, wrap);

  y += body.y;
  if (!reward.empty()) {
    y += gap;
    guide_lang::AddText(*draw, regular, schedule_size, {x, y}, kPanelMuted, reward.c_str(), nullptr, wrap);
    y += reward_size.y;
  }
  if (show_progress) {
    DrawProgressBar(*draw, semibold, schedule_size, {x, y + 2 * gap}, edge.x - pad, scale,
                    ReadChallengeProgress(event), event.challenge->target);
  }
  return start.y;
}

void DrawSeasonalChallenge(const ImGuiViewport& viewport, ImVec2 edge, float width, float scale) {
  static std::time_t last_update = 0;
  static SeasonalChallenge challenge;
  const auto now = std::time(nullptr);
  if (now != last_update) {
    last_update = now;
    challenge = CurrentSeasonalChallenge();
  }
  if (!challenge.target) return;
  auto* bold = rexglue_guide::ui::Semibold();
  auto* regular = rexglue_guide::ui::Regular();
  const float pad = 7 * scale;
  const float gap = 3 * scale;
  const float title_size = 11 * scale;
  const float body_size = 10 * scale;
  const float wrap = width - 2 * pad;
  if (wrap <= 0) return;
  const auto title = guide_lang::Trs(std::string(challenge.season) + " Challenge " + std::to_string(challenge.year));
  const auto objective = guide_lang::Trs(challenge.objective);
  const auto title_size_y = bold->CalcTextSizeA(title_size, FLT_MAX, wrap, title.c_str()).y;
  const auto body_y = regular->CalcTextSizeA(body_size, FLT_MAX, wrap, objective.c_str()).y;
  const auto translated_reward = guide_lang::Trs(challenge.progress >= challenge.target ? "Reward unlocked" : "Unlock: Seasonal reward");
  const char* reward = translated_reward.c_str();
  const auto reward_y = regular->CalcTextSizeA(body_size, FLT_MAX, wrap, reward).y;
  const float height = 2 * pad + title_size_y + body_y + reward_y + body_size + 4 * gap;
  const ImVec2 start{edge.x - width, edge.y - height};
  if (start.y < viewport.WorkPos.y) return;
  auto* draw = ImGui::GetBackgroundDrawList();
  DrawUnoPanel(*draw, start, edge, 5 * scale);
  const float x = start.x + pad;
  float y = start.y + pad;
  guide_lang::AddText(*draw, bold, title_size, {x, y}, kPanelGold, title.c_str(), nullptr, wrap);
  y += title_size_y + gap;
  guide_lang::AddText(*draw, regular, body_size, {x, y}, kPanelCream,
                objective.c_str(), nullptr, wrap);
  y += body_y + gap;
  guide_lang::AddText(*draw, regular, body_size, {x, y}, kPanelMuted,
                reward, nullptr, wrap);
  y += reward_y + 2 * gap;
  DrawProgressBar(*draw, bold, body_size, {x, y}, edge.x - pad, scale,
                  challenge.progress, challenge.target);
  if (!rexglue_guide::IsOpen() && ImGui::IsMouseHoveringRect(start, edge, false)) {
    ImGui::SetTooltip("%s\nUnlock a seasonal reward.", challenge.dates.c_str());
  }
}

void DrawChallengeStack(const ImGuiViewport& viewport, ImVec2 edge, float width, float scale,
                        bool show_challenge, const ProgressionNotice& notice, bool show_season = false) {
  show_challenge = show_challenge && HudShown("uno_show_weekend_challenge");
  show_season = show_season && HudShown("uno_show_seasonal_challenge");
  if (!notice.text.empty() && HudShown("uno_show_unlock_notices")) {
    auto* font = rexglue_guide::ui::Semibold();
    const float size = 11 * scale;
    const float pad_x = 6 * scale;
    const float pad_y = 4 * scale;
    const float wrap = width - 2 * pad_x;
    if (wrap > 0) {
      const auto shown = guide_lang::Trs(notice.text);
      const auto text = font->CalcTextSizeA(size, FLT_MAX, wrap, shown.c_str());
      const ImVec2 start{edge.x - text.x - 2 * pad_x, edge.y - text.y - 2 * pad_y};
      if (start.y >= viewport.WorkPos.y) {
        auto* draw = ImGui::GetBackgroundDrawList();
        DrawUnoPanel(*draw, start, edge, 5 * scale, notice.opacity);
        guide_lang::AddText(*draw, font, size, {start.x + pad_x, start.y + pad_y},
                      IM_COL32(255, 225, 155, int(255 * notice.opacity)),
                      shown.c_str(), nullptr, wrap);
        edge.y = start.y - 5 * scale;
      }
    }
  }
  if (show_challenge) edge.y = DrawCommunityEvent(viewport, edge, width, scale) - 5 * scale;
  if (show_season) DrawSeasonalChallenge(viewport, edge, width, scale);
}

struct CosmeticPalette {
  ImU32 dark;
  ImU32 accent;
  ImU32 light;
};

constexpr std::array<CosmeticPalette, size_t(Holiday::Count)> kSeasonalPalettes{{
    {IM_COL32(24, 24, 63, 255), IM_COL32(255, 208, 100, 255), IM_COL32(232, 230, 255, 255)},
    {IM_COL32(75, 18, 49, 255), IM_COL32(246, 95, 142, 255), IM_COL32(255, 218, 233, 255)},
    {IM_COL32(16, 60, 35, 255), IM_COL32(104, 214, 111, 255), IM_COL32(236, 225, 142, 255)},
    {IM_COL32(59, 40, 90, 255), IM_COL32(219, 152, 237, 255), IM_COL32(255, 246, 199, 255)},
    {IM_COL32(29, 46, 104, 255), IM_COL32(239, 83, 97, 255), IM_COL32(243, 244, 255, 255)},
    {IM_COL32(52, 25, 83, 255), IM_COL32(249, 138, 56, 255), IM_COL32(239, 216, 255, 255)},
    {IM_COL32(80, 34, 24, 255), IM_COL32(238, 137, 56, 255), IM_COL32(255, 223, 148, 255)},
    {IM_COL32(18, 64, 44, 255), IM_COL32(223, 70, 81, 255), IM_COL32(255, 223, 136, 255)},
}};

CosmeticPalette RewardPalette(unsigned id) {
  if (FindHolidayReward(id)) return kSeasonalPalettes[id - kFirstHolidayCosmetic];
  constexpr std::array accents{
      IM_COL32(70, 194, 229, 255), IM_COL32(245, 99, 95, 255), IM_COL32(224, 157, 253, 255),
      IM_COL32(245, 196, 95, 255), IM_COL32(126, 219, 165, 255), IM_COL32(129, 156, 255, 255),
      IM_COL32(255, 157, 101, 255), IM_COL32(245, 124, 191, 255), IM_COL32(139, 242, 222, 255),
  };
  return {IM_COL32(32, 17, 45, 255), accents[id % accents.size()], IM_COL32(255, 247, 216, 255)};
}

bool DrawChallengeBadgeMark(ImDrawList& draw, ImVec2 center, float scale, unsigned id,
                            const CosmeticPalette& colors) {
  const auto p = [&](float x, float y) {
    return ImVec2{center.x + x * scale, center.y + y * scale};
  };
  const auto line = [&](float x1, float y1, float x2, float y2, ImU32 color, float width = 1.8f) {
    draw.AddLine(p(x1, y1), p(x2, y2), color, width * scale);
  };
  const auto disc = [&](float x, float y, float r, ImU32 color) {
    draw.AddCircleFilled(p(x, y), r * scale, color);
  };
  const auto rect = [&](float x1, float y1, float x2, float y2, ImU32 color, float round = 1.5f) {
    draw.AddRectFilled(p(x1, y1), p(x2, y2), color, round * scale);
  };
  const auto diamond = [&](float x, float y, float r, ImU32 color) {
    draw.AddQuadFilled(p(x, y - r), p(x + r, y), p(x, y + r), p(x - r, y), color);
  };
  const auto triangle = [&](float x1, float y1, float x2, float y2, float x3, float y3,
                            ImU32 color) {
    draw.AddTriangleFilled(p(x1, y1), p(x2, y2), p(x3, y3), color);
  };
  const auto stamp = [&](float x, float y, std::string_view text, ImU32 color, float size = 8.0f) {
    auto* font = rexglue_guide::ui::Semibold();
    const auto extent = rexglue_guide::ui::Measure(font, size * scale, text);
    const auto anchor = p(x, y);
    rexglue_guide::ui::Text(&draw, font, size * scale,
                            {anchor.x - extent.x / 2, anchor.y - extent.y / 2}, color, text);
  };
  const auto card = [&](float x, float y, ImU32 color, std::string_view number = {}) {
    rect(x - 4, y - 6, x + 4, y + 6, color);
    if (!number.empty()) stamp(x, y, number, colors.dark, 8.5f);
  };
  const auto arrow = [&](float y, float side, ImU32 color) {
    line(-7 * side, y, 4 * side, y, color, 2.4f);
    triangle(3 * side, y - 3.4f, 8 * side, y, 3 * side, y + 3.4f, color);
  };
  const auto arc = [&](float x, float y, float radius, float from, float to, ImU32 color) {
    draw.PathArcTo(p(x, y), radius * scale, from, to, 12);
    draw.PathStroke(color, 0, 2 * scale);
  };
  constexpr auto red = IM_COL32(245, 80, 97, 255);
  constexpr auto yellow = IM_COL32(255, 213, 96, 255);
  constexpr auto green = IM_COL32(94, 210, 137, 255);
  constexpr auto blue = IM_COL32(97, 184, 248, 255);
  switch (id) {
    case unsigned(ProgressionBadge::kDailyDouble):
      card(-4, -2, blue, "1");
      card(3, 1, yellow, "0");
      break;
    case unsigned(ProgressionBadge::kDeckDevotee):
      card(-6, 0, red);
      card(6, 0, blue);
      card(0, -3, yellow);
      stamp(0, -3, "30", colors.dark, 6.4f);
      break;
    case 32:  // Turn the Tables
      draw.AddEllipseFilled(p(0, 1), {8.5f * scale, 5.5f * scale}, green);
      draw.AddEllipse(p(0, 1), {8.5f * scale, 5.5f * scale}, colors.light, 0, 0, 1.5f * scale);
      arrow(-2, -1, colors.dark);
      arrow(4, 1, colors.dark);
      break;
    case 34:  // Beat the Buzzer
      rect(-8, 3, 8, 7, colors.light);
      arc(0, 3, 6.4f, 3.14f, 6.28f, red);
      disc(0, 0, 4.5f, red);
      line(-3, -9, -3, -6, yellow);
      line(3, -9, 3, -6, yellow);
      break;
    case 36:  // Color Current
      line(-8, 5, -4, -4, blue, 2.6f);
      line(-4, -4, 0, 2, green, 2.6f);
      line(0, 2, 4, -4, yellow, 2.6f);
      line(4, -4, 8, 4, red, 2.6f);
      disc(-8, 5, 1.4f, colors.light);
      disc(8, 4, 1.4f, colors.light);
      break;
    case 38:  // High Roller
      rect(-7, -7, 7, 7, colors.light, 3);
      for (const auto dot : {p(-3.7f, -3.7f), p(3.7f, -3.7f), p(0, 0),
                            p(-3.7f, 3.7f), p(3.7f, 3.7f)}) {
        draw.AddCircleFilled(dot, 1.5f * scale, colors.dark);
      }
      break;
    case 40:  // Small but Mighty
      card(0, 1, colors.light, "1");
      diamond(-7, -5, 2.5f, yellow);
      diamond(7, -5, 2.5f, red);
      break;
    case 42:  // Table Regular
      draw.AddEllipseFilled(p(0, 1), {8 * scale, 5.2f * scale}, green);
      line(-5, 4, -5, 8, colors.light);
      line(5, 4, 5, 8, colors.light);
      rect(-2.5f, -5, 2.5f, 2, colors.light);
      disc(-6, -3, 1.3f, blue);
      disc(6, -3, 1.3f, red);
      break;
    case 44:  // Count Me In
      for (float x : {-6.0f, -2.0f, 2.0f, 6.0f}) line(x, -5, x, 5, colors.light, 1.5f);
      line(-8, 4, 8, -4, yellow, 2.2f);
      break;
    case 46:  // Middle of the Pack
      card(-5, 2, blue);
      card(5, 2, red);
      card(0, -2, yellow, "5");
      break;
    case 48:  // Last Card Loud
      card(-2, 1, red);
      stamp(-2, 1, "!", colors.light, 10);
      arc(-4, -1, 9.3f, -0.8f, 0.46f, yellow);
      arc(-3, -1, 11.6f, -0.65f, 0.35f, colors.light);
      break;
    case 50:  // Friday Finisher
      line(-6, -8, -6, 8, colors.light);
      rect(-5, -7, 7, 2, blue, 0.6f);
      for (int row = 0; row < 2; ++row) {
        for (int col = row; col < 3; col += 2) {
          rect(-5 + 4 * col, -7 + 4.5f * row, -1 + 4 * col, -2.5f + 4.5f * row, colors.light, 0);
        }
      }
      break;
    case 52:  // Top Shelf
      line(-8, 6, 8, 6, yellow, 2.6f);
      card(-5, 0, green);
      card(1, -2, colors.light, "9");
      line(8, 3, 8, 8, yellow);
      break;
    case 54:  // Bend the Arrow
      arc(-1, 1, 6.8f, 0.12f, 4.1f, blue);
      triangle(3, -7, -3, -7, 0, -1, blue);
      diamond(0, 1, 2.2f, colors.light);
      break;
    case 56:  // Back for Seconds
      rect(-8, -5, 8, 5, green, 4);
      disc(-4, 0, 2.1f, colors.dark);
      disc(4, 0, 2.1f, colors.dark);
      arc(0, 0, 8.3f, 0.25f, 2.7f, colors.light);
      break;
    case 58:  // Low Deck Hustle
      card(3, 1, colors.light, "2");
      line(-8, -4, -3, -4, green);
      line(-10, 0, -4, 0, green);
      line(-7, 4, -3, 4, green);
      break;
    case 60:  // Marathon Hand
      rect(-8, -6, 8, 5, red, 5);
      draw.AddRect(p(-7, -5), p(7, 4), colors.light, 4 * scale, 0, 1.4f * scale);
      draw.AddRect(p(-4.5f, -2.5f), p(4.5f, 1.5f), yellow, 2 * scale, 0, 1.1f * scale);
      break;
    case 62:  // Saturday Headliner
      rect(-4, -7, 4, 2, colors.light, 3);
      arc(0, 1, 6.2f, 0.1f, 3.04f, yellow);
      line(0, 6, 0, 9, colors.light);
      line(-4, 9, 4, 9, colors.light);
      break;
    case 64:  // Color Conductor
      diamond(-5, 1, 4, blue);
      diamond(0, -4, 4, red);
      diamond(5, 1, 4, yellow);
      diamond(0, 6, 3, green);
      disc(0, 1, 1.7f, colors.light);
      break;
    case 66:  // The Action Figure
      triangle(-1, -8, 3, -2, -4, 2, yellow);
      triangle(3, -2, 7, -2, -1, 8, yellow);
      line(-4, 2, 1, 2, colors.light, 1.5f);
      break;
    case 68:  // Perfect Balance
      line(0, -7, 0, 6, yellow);
      line(-7, -3, 7, -3, colors.light);
      line(-6, -3, -9, 3, colors.light, 1.4f);
      line(6, -3, 9, 3, colors.light, 1.4f);
      rect(-9, 3, -3, 5, blue);
      rect(3, 3, 9, 5, red);
      line(-4, 7, 4, 7, yellow);
      break;
    case 70:  // Closing Time
      disc(0, 0, 8, blue);
      disc(0, 0, 6, colors.dark);
      line(0, 0, 0, -4, colors.light);
      line(0, 0, 4, 1, yellow);
      disc(0, 0, 1.2f, yellow);
      break;
    case 72:  // First Three
      rect(-9, 0, -4, 7, blue);
      rect(-2.5f, -4, 2.5f, 7, yellow);
      rect(4, -1, 9, 7, red);
      stamp(-6.5f, 3.5f, "2", colors.dark, 6);
      stamp(0, 2, "1", colors.dark, 7);
      stamp(6.5f, 3.5f, "3", colors.dark, 6);
      break;
    case 74:  // Up the Ladder
      line(-5, 7, -3, -7, colors.light, 2);
      line(4, 7, 6, -7, colors.light, 2);
      line(-4, 4, 4, 4, blue);
      line(-4, 0, 5, 0, green);
      line(-3, -4, 5, -4, yellow);
      break;
    case 76:  // Choose Wisely
      card(0, 1, colors.light);
      triangle(-9, -4, -4, -4, -7, 1, red);
      triangle(9, -4, 4, -4, 7, 1, green);
      line(-2, 0, 0, 2, colors.dark);
      line(0, 2, 2.5f, -1.5f, colors.dark);
      break;
    case 78:  // U-Turn Artist
      line(-6, 6, -6, -1, green, 2.5f);
      line(6, -1, 6, 4, green, 2.5f);
      arc(0, -1, 6, 3.14f, 6.28f, green);
      triangle(2, 3, 10, 3, 6, 8, colors.light);
      break;
    case 80:  // Sunday Shout
      rect(-8, -2, -3, 3, colors.light);
      triangle(-3, -2, 4, -6, 4, 6, yellow);
      line(-5, 3, -3, 8, colors.light);
      line(6, -4, 9, -6, red);
      line(6, 0, 10, 0, red);
      line(6, 4, 9, 6, red);
      break;
    case 82:  // See It Through
      line(-7, 7, -2, -7, colors.light);
      triangle(-1, -7, 8, -5, -3, -1, green);
      diamond(5, 4, 3, yellow);
      break;
    case 84:  // Deck of Endurance
      for (int i = 0; i < 3; ++i) rect(-8 + i, -2 - 3 * i, 5 + i, 7 - 3 * i, blue, 1);
      rect(-7, -7, 7, 3, colors.light, 2);
      draw.AddEllipseFilled(p(0, -2), {4.4f * scale, 2.5f * scale}, red, -0.4f);
      break;
    case 86:  // Last Hand Standing
      card(0, -2, colors.light);
      diamond(0, -2, 3, yellow);
      line(-3, 8, 3, 8, yellow, 2.4f);
      line(-7, 3, -9, -4, green);
      line(7, 3, 9, -4, green);
      disc(-6, 1, 1.2f, green);
      disc(6, 1, 1.2f, green);
      break;
    default:
      return false;
  }
  return true;
}

void DrawRewardMark(ImDrawList& draw, ImVec2 center, float scale, unsigned id,
                    const CosmeticPalette& colors) {
  const auto point = [&](float x, float y) {
    return ImVec2{center.x + x * scale, center.y + y * scale};
  };
  const auto diamond = [&](float x, float y, float radius, ImU32 color) {
    draw.AddQuadFilled(point(x - radius, y), point(x, y - radius), point(x + radius, y),
                       point(x, y + radius), color);
  };
  const auto sparkle = [&](float x, float y, float radius) {
    const ImVec2 star[] = {point(x, y - radius), point(x + radius / 3, y - radius / 3),
                           point(x + radius, y), point(x + radius / 3, y + radius / 3),
                           point(x, y + radius), point(x - radius / 3, y + radius / 3),
                           point(x - radius, y), point(x - radius / 3, y - radius / 3)};
    draw.AddConcavePolyFilled(star, IM_ARRAYSIZE(star), colors.light);
  };
  if (FindHolidayReward(id)) {
    switch (static_cast<Holiday>(id - kFirstHolidayCosmetic)) {
      case Holiday::NewYear:
        sparkle(-2, 0, 9);
        sparkle(7, -6, 3);
        sparkle(7, 6, 3);
        break;
      case Holiday::Valentines:
        draw.AddCircleFilled(point(-4, -3), 4.6f * scale, colors.accent);
        draw.AddCircleFilled(point(4, -3), 4.6f * scale, colors.accent);
        draw.AddTriangleFilled(point(-8, -1), point(8, -1), point(0, 9), colors.accent);
        sparkle(4, -4, 3);
        break;
      case Holiday::StPatrick:
        for (const auto lobe : {point(-4, -1), point(0, -5), point(4, -1)}) {
          draw.AddCircleFilled(lobe, 4.5f * scale, colors.accent);
        }
        draw.AddLine(point(0, 1), point(3, 9), colors.accent, 2.8f * scale);
        sparkle(-1, -4, 2.5f);
        break;
      case Holiday::Easter:
        for (float x : {-3.6f, 3.6f}) {
          draw.AddEllipseFilled(point(x, -5), {2.4f * scale, 6 * scale}, colors.light);
        }
        draw.AddCircleFilled(point(0, 3), 6 * scale, colors.light);
        draw.AddCircleFilled(point(-2, 2), scale, colors.dark);
        draw.AddCircleFilled(point(2, 2), scale, colors.dark);
        diamond(0, 5, 1.6f, colors.accent);
        break;
      case Holiday::Independence:
        draw.AddTriangleFilled(point(-9, 6), point(6, -4), point(9, 5), colors.accent);
        sparkle(0, -2, 8);
        sparkle(7, -7, 2.5f);
        break;
      case Holiday::Halloween: {
        draw.AddCircleFilled(point(0, -3), 6.5f * scale, colors.light);
        const ImVec2 ghost[] = {point(-6.5f, -4), point(6.5f, -4), point(6.5f, 8),
                                point(3, 5), point(0, 8), point(-3, 5), point(-6.5f, 8)};
        draw.AddConcavePolyFilled(ghost, IM_ARRAYSIZE(ghost), colors.light);
        draw.AddCircleFilled(point(-2.5f, -2), 1.4f * scale, colors.dark);
        draw.AddCircleFilled(point(2.5f, -2), 1.4f * scale, colors.dark);
        break;
      }
      case Holiday::Thanksgiving:
        for (float x : {-6.0f, -2.0f, 2.0f, 6.0f}) {
          draw.AddEllipseFilled(point(x, -3), {2.4f * scale, (8 - std::abs(x) * 0.45f) * scale},
                                x < 0 ? colors.accent : colors.light, x * 0.1f);
        }
        draw.AddCircleFilled(point(0, 4), 5 * scale, colors.dark);
        draw.AddCircleFilled(point(1, 0), 2.1f * scale, colors.accent);
        break;
      case Holiday::Christmas:
        draw.AddTriangleFilled(point(-8, 7), point(0, -8), point(8, 7),
                               IM_COL32(100, 220, 135, 255));
        draw.AddCircleFilled(point(-3, 4), 1.7f * scale, colors.accent);
        draw.AddCircleFilled(point(3, 5), 1.5f * scale, colors.light);
        sparkle(0, -8, 3.8f);
        break;
      default:
        break;
    }
    return;
  }
  if (DrawChallengeBadgeMark(draw, center, scale, id, colors)) return;
  switch (id % 7) {
    case 0:
      for (float x : {-5.0f, 0.0f, 5.0f}) {
        draw.AddRectFilled(point(x - 3, -7 + std::abs(x) / 2), point(x + 3, 6 - std::abs(x) / 2),
                           x == 0 ? colors.light : colors.accent, 1.7f * scale);
      }
      diamond(0, -1, 2.7f, colors.dark);
      break;
    case 1:
      sparkle(0, 0, 8);
      diamond(0, 0, 3.3f, colors.accent);
      break;
    case 2:
      draw.AddCircle(point(0, 0), 7.1f * scale, colors.accent, 0, 2.7f * scale);
      draw.AddLine(point(-5, 5), point(5, -5), colors.light, 2.5f * scale);
      break;
    case 3:
      diamond(-5, 0, 4, colors.accent);
      diamond(0, -4, 6, colors.light);
      diamond(5, 0, 4, colors.accent);
      diamond(0, 4, 4, colors.accent);
      break;
    case 4:
      draw.AddRect(point(-8, -4), point(1, 4), colors.accent, 4 * scale, 0, 2.4f * scale);
      draw.AddRect(point(-1, -4), point(8, 4), colors.light, 4 * scale, 0, 2.4f * scale);
      break;
    case 5:
      draw.AddLine(point(-7, 7), point(7, -7), colors.light, 2 * scale);
      for (float offset : {-4.0f, 2.0f}) {
        draw.AddEllipseFilled(point(offset, -offset - 4), {3 * scale, 2 * scale}, colors.accent, -0.7f);
        draw.AddEllipseFilled(point(offset + 4, -offset), {3 * scale, 2 * scale}, colors.accent, -0.7f);
      }
      break;
    case 6:
      draw.AddTriangleFilled(point(-8, 5), point(-2, -7), point(4, 5), colors.accent);
      draw.AddTriangleFilled(point(-2, 5), point(4, -7), point(8, 5), colors.light);
      break;
  }
}

void DrawRewardBadge(ImDrawList& draw, ImVec2 center, float scale, unsigned id) {
  const auto colors = RewardPalette(id);
  const auto point = [&](float x, float y) {
    return ImVec2{center.x + x * scale, center.y + y * scale};
  };
  uno::art::Medal(draw, center, scale,
                  std::array<ImVec2, 8>{ImVec2{-14, -6}, {-9, -12}, {0, -14}, {9, -12}, {14, -6}, {13, 7}, {0, 14},
                                        {-13, 7}},
                  colors.dark, colors.accent, float(id));
  DrawRewardMark(draw, center, scale, id, colors);
}

// Which pattern a challenge or holiday frame wears.
uno::art::FrameStyle RewardFrameStyle(unsigned id) {
  using uno::art::Motif;
  const auto colors = RewardPalette(id);
  Motif motif;
  if (FindHolidayReward(id)) {
    constexpr std::array holiday{Motif::kConfetti, Motif::kHeart, Motif::kClover, Motif::kEgg,
                                 Motif::kFirework, Motif::kBat, Motif::kLeaf, Motif::kCandy};
    motif = holiday[(id - kFirstHolidayCosmetic) % holiday.size()];
  } else if (id == 41) {
    motif = Motif::kChain;
  } else if (id == 61) {
    motif = Motif::kVine;
  } else {
    constexpr std::array challenge{Motif::kStar, Motif::kWave, Motif::kBolt, Motif::kScale, Motif::kSun,
                                   Motif::kRing, Motif::kChevron, Motif::kQuad, Motif::kCard, Motif::kSnow,
                                   Motif::kLaurel, Motif::kFan, Motif::kDrawTwo, Motif::kArrow, Motif::kGem};
    motif = challenge[id % challenge.size()];
  }
  return {uno::art::Darken(colors.accent, .48f), colors.accent, colors.light, motif, 2, false};
}

void DrawRewardFrame(ImDrawList& draw, ImVec2 start, ImVec2 end, float scale, unsigned id) {
  const auto colors = RewardPalette(id);
  uno::art::Frame(draw, start, end, scale, RewardFrameStyle(id));
  const ImVec2 crest{(start.x + end.x) / 2, start.y - 2 * scale};
  draw.AddCircleFilled(crest, 8.6f * scale, IM_COL32(18, 8, 22, 255));
  draw.AddCircleFilled(crest, 7.6f * scale, colors.accent);
  draw.AddCircleFilled(crest, 6.4f * scale, colors.dark);
  DrawRewardMark(draw, crest, 0.62f * scale, id, colors);
}

void DrawProgressionBadge(ImDrawList& draw, ImVec2 center, float scale, ProgressionBadge badge) {
  if (badge == ProgressionBadge::kNone) return;
  if (badge == ProgressionBadge::kFullDeckTrophy) {
    const auto at = [&](float x, float y) {
      return ImVec2{center.x + x * scale, center.y + y * scale};
    };
    const auto gold = IM_COL32(255, 211, 94, 255);
    const auto light = IM_COL32(255, 241, 175, 255);
    uno::art::Medal(draw, center, scale,
                    std::array<ImVec2, 8>{ImVec2{-5.4f, -13}, {5.4f, -13}, {13, -5.4f}, {13, 5.4f}, {5.4f, 13},
                                          {-5.4f, 13}, {-13, 5.4f}, {-13, -5.4f}},
                    IM_COL32(50, 19, 42, 255), gold);
    draw.AddRect(at(-9, -7), at(9, 0), gold, 2 * scale, 0, 1.5f * scale);
    draw.AddQuadFilled(at(-6, -8), at(6, -8), at(4, 3), at(-4, 3), gold);
    draw.AddLine(at(-4, -6), at(-2, 1), light, 1.2f * scale);
    draw.AddRectFilled(at(-1, 2), at(1, 8), gold);
    draw.AddRectFilled(at(-5, 7), at(5, 9), light, scale);
    constexpr std::array jewels{IM_COL32(248, 88, 81, 255), IM_COL32(255, 225, 104, 255),
                               IM_COL32(87, 231, 156, 255), IM_COL32(99, 183, 252, 255)};
    for (size_t i = 0; i < jewels.size(); ++i) {
      draw.AddCircleFilled(at(-4.5f + 3 * i, -9.5f), scale, jewels[i]);
    }
    return;
  }
  const auto id = unsigned(badge);
  const auto* challenge = FindChallengeReward(id);
  if ((challenge && challenge->badge) || FindHolidayReward(id) ||
      badge == ProgressionBadge::kDailyDouble || badge == ProgressionBadge::kDeckDevotee) {
    DrawRewardBadge(draw, center, scale, id);
    return;
  }
  if (badge > ProgressionBadge::kFounder) return;
  const auto point = [&](float x, float y) {
    return ImVec2{center.x + x * scale, center.y + y * scale};
  };
  const bool founder = badge == ProgressionBadge::kFounder;
  const ImU32 outer = founder ? IM_COL32(255, 216, 125, 255) :
      badge == ProgressionBadge::kWildHand ? IM_COL32(174, 222, 255, 255)
                                           : IM_COL32(255, 194, 106, 255);
  uno::art::Medal(draw, center, scale,
                  std::array<ImVec2, 7>{ImVec2{-12, -9}, {-8, -13}, {8, -13}, {12, -9}, {12, 5}, {0, 14}, {-12, 5}},
                  IM_COL32(40, 18, 46, 255), outer, float(id));
  if (badge == ProgressionBadge::kReverseRally) {
    constexpr auto orange = IM_COL32(255, 126, 55, 255);
    constexpr auto cream = IM_COL32(255, 227, 161, 255);
    draw.AddLine(point(-7, -3), point(4, -3), orange, 3.2f * scale);
    draw.AddTriangleFilled(point(2, -7), point(8, -3), point(2, 1), orange);
    draw.AddLine(point(-4, 4), point(7, 4), cream, 3.2f * scale);
    draw.AddTriangleFilled(point(-2, 0), point(-8, 4), point(-2, 8), cream);
  } else {
    const auto gold = IM_COL32(255, 218, 117, 255);
    draw.AddQuadFilled(point(-8, -5), point(-3, -8), point(2, 3), point(-3, 6),
                       founder ? IM_COL32(191, 128, 52, 255) : IM_COL32(238, 63, 90, 255));
    draw.AddQuadFilled(point(3, -8), point(8, -5), point(3, 6), point(-2, 3),
                       founder ? gold : IM_COL32(26, 142, 217, 255));
    draw.AddRectFilled(point(-4, -7), point(4, 8), founder ? gold : IM_COL32(249, 239, 213, 255),
                       1.5f * scale);
    draw.AddQuadFilled(point(0, -4), point(3, 0), point(0, 5), point(-3, 0),
                       founder ? IM_COL32(105, 31, 36, 255) : IM_COL32(22, 166, 104, 255));
    if (founder) draw.AddCircleFilled(point(0, 0), 1.1f * scale, IM_COL32(255, 250, 220, 255));
  }
}

constexpr std::array<ImU32, kMasterPrestige> kPrestigeColors{
    IM_COL32(121, 210, 161, 255), IM_COL32(99, 199, 249, 255), IM_COL32(255, 189, 92, 255),
    IM_COL32(255, 128, 113, 255), IM_COL32(189, 153, 255, 255), IM_COL32(100, 233, 223, 255),
    IM_COL32(255, 218, 106, 255), IM_COL32(255, 119, 200, 255), IM_COL32(224, 239, 252, 255),
    IM_COL32(255, 224, 151, 255), IM_COL32(255, 194, 79, 255)};

void DrawPrestigeBadge(ImDrawList& draw, ImVec2 center, float scale, unsigned tier) {
  if (!tier || tier > kPrestigeColors.size()) return;
  const auto accent = kPrestigeColors[tier - 1];
  const auto ivory = IM_COL32(255, 245, 214, 255);
  const auto point = [&](float x, float y) {
    return ImVec2{center.x + x * scale, center.y + y * scale};
  };
  uno::art::Medal(draw, center, scale,
                  std::array<ImVec2, 8>{ImVec2{0, -16}, {13, -10}, {15, 0}, {11, 11}, {0, 16}, {-11, 11}, {-15, 0},
                                        {-13, -10}},
                  IM_COL32(42, 22, 50, 255), accent, float(tier));
  const auto card = [&](float x, float y, ImU32 color) {
    draw.AddRectFilled(point(x - 3.3f, y - 5), point(x + 3.3f, y + 5), color, 1.2f * scale);
  };
  const auto diamond = [&](float x, float y, float radius, ImU32 color) {
    draw.AddQuadFilled(point(x, y - radius), point(x + radius, y), point(x, y + radius),
                       point(x - radius, y), color);
  };
  const auto arrow = [&](float y, bool right) {
    const float direction = right ? 1.0f : -1.0f;
    draw.AddLine(point(-6 * direction, y), point(4 * direction, y), accent, 2.4f * scale);
    draw.AddTriangleFilled(point(2 * direction, y - 3.5f), point(8 * direction, y),
                           point(2 * direction, y + 3.5f), accent);
  };
  switch (tier) {
    case 1:
      card(-4, -2, accent);
      card(3, -5, ivory);
      break;
    case 2:
      card(-3, -5, ivory);
      card(3, -1, accent);
      break;
    case 3:
      arrow(-5, true);
      arrow(1, false);
      break;
    case 4:
      draw.AddCircle(point(0, -2), 6.2f * scale, accent, 0, 2.5f * scale);
      draw.AddLine(point(-4.5f, 2.5f), point(4.5f, -6.5f), ivory, 2.3f * scale);
      break;
    case 5:
      card(-4, -6, IM_COL32(246, 74, 98, 255));
      card(4, -6, IM_COL32(77, 178, 245, 255));
      card(-4, 1, IM_COL32(247, 198, 55, 255));
      card(4, 1, IM_COL32(58, 194, 130, 255));
      break;
    case 6:
      diamond(0, -2, 8, accent);
      diamond(0, -2, 4.1f, ivory);
      break;
    case 7:
      card(-6, -4, IM_COL32(251, 72, 89, 255));
      card(-2, -6, IM_COL32(255, 199, 70, 255));
      card(2, -6, IM_COL32(74, 195, 123, 255));
      card(6, -4, IM_COL32(74, 164, 243, 255));
      break;
    case 8:
      arrow(-6, false);
      arrow(2, true);
      diamond(0, -2, 2.6f, ivory);
      break;
    case 9:
      card(0, -2, ivory);
      diamond(0, -2, 2.5f, IM_COL32(139, 42, 70, 255));
      diamond(-7, -3, 2.2f, accent);
      diamond(7, -3, 2.2f, accent);
      break;
    case 10:
      draw.AddQuadFilled(point(-8, -3), point(0, -9), point(8, -3), point(0, 4), accent);
      diamond(0, -3, 3.6f, IM_COL32(184, 47, 72, 255));
      draw.AddCircleFilled(point(0, -3), 1.2f * scale, ivory);
      break;
    case kMasterPrestige: {
      const ImVec2 crown[] = {point(-10, -7), point(-5, -3), point(0, -10),
                              point(5, -3), point(10, -7), point(7, 4), point(-7, 4)};
      draw.AddConcavePolyFilled(crown, IM_ARRAYSIZE(crown), accent);
      draw.AddPolyline(crown, IM_ARRAYSIZE(crown), ivory, ImDrawFlags_Closed, 1.0f * scale);
      diamond(0, -2, 3, IM_COL32(162, 22, 64, 255));
      diamond(0, 10, 3, ivory);
      diamond(-7, 8, 2, IM_COL32(77, 179, 246, 255));
      diamond(7, 8, 2, IM_COL32(70, 204, 125, 255));
      return;
    }
  }
  const auto number = std::to_string(tier);
  auto* font = rexglue_guide::ui::Semibold();
  const float font_size = 10 * scale;
  const auto text = rexglue_guide::ui::Measure(font, font_size, number);
  rexglue_guide::ui::Text(&draw, font, font_size, {center.x - text.x / 2, center.y + 3 * scale},
                         ivory, number);
}

void DrawProgressionCard(ImDrawList& layers, ImVec2 top_left, float scale,
                         const ProgressionAppearance& progress, bool awards = true, bool video = false) {
  // The native tile (including its rim) fills 75 pixels in a 960x540 viewport. Webcam video is the game's own larger
  // 4:3 window around the same spot (UnoClassic_Xenon.swf), so everything moves out to its edges.
  const ImVec2 bottom_right{top_left.x + (video ? 95 : 75) * scale, top_left.y + (video ? 71 : 75) * scale};
  if (video) top_left = {top_left.x - 21 * scale, top_left.y - 15 * scale};
  auto* draw = &layers;
  const auto frame_index = static_cast<size_t>(progress.frame);
  const auto* challenge_frame = FindChallengeReward(unsigned(frame_index));
  if ((challenge_frame && !challenge_frame->badge) || FindHolidayReward(unsigned(frame_index))) {
    DrawRewardFrame(*draw, top_left, bottom_right, scale, unsigned(frame_index));
  } else if (progress.frame != ProgressionFrame::kNone && progress.frame <= ProgressionFrame::kNightShift) {
    using uno::art::Motif;
    const bool prestige_frame = progress.frame >= ProgressionFrame::kPrestige1 &&
                                progress.frame <= ProgressionFrame::kPrestige10;
    uno::art::FrameStyle style{};
    if (prestige_frame) {
      const size_t tier = frame_index - size_t(ProgressionFrame::kPrestige1);
      constexpr std::array motifs{Motif::kCard, Motif::kChevron, Motif::kArrow, Motif::kRing, Motif::kQuad,
                                  Motif::kScale, Motif::kFan, Motif::kBolt, Motif::kDrawTwo, Motif::kSun};
      const auto accent = kPrestigeColors[tier];
      style = {uno::art::Darken(accent, .52f), accent, uno::art::Lighten(accent, .65f), motifs[tier],
               tier >= 6 ? 3 : 2};
    } else {
      switch (progress.frame) {
        case ProgressionFrame::kHotStreak:
          style = {IM_COL32(120, 42, 26, 255), IM_COL32(255, 128, 48, 255), IM_COL32(255, 222, 130, 255),
                   Motif::kFlame, 2};
          break;
        case ProgressionFrame::kGold:
          style = {IM_COL32(172, 122, 32, 255), IM_COL32(255, 208, 76, 255), IM_COL32(255, 245, 190, 255),
                   Motif::kCoin, 2};
          break;
        case ProgressionFrame::kRuby:
          style = {IM_COL32(112, 20, 44, 255), IM_COL32(239, 54, 84, 255), IM_COL32(255, 190, 200, 255),
                   Motif::kGem, 2};
          break;
        case ProgressionFrame::kDiamond:
          style = {IM_COL32(48, 100, 134, 255), IM_COL32(103, 213, 246, 255), IM_COL32(236, 253, 255, 255),
                   Motif::kDiamond, 2};
          break;
        case ProgressionFrame::kChampion:
          style = {IM_COL32(86, 46, 128, 255), IM_COL32(206, 140, 255, 255), IM_COL32(255, 232, 160, 255),
                   Motif::kStar, 2};
          break;
        case ProgressionFrame::kFounder:
          style = {IM_COL32(138, 98, 34, 255), IM_COL32(255, 209, 108, 255), IM_COL32(255, 246, 198, 255),
                   Motif::kCrown, 3};
          break;
        case ProgressionFrame::kNightShift:
          style = {IM_COL32(30, 32, 80, 255), IM_COL32(149, 226, 255, 255), IM_COL32(255, 238, 186, 255),
                   Motif::kMoon, 2};
          break;
        default:  // the master frame
          style = {IM_COL32(120, 22, 44, 255), IM_COL32(255, 194, 79, 255), IM_COL32(255, 245, 214, 255),
                   Motif::kQuad, 3};
          break;
      }
    }
    uno::art::Frame(*draw, top_left, bottom_right, scale, style);
  }

  if (!awards) return;
  const float award_column = bottom_right.x + 17 * scale;
  const ImVec2 level_center{award_column, bottom_right.y - 12 * scale};
  const auto number = std::to_string(progress.level);
  auto* font = rexglue_guide::ui::Semibold();
  const float text_size = 15 * scale;
  const auto text = rexglue_guide::ui::Measure(font, text_size, number);
  const auto half_width = std::max(13 * scale, text.x * 0.5f + 5 * scale);
  const ImVec2 level_min{level_center.x - half_width, level_center.y - 10 * scale};
  const ImVec2 level_max{level_center.x + half_width, level_center.y + 10 * scale};
  draw->AddRectFilled({level_min.x - 1.5f * scale, level_min.y}, {level_max.x + 1.5f * scale, level_max.y + 2.5f * scale},
                      IM_COL32(16, 10, 20, 255), 8 * scale);
  int first = draw->VtxBuffer.Size;
  draw->AddRectFilled(level_min, level_max, IM_COL32_WHITE, 6.5f * scale);
  uno::art::Shine(*draw, first, level_min.y, level_max.y, IM_COL32(186, 48, 70, 255), IM_COL32(128, 24, 46, 255),
                  IM_COL32(74, 12, 30, 255));
  first = draw->VtxBuffer.Size;
  draw->AddRect(level_min, level_max, IM_COL32_WHITE, 6.5f * scale, 0, 1.8f * scale);
  uno::art::Shine(*draw, first, level_min.y, level_max.y, IM_COL32(255, 244, 196, 255), IM_COL32(255, 206, 96, 255),
                  IM_COL32(150, 98, 30, 255));
  rexglue_guide::ui::Text(draw, font, text_size,
                         {level_center.x - text.x / 2, level_center.y - text.y / 2},
                         IM_COL32(255, 247, 205, 255), number);
  // One badge a player: the one they picked, else their prestige badge.
  const float badge_scale = 1.05f * scale;
  const ImVec2 badge_pos{award_column + 3 * scale, top_left.y + 17 * scale};
  if (progress.badge != ProgressionBadge::kNone) DrawProgressionBadge(*draw, badge_pos, badge_scale, progress.badge);
  else DrawPrestigeBadge(*draw, badge_pos, badge_scale, progress.prestige_badge);
}

void PaintSeasonalNameplate(ImDrawList& draw, ImVec2 start, ImVec2 end, float scale, unsigned season) {
  constexpr std::array grounds{IM_COL32(203, 237, 207, 255), IM_COL32(255, 224, 147, 255),
                               IM_COL32(243, 183, 123, 255), IM_COL32(184, 224, 249, 255)};
  constexpr std::array stripe{IM_COL32(111, 179, 125, 255), IM_COL32(213, 154, 61, 255),
                              IM_COL32(178, 98, 51, 255), IM_COL32(113, 173, 221, 255)};
  const auto w = end.x - start.x;
  draw.AddRectFilled(start, end, grounds[season], 1.3f * scale);
  draw.AddRectFilled({start.x, end.y - 2 * scale}, end, stripe[season], 1.0f * scale);
  const auto line = [&](ImVec2 a, ImVec2 b, ImU32 color, float weight = 1) {
    draw.AddLine(a, b, color, weight * scale);
  };
  for (float sign : {1.0f, -1.0f}) {
    const ImVec2 center{start.x + (sign > 0 ? 11 * scale : w - 11 * scale),
                        (start.y + end.y) / 2};
    const auto p = [&](float x, float y) {
      return ImVec2{center.x + x * scale * sign, center.y + y * scale};
    };
    switch (season) {
      case 0: {
        constexpr auto petal = IM_COL32(232, 108, 145, 255);
        line(p(-7, 8), p(0, -1), stripe[season], 1.5f);
        for (const auto offset : {p(-3, -3), p(0, -6), p(3, -3), p(2, 0), p(-2, 0)}) {
          draw.AddCircleFilled(offset, 2.35f * scale, petal);
        }
        draw.AddCircleFilled(p(0, -3), 1.7f * scale, IM_COL32(255, 227, 127, 255));
        break;
      }
      case 1:
        draw.AddEllipseFilled(p(-2, -4), {3 * scale, 2 * scale}, IM_COL32(255, 248, 223, 255));
        draw.AddEllipseFilled(p(2, -4), {3 * scale, 2 * scale}, IM_COL32(255, 248, 223, 255));
        draw.AddEllipseFilled(p(0, 0), {5.4f * scale, 3.5f * scale}, IM_COL32(251, 176, 49, 255), 0.25f);
        line(p(-2, -3), p(-3, 2.5f), IM_COL32(76, 48, 28, 255), 1.5f);
        line(p(2, -2.5f), p(1, 3), IM_COL32(76, 48, 28, 255), 1.5f);
        break;
      case 2:
        line(p(-7, 6), p(6, -6), stripe[season], 1.5f);
        draw.AddEllipseFilled(p(-2, -1), {4.2f * scale, 1.8f * scale}, IM_COL32(185, 69, 49, 255), -0.55f * sign);
        draw.AddEllipseFilled(p(3, 3), {3.7f * scale, 1.8f * scale}, IM_COL32(214, 120, 40, 255), -0.45f * sign);
        draw.AddEllipseFilled(p(5, -5), {3.2f * scale, 1.7f * scale}, IM_COL32(227, 153, 56, 255), 0.52f * sign);
        break;
      case 3:
        draw.AddCircleFilled(p(0, 3), 4.5f * scale, IM_COL32(246, 251, 255, 255));
        draw.AddCircleFilled(p(0, -3), 3.2f * scale, IM_COL32(246, 251, 255, 255));
        line(p(-4, -6), p(3.6f, -6), IM_COL32(48, 68, 113, 255), 1.6f);
        line(p(-2.4f, -8), p(2, -8), IM_COL32(48, 68, 113, 255), 2);
        line(p(-3.2f, -0.5f), p(3, -0.5f), IM_COL32(212, 70, 85, 255), 1.4f);
        break;
    }
  }
}

void DrawNameplate(ImDrawList& layers, ImVec2 tile, float scale, std::string_view tag,
                   const ProgressionAppearance& style, float original_width = 0, bool force = false) {
  const bool gold = style.prestige == kMasterPrestige;
  if (tag.empty() || (!force && !gold && !style.nameplate)) return;
  auto* draw = &layers;
  auto* font = rexglue_guide::ui::Semibold();
  const float size = 15 * scale;
  const auto text = rexglue_guide::ui::Measure(font, size, tag);
  const float center = tile.x + 37.5f * scale;
  const auto nameplate = style.nameplate;
  constexpr auto seasonal_start = rexglue_guide::net::kUnoNameplatePrestige.size();
  const bool seasonal = nameplate >= seasonal_start;
  const float name_gutter = seasonal ? 24 * scale : 7 * scale;
  const float half = std::max({43 * scale, original_width * scale / 2 + 4 * scale,
                              text.x * 0.65f + 16 * scale, text.x / 2 + name_gutter});
  constexpr std::array backgrounds{
      IM_COL32(150, 186, 238, 255), IM_COL32(245, 158, 166, 255), IM_COL32(147, 217, 176, 255),
      IM_COL32(192, 173, 238, 255), IM_COL32(243, 192, 111, 255), IM_COL32(156, 227, 239, 255),
      IM_COL32(236, 231, 219, 255),
  };
  static_assert(backgrounds.size() == rexglue_guide::net::kUnoNameplatePrestige.size());
  const ImVec2 start{center - half, tile.y + (style.frame == ProgressionFrame::kNone ? 76 : 80) * scale};
  const ImVec2 end{center + half, start.y + 23 * scale};
  if (seasonal) {
    PaintSeasonalNameplate(*draw, start, end, scale, nameplate - seasonal_start);
    draw->AddRect({start.x - scale, start.y - scale}, {end.x + scale, end.y + scale}, IM_COL32(18, 8, 22, 255),
                  2 * scale, 0, 1.6f * scale);
  } else {
    using uno::art::Motif;
    constexpr std::array trim{Motif::kRivet, Motif::kHeart, Motif::kClover, Motif::kGem,
                              Motif::kStar, Motif::kSnow, Motif::kCoin};
    constexpr std::array accents{
        IM_COL32(52, 92, 168, 255), IM_COL32(186, 44, 66, 255), IM_COL32(38, 134, 76, 255),
        IM_COL32(112, 78, 180, 255), IM_COL32(186, 116, 24, 255), IM_COL32(30, 140, 164, 255),
        IM_COL32(150, 130, 92, 255),
    };
    static_assert(trim.size() == rexglue_guide::net::kUnoNameplatePrestige.size());
    if (gold)
      uno::art::Plate(*draw, start, end, scale, IM_COL32(70, 20, 38, 255), Motif::kCrown,
                      IM_COL32(255, 196, 84, 255));
    else
      uno::art::Plate(*draw, start, end, scale, backgrounds[nameplate], trim[nameplate], accents[nameplate]);
  }
  const float text_x = center - text.x / 2;
  const float text_y = start.y + (23 * scale - text.y) / 2;
  if (!gold) {
    rexglue_guide::ui::Text(draw, font, size, {text_x, text_y}, IM_COL32_BLACK, tag);
    return;
  }
  for (const auto offset : {ImVec2{-1, 0}, ImVec2{0, -1}, ImVec2{1, 0}, ImVec2{0, 1}}) {
    rexglue_guide::ui::Text(draw, font, size, {text_x + offset.x * scale, text_y + offset.y * scale},
                            IM_COL32(26, 17, 29, 255), tag);
  }
  const int first = draw->VtxBuffer.Size;
  rexglue_guide::ui::Text(draw, font, size, {text_x, text_y}, IM_COL32_WHITE, tag);
  const float phase = float(std::fmod(ImGui::GetTime(), 3.2) / 3.2);
  for (int i = first; i < draw->VtxBuffer.Size; ++i) {
    auto& vertex = draw->VtxBuffer[i];
    const float x = (vertex.pos.x - text_x) / std::max(text.x, 1.0f);
    const float light = std::max(0.0f, 1.0f - 4.0f * std::abs(x - (phase * 1.5f - 0.25f)));
    vertex.col = IM_COL32(255, int(201 + 52 * light), int(89 + 144 * light), 255);
  }
}

void DrawCountryFlag(rexglue_guide::ui::Textures& textures, ImDrawList& layers,
                     ImVec2 tile, float scale, unsigned flag) {
  if (!flag || flag > kCountryFlagNames.size()) return;
  constexpr int kColumns = 16;
  constexpr int kCellWidth = 44, kCellHeight = 36;
  constexpr int kWidth = kColumns * kCellWidth, kHeight = 16 * kCellHeight;
  // Keep the existing atlas with the program. On Android the native
  // executable path does not point at our app's loose asset files.
  static constexpr uint8_t atlas[]{
#include "uno_country_flag_atlas.inc"
  };
  const auto texture = textures.Picture("uno-country-flags", atlas);
  if (!texture) return;
  const auto index = flag - 1;
  const float u = float(index % kColumns) / kColumns;
  const float v = float(index / kColumns) / 16;
  const ImVec2 min{tile.x + 6 * scale, tile.y + 5 * scale};
  const ImVec2 max{min.x + 22 * scale, min.y + 18 * scale};
  auto* draw = &layers;
  draw->AddRectFilled(min, max, IM_COL32(20, 14, 23, 228), 3 * scale);
  draw->AddImage(texture, min, max, {u, v}, {u + 1.0f / kColumns, v + 1.0f / 16});
}


rexglue_guide::ui::TextureRef LocalLobbyGamerpic(rexglue_guide::ui::Textures& textures,
                 const rexglue_guide::AccountDisplay& profile) {
  return OwnedMenuGamerpic(textures,profile,"uno-local-fallback");
}

void DrawLobbyCosmetics(const ImGuiViewport& viewport, rexglue_guide::ui::Textures& textures,
                        const ProgressionAppearance& local) {
  const bool show_cosmetics = CosmeticsVisible();
  std::array<LobbyCosmeticTile, 4> tiles;
  {
    std::lock_guard lock(g_lobby_cosmetics_mutex);
    if (!g_lobby_cosmetic_scene) return;
    tiles = g_lobby_cosmetic_tiles;
  }
  const float scale = std::min(viewport.Size.x / 960.f, viewport.Size.y / 540.f);
  if (scale <= 0) return;
  const ImVec2 origin{viewport.Pos.x + (viewport.Size.x - 960 * scale) * .5f,
                      viewport.Pos.y + (viewport.Size.y - 540 * scale) * .5f};
  const auto screen = [&](ImVec2 p) { return ImVec2{origin.x + p.x * scale, origin.y + p.y * scale}; };
  const auto profile = rexglue_guide::live::Display();
  if (!profile.identity.signed_in || !profile.identity.xuid) return;
  auto& draw = *ImGui::GetBackgroundDrawList();
  for (const auto& tile : tiles) {
    if (!tile.xuid || std::count_if(tiles.begin(), tiles.end(), [&](const auto& other) {
          return other.xuid == tile.xuid;
        }) != 1) continue;
    const bool own_portrait = tile.xuid == profile.identity.xuid &&
        g_portrait_mode.load(std::memory_order_relaxed) == avatars::Mode::kGamerpic &&
        !g_camera_portrait_active.load(std::memory_order_relaxed);
    if (!show_cosmetics && !own_portrait) continue;
    auto appearance = local;
    std::string tag = profile.gamertag;
    if (tile.xuid != profile.identity.xuid) {
      const auto peer = rexglue_guide::net::FindUnoCosmeticsForXuid(tile.xuid);
      if (!peer) continue;
      appearance = {peer->level, static_cast<ProgressionBadge>(peer->badge),
                    static_cast<ProgressionFrame>(peer->frame), peer->prestige,
                    peer->prestige_badge, peer->country_flag, peer->nameplate};
      tag = rexglue_guide::net::UnoPeerGamertag(tile.xuid);
    }
    auto row_min = screen(tile.row_min), row_max = screen(tile.row_max);
    const auto photo = screen(tile.photo);
    const auto side = std::min(tile.photo_extent.x, tile.photo_extent.y) * scale;
    if (side < 4 || photo.x < row_min.x - scale || photo.y < row_min.y - scale ||
        photo.x + side > row_max.x + scale || photo.y + side > row_max.y + scale) continue;
    draw.PushClipRect(row_min, row_max, true);
    // Use the verified local account only. An empty or remote seat never
    // inherits its picture, and hiding cosmetics doesn't hide a gamerpic.
    if (own_portrait) {
      if (const auto picture = LocalLobbyGamerpic(textures,profile))
        draw.AddImage(picture, photo, {photo.x + side, photo.y + side});
    }
    if (!show_cosmetics) { draw.PopClipRect(); continue; }
    DrawProgressionCard(draw, photo, side / 75.f, appearance);
    DrawCountryFlag(textures, draw, photo, side / 75.f, appearance.country_flag);
    if (!tag.empty() && tile.tag_extent.x > 0 && tile.tag_extent.y > 0) {
      const ImVec2 tag_pos = screen(tile.tag);
      const ImVec2 tag_end{tag_pos.x + tile.tag_extent.x * scale,
                          tag_pos.y + tile.tag_extent.y * scale};
      const float s = std::min((tag_end.y - tag_pos.y) / 23.f, side / 75.f);
      if (s > 0.15f && tag_end.x > row_min.x && tag_pos.x < row_max.x &&
          tag_end.y > row_min.y && tag_pos.y < row_max.y) {
        draw.PushClipRect(tag_pos, tag_end, true);
        DrawNameplate(draw, {(tag_pos.x + tag_end.x) * .5f - 37.5f * s,
                             (tag_pos.y + tag_end.y) * .5f - 87.5f * s},
                      s, tag, appearance);
        draw.PopClipRect();
      }
    }
    draw.PopClipRect();
  }
}

// Where the signed-out wheel was last drawn on the match table (UI thread only).
struct OfflineWheel {bool valid=false; ImVec2 lo,hi; ImU32 light=0,dark=0;};
OfflineWheel g_offline_wheel;
// Test builds only (UNO_MATCH_PERF_TRACE): log each change in why the local
// gamerpic is or isn't drawn.
void TraceGamerpic(const std::string& state) {
  static const bool on = std::getenv("UNO_MATCH_PERF_TRACE") != nullptr;
  static std::string last;
  if (!on || state == last) return;
  last = state;
  REXSYS_INFO("UNO gamerpic: {}", state);
}

bool DrawMatchProgression(const ImGuiViewport& viewport, uint64_t scene,
                          rexglue_guide::ui::Textures& textures) {
  std::array<MatchGamerpic, 4> gamer_tiles;
  uint32_t local_seat;
  {
    std::lock_guard lock(g_match_prompt_mutex);
    if (g_match_prompt_scene != scene) {
      rexglue_guide::net::ClearUnoAvatar();
      TraceGamerpic("match data is for another screen");
      return false;
    }
    gamer_tiles = g_match_gamerpics;
    local_seat = g_match_local_seat;
  }
  const float scale = std::min(viewport.Size.x / 960.0f, viewport.Size.y / 540.0f);
  if (scale <= 0) return false;
  const auto local = CurrentProgressionAppearance();
  const bool show_cosmetics = CosmeticsVisible();
  auto& draw = *ImGui::GetBackgroundDrawList();
  const auto draw_tile = [&](ImVec2 position, const MatchGamerpic& tile, const ProgressionAppearance& style, bool video) {
    const auto visible = show_cosmetics ? style : ProgressionAppearance{.level = style.level};
    DrawProgressionCard(draw, position, scale, visible, true, video);
    DrawCountryFlag(textures, draw,
                    video ? ImVec2{position.x - 21 * scale, position.y - 15 * scale} : position, scale,
                    visible.country_flag);
    DrawNameplate(draw, position, scale, tile.gamertag, visible, tile.name_width);
  };
  const ImVec2 origin{viewport.Pos.x + (viewport.Size.x - 960 * scale) / 2,
                      viewport.Pos.y + (viewport.Size.y - 540 * scale) / 2};
  bool local_avatar_drawn = false;
  g_offline_wheel.valid = false;
  std::array<std::string_view,4> peer_tags{};
  for (size_t seat = 0; seat < gamer_tiles.size(); ++seat) {
    if (seat != local_seat && gamer_tiles[seat].corner && !gamer_tiles[seat].gamertag.empty() &&
        std::count_if(gamer_tiles.begin(), gamer_tiles.end(), [&](const auto& tile) {
          return tile.gamertag == gamer_tiles[seat].gamertag;
        }) == 1) peer_tags[seat] = gamer_tiles[seat].gamertag;
  }
  const auto peer_views = rexglue_guide::net::SnapshotUnoPeerPresentation(peer_tags);
  for (size_t seat = 0; seat < gamer_tiles.size(); ++seat) {
    const auto& tile = gamer_tiles[seat];
    if (!tile.corner) continue;
    const ImVec2 top_left{origin.x + tile.corner->x * scale, origin.y + tile.corner->y * scale};
    if (seat == local_seat) {
      const float inset = 2 * scale;
      const auto camera_allowed = g_camera_portrait_active.load(std::memory_order_relaxed);
#if defined(UNO_ANDROID_PORT)
      // Permission/preference is not evidence that a frame has been delivered.
      // A denied, disconnected or not-yet-active phone camera retains the gamerpic.
      const auto camera = camera_allowed && uno::camera015::HasRecentCommittedFrame();
#else
      const auto camera=camera_allowed;
#endif
      const auto painted = avatars::DrawPortrait(textures, draw, top_left.x + inset, top_left.y + inset,
                             75 * scale - 2 * inset, g_portrait_mode.load(std::memory_order_relaxed),
                             camera, scene);
      local_avatar_drawn = painted;
      bool fallback_drawn=false;
      bool tag_match=false;
      bool signed_in=false;
      const auto profile=rexglue_guide::live::Display();
      signed_in=StillDisplayOwner(profile.identity);
      tag_match=!tile.gamertag.empty() && tile.gamertag==profile.gamertag;
      if (!painted && !camera && !g_local_native_timer.load()
#if !defined(UNO_ANDROID_PORT)
          && !tile.picture_visible
#endif
          ) {
        // Android's stock Flash clip can be visible with a transparent tile.
        // Match the active account to the actual local seat, and draw the same
        // verified image as Player Stats. Do not obscure a camera or avatar.
        if (tag_match && signed_in) {
          auto fallback=OwnedMenuGamerpic(textures,profile,"uno-local-fallback");
#if defined(UNO_ANDROID_PORT)
          // The raw legacy tile cache may be missing even when the Guide has
          // the real picture. Borrow its exact image, never its placeholder.
          if(!fallback)fallback=rexglue_guide::live::ExactGuideLocalGamerpic(profile.identity,profile.gamerpic);
#endif
          if (fallback && StillDisplayOwner(profile.identity)) {
            draw.AddImage(fallback,{top_left.x+inset,top_left.y+inset},
                         {top_left.x+75*scale-inset,top_left.y+75*scale-inset});
            fallback_drawn=true;
          }
        }
      }
#if defined(UNO_ANDROID_PORT)
      bool texture = false;
      // A player with no signed-in profile has no account picture, and the
      // stock tile is transparent on Android. Match the computer players: the
      // UNO wheel from the owner's game files on a seat-colored tile.
      if (!painted && !camera && !fallback_drawn && !signed_in && !g_local_native_timer.load()) {
        static const std::vector<uint8_t> wheel_file=[]{
          const char* root=std::getenv("UNO_GAME_ROOT");
          if(!root) return std::vector<uint8_t>{};
          std::ifstream in(std::string(root)+"/Uno.png",std::ios::binary);
          return std::vector<uint8_t>(std::istreambuf_iterator<char>(in),{});
        }();
        if (!wheel_file.empty()) {
          const float edge = 4.5f * scale;  // inside the authored black frame
          const ImVec2 lo{top_left.x+edge,top_left.y+edge};
          const ImVec2 hi{top_left.x+75*scale-edge,top_left.y+75*scale-edge};
          // Take a seat color no computer player has in this match. They are
          // named "<Color> Player"; if a name is unrecognized, stay gray.
          struct Seat {const char* name; ImU32 light,dark;};
          static const std::array<Seat,6> seats{{
              {"Green",IM_COL32(120,190,110,255),IM_COL32(16,104,36,255)},
              {"Red",IM_COL32(220,120,130,255),IM_COL32(150,10,30,255)},
              {"Yellow",IM_COL32(245,205,110,255),IM_COL32(225,160,0,255)},
              {"Purple",IM_COL32(180,130,205,255),IM_COL32(95,25,150,255)},
              {"Blue",IM_COL32(120,150,215,255),IM_COL32(15,70,180,255)},
              {"Orange",IM_COL32(240,160,110,255),IM_COL32(225,95,10,255)}}};
          std::array<bool,6> used{};
          size_t others=0, known=0;
          for (size_t other=0; other<gamer_tiles.size(); ++other) {
            const auto& name=gamer_tiles[other].gamertag;
            if (other==local_seat || name.empty()) continue;
            ++others;
            for (size_t i=0;i<seats.size();++i)
              if (name.rfind(seats[i].name,0)==0) { used[i]=true; ++known; break; }
          }
          ImU32 light=IM_COL32(190,194,202,255), dark=IM_COL32(88,94,108,255);
          if (others && known==others)
            for (size_t i=0;i<seats.size();++i)
              if (!used[i]) { light=seats[i].light; dark=seats[i].dark; break; }
          draw.AddRectFilledMultiColor(lo,hi,light,light,dark,dark);
          g_offline_wheel={true,lo,hi,light,dark};
          if (const auto wheel=textures.Picture("uno-default-wheel",wheel_file)) {
            texture = true;
            draw.AddImage(wheel,lo,hi);
            fallback_drawn=true;
          }
        }
      }
#endif
#if defined(UNO_ANDROID_PORT)
      // Log only boolean state transitions, never names, IDs, images or tokens.
      const int bits=int(camera_allowed)|int(camera)<<1|int(painted)<<2|int(tile.picture_visible)<<3|
          int(signed_in)<<4|int(tag_match)<<5|int(fallback_drawn)<<6;
      static int prior_bits=-1;
      if(bits!=prior_bits){prior_bits=bits;
        SDL_Log("UNO Android tile route: allowed=%d live=%d avatar=%d stock_visible=%d owner=%d tag=%d drawn=%d",camera_allowed,camera,painted,tile.picture_visible,signed_in,tag_match,fallback_drawn);
      }
#endif
      draw_tile(top_left, tile, local, camera || tile.video);
      continue;
    }
    const auto& peer = peer_views[seat];
    if (!peer) continue;
    if (const auto& pixels = peer->avatar) {
      const auto frame=textures.RgbaShared("uno-peer-avatar-"+std::to_string(seat),pixels,pixels->rgba.data(),
           rexglue_guide::net::UnoAvatarFrame::kSide,rexglue_guide::net::UnoAvatarFrame::kSide);
      const float inset = 2 * scale;
      if (frame) draw.AddImage(frame, {top_left.x+inset,top_left.y+inset},
          {top_left.x+75*scale-inset,top_left.y+75*scale-inset});
    }
    const auto& cosmetic = peer->appearance;
    const ProgressionAppearance appearance{
        cosmetic.level, static_cast<ProgressionBadge>(cosmetic.badge), static_cast<ProgressionFrame>(cosmetic.frame),
        cosmetic.prestige, cosmetic.prestige_badge, cosmetic.country_flag, cosmetic.nameplate};
    draw_tile(top_left, tile, appearance, tile.video);
    // Preserve the peer identity from the same snapshot used for its cosmetics.
    {
      // With video, inside the bottom left corner of the picture.
      const ImVec2 center = tile.video ? ImVec2{top_left.x - 10 * scale, top_left.y + 60 * scale}
                                       : ImVec2{top_left.x - 12 * scale, top_left.y + 10 * scale};
      const ImVec2 min{center.x - 8 * scale, center.y - 8 * scale};
      const ImVec2 max{center.x + 8 * scale, center.y + 8 * scale};
      const auto& io = ImGui::GetIO();
      const bool finger = io.MouseSource == ImGuiMouseSource_TouchScreen;
      const float hit_pad = finger ? 9 * scale : 4 * scale;
      const bool hover = !io.WantCaptureMouse && ImGui::IsMouseHoveringRect(
          {min.x - hit_pad, min.y - hit_pad}, {max.x + hit_pad, max.y + hit_pad}, false)
#if defined(UNO_ANDROID_PORT)
          && (!finger || uno::android_ui::TouchControlsEnabled())
#endif
          ;
      DrawUnoPanel(draw, min, max, 4 * scale, hover ? 1.0f : 0.8f);
      for (int dot = -1; dot <= 1; ++dot) {
        draw.AddCircleFilled({center.x + dot * 3.2f * scale, center.y}, 1.1f * scale, kPanelGold);
      }
      if (hover) {
        if (!finger) ImGui::SetTooltip("Player options");
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          rexglue_guide::live::RequestGamercard(peer->xuid);
          return true;
        }
      }
    }
  }
  if (!local_avatar_drawn) rexglue_guide::net::ClearUnoAvatar();
  return false;
}
bool IsHolidaySeason(std::time_t now) {
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return false;
#else
  if (!localtime_r(&now, &local)) return false;
#endif
  if (local.tm_mon == 11) return local.tm_mday <= 25;
  if (local.tm_mon != 10) return false;
  const int november_first_weekday = (local.tm_wday - (local.tm_mday - 1) % 7 + 7) % 7;
  const int thanksgiving = 22 + (4 - november_first_weekday + 7) % 7;
  return local.tm_mday >= thanksgiving;
}

uint32_t PrependCredits(uno::native015::Memory& memory, uint32_t original) {
  // The game passes a localized, null-terminated UTF-16BE string to the edit control.
  if (!original || original % 2) return 0;
  auto* runtime=REX_RUNTIME(); if(!runtime)return 0;
  auto old_text=runtime->GetGuestMemory().ReadString16(original,32768);
  if(!old_text || old_text.value().size()>=32768)return 0;
  const size_t original_bytes=(old_text.value().size()+1)*sizeof(uint16_t);
  const size_t prefix_units = sizeof(kCreator) - 1 + sizeof(kThanks) - 1 + 6;
  const uint32_t combined = memory.SystemHeapAlloc(
      static_cast<uint32_t>(prefix_units * sizeof(uint16_t) + original_bytes));
  if (!combined) return 0;

  auto* out = memory.TranslateVirtual<uint16_t*>(combined);
  constexpr std::array<std::string_view, 4> prefix{kCreator, "\r\n", kThanks, "\r\n\r\n"};
  for (const auto line : prefix) {
    for (unsigned char ch : line) rex::memory::store_and_swap<uint16_t>(out++, ch);
  }
  for (auto c:old_text.value()) rex::memory::store_and_swap<uint16_t>(out++,c);
  rex::memory::store_and_swap<uint16_t>(out,0);
  return combined;
}

}  // namespace

bool CosmeticsVisible() { return (uno::menu015::Text("uno_show_cosmetics")=="true"); }

void SetCosmeticsVisible(bool visible) { (void)uno::menu015::Set("uno_show_cosmetics", (visible)?"true":"false"); }

void DrawCosmeticPreview(rexglue_guide::ui::Textures& textures, ImDrawList& draw,
                         float x, float y, float size, bool expanded,
                         CosmeticPreview kind, unsigned id, ProgressionAppearance equipped) {
  switch (kind) {
    case CosmeticPreview::Badge: equipped.badge = static_cast<ProgressionBadge>(id); break;
    case CosmeticPreview::Frame: equipped.frame = static_cast<ProgressionFrame>(id); break;
    case CosmeticPreview::Prestige: equipped.prestige_badge = id; break;
    case CosmeticPreview::Flag: equipped.country_flag = uint8_t(id); break;
    case CosmeticPreview::Nameplate: equipped.nameplate = uint8_t(id); break;
  }
  if (!expanded) {
    const ImVec2 center{x + size / 2, y + size / 2};
    switch (kind) {
      case CosmeticPreview::Badge:
        if (id) DrawProgressionBadge(draw, center, size / 30, equipped.badge);
        break;
      case CosmeticPreview::Prestige:
        if (id) DrawPrestigeBadge(draw, center, size / 34, id);
        break;
      case CosmeticPreview::Frame: {
        const float scale = size / 91;
        const ImVec2 tile{x + 8 * scale, y + 8 * scale};
        draw.AddRectFilled(tile, {tile.x + 75 * scale, tile.y + 75 * scale},
                           IM_COL32(72, 83, 103, 255), 3 * scale);
        DrawProgressionCard(draw, tile, scale, equipped, false);
        break;
      }
      case CosmeticPreview::Flag:
        if (id) DrawCountryFlag(textures, draw, {x - size / 6, y - size / 20}, size / 25, id);
        break;
      case CosmeticPreview::Nameplate: {
        const float scale = size / 95;
        equipped.prestige = 0;
        DrawNameplate(draw, {center.x - 37.5f * scale, center.y - 87.5f * scale},
                     scale, "UNO", equipped, 0, true);
        break;
      }
    }
    return;
  }

  const auto profile = rexglue_guide::live::Display();
  const float scale = size / 110;
  const float picture_side = 75 * scale;
  const ImVec2 tile{x + 6 * scale, y + 4 * scale};
  const ImVec2 end{tile.x + picture_side, tile.y + picture_side};
  const auto picture = profile.identity.signed_in ? OwnedMenuGamerpic(textures,profile,"uno-reward-preview-profile") : textures.Gamerpic(0);
  draw.AddRectFilled(tile, end, IM_COL32(76, 95, 120, 255), 3 * scale);
  if (picture) draw.AddImageRounded(picture, tile, end, {0, 0}, {1, 1}, IM_COL32_WHITE, 3 * scale);
  DrawProgressionCard(draw, tile, scale, equipped);
  DrawCountryFlag(textures, draw, tile, scale, equipped.country_flag);
  DrawNameplate(draw, tile, scale, profile.identity.signed_in ? std::string_view(profile.gamertag) : "Player",
                equipped, 0, true);
}

std::span<const ChallengeReward> ChallengeRewards() {
  static const auto rewards = [] {
    std::vector<ChallengeReward> values;
    const auto& calendar = GetEventCalendar();
    for (size_t day = 0; day < calendar.size(); ++day) {
      for (const auto& challenge : calendar[day]) {
        if (challenge.reward_id) {
          values.push_back({challenge.reward_id, challenge.badge_reward, challenge.reward_name,
                            kEventDays[day], challenge.description});
        }
      }
    }
    return values;
  }();
  return rewards;
}

const ChallengeReward* FindChallengeReward(unsigned id) {
  if (id < kFirstChallengeCosmetic || id > kLastChallengeCosmetic) return nullptr;
  const auto rewards = ChallengeRewards();
  const auto found = std::find_if(rewards.begin(), rewards.end(),
                                  [id](const ChallengeReward& reward) { return reward.id == id; });
  return found == rewards.end() ? nullptr : &*found;
}

void SetCommunityProgressRoot(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_event_progress_mutex);
  g_event_progress_root = user_data_root / "CommunityEvents";
  g_event_progress_file.clear();
  g_event_progress_valid = false;
  g_event_progress_retry = {};
  g_event_progress = 0;
}

void RepairLauncherConfig(const std::filesystem::path& path) {
  constexpr uintmax_t kMaxConfigBytes = 1024 * 1024;
  std::error_code error;
  const auto bytes = std::filesystem::file_size(path, error);
  if (error || bytes == 0 || bytes > kMaxConfigBytes) return;
  std::string original(bytes, '\0');
  if (!std::ifstream(path, std::ios::binary).read(original.data(), original.size())) return;
  // Older manifests wrote the display unit into the numeric TOML value.
  static const std::regex legacy_hdr(
      R"((^[ \t]*uno_hdr_paper_white[ \t]*=[ \t]*[0-9]+(?:\.[0-9]+)?)(?:[ \t]+nits)+([ \t]*(?:#[^\r\n]*)?\r?$))",
      std::regex::ECMAScript);
  // Apply the anchored expression one line at a time. VS 2022 does not
  // provide the multiline flag, and VS 2026 changed the default anchoring.
  std::string repaired;
  repaired.reserve(original.size());
  for (size_t start = 0; start < original.size();) {
    const auto newline = original.find('\n', start);
    const auto end = newline == std::string::npos ? original.size() : newline;
    const auto line = original.substr(start, end - start);
    if (line.find("uno_hdr_paper_white") != std::string::npos) {
      repaired += std::regex_replace(line, legacy_hdr, "$1$2");
    } else {
      repaired += line;
    }
    if (newline == std::string::npos) break;
    repaired += '\n';
    start = newline + 1;
  }
  if (repaired == original) return;
  auto staged = path;
  staged += ".repair-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
  std::ofstream file(staged, std::ios::binary);
  file.write(repaired.data(), repaired.size());
  file.close();
  if (file) {
    std::filesystem::rename(staged, path, error);
    if (!error) return;
  }
  std::filesystem::remove(staged, error);
  REXLOG_WARN("UNO could not repair the HDR brightness value in {}", PathUtf8(path));
}

void InstallCommunicationPrivacy(std::filesystem::path config_path) {
  using rexglue_guide::Menu;
  rexglue_guide::AddMenu({
      .id = "uno.communication_privacy",
      .title = "Communication Privacy",
      .place = rexglue_guide::MenuPlace::kDetached,
      .window = {.anchor = rexglue_guide::MenuAnchor::kCenter, .hold_input = true},
      .build = [config_path = std::move(config_path)](Menu& menu) {
        static const std::vector<std::string> audiences{"Everyone", "Friends Only", "Off"};
        int video = uno::menu015::Text("uno_video_chat") != "true" ? 2 : int(uno::menu015::Text("uno_video_friends_only") == "true");
        int voice = 2;
        const bool voice_changed = false;
        menu.Button("Voice Chat", {.detail = "Disabled", .disabled = true});
        menu.Text("RexLiveless does not currently support voice chat capabilities at this time.", Menu::Tone::kDim);
        const bool video_changed = menu.Choice("Video Chat", &video, audiences);
        static bool save_failed = false;
        const auto save_privacy = [&](std::string_view enabled, std::string_view friends, int audience) {
          const std::array<std::pair<std::string_view, bool>, 2> values{{
              {enabled, audience != 2}, {friends, audience == 1},
          }};
          if(config_path.empty()||!uno::menu015::Editable(enabled)||!uno::menu015::Editable(friends))return false;
          const auto old_enabled=uno::menu015::Text(enabled),old_friends=uno::menu015::Text(friends);
          if(uno::menu015::Set(enabled,"false")&&uno::menu015::Set(friends,audience==1?"true":"false")&&
             uno::menu015::Set(enabled,audience==2?"false":"true")&&REX_SETTINGS().Save(config_path))return true;
          (void)uno::menu015::Set(friends,old_friends);(void)uno::menu015::Set(enabled,old_enabled);return false;
        };
        if (voice_changed || video_changed) {
          save_failed = false;
          if (voice_changed) save_failed = !save_privacy("uno_voice_chat", "uno_voice_friends_only", voice);
          if (video_changed) save_failed = !save_privacy("uno_video_chat", "uno_video_friends_only", video) || save_failed;
        }
        if (save_failed) menu.Text("Could not save privacy settings.", Menu::Tone::kError);
        menu.Text("Your webcam still requires enabling and saving Video in Player Settings.",
                  Menu::Tone::kDim);
        if (menu.Button("Done")) rexglue_guide::ShowMenu("uno.communication_privacy", false);
      },
  });
}

void SetFreshGamerpicDefault(bool fresh) {
  g_fresh_gamerpic_default.store(fresh, std::memory_order_release);
}

void SuspendCameraCapture015() { uno::camera015::Suspend(); }

void SetCameraPreferenceTracking(bool active) {
  std::lock_guard lock(g_camera_preference_mutex);
  g_track_camera_preference = active;
  g_video_capture_allowed = false;
  uno::camera015::SetUsbCamHostCaptureAllowed(false);
}

// Called only after the title's own keystroke poll returns EMPTY, so real
// input keeps priority. Returns XINPUT_KEYSTROKE flags: 1 down, 2 up, 0 none.
uint16_t TakePromptKey(uint32_t requested_user, uint32_t flags, uint32_t& actual_user, uint16_t& key) {
  std::lock_guard lock(g_native_prompt_mutex);
  auto& queue = g_prompt_keys;
  if (!queue.scene) return 0;
  if ((rexglue_guide::IsOpen() && !queue.through_guide) || std::chrono::steady_clock::now() >= queue.expires ||
      queue.next >= queue.keys.size() ||
      (!queue.release && queue.scene != g_pointer_scene.load(std::memory_order_relaxed))) {
    queue = {};
    return 0;
  }
  const uint32_t devices = flags & 0xff;
  if ((devices && !(devices & 1)) || (!(flags & (1u << 30)) && requested_user != queue.user)) return 0;
  actual_user = queue.user;
  key = queue.keys[queue.next];
  if (!queue.release) {
    queue.release = true;
    return 1;
  }
  queue.release = false;
  if (++queue.next == queue.keys.size()) queue = {};
  return 2;
}


void ObserveMenuScene() {
  auto* kernel = REX_RUNTIME();
  if (!kernel || kernel->GetTitleID() != 0x584107F3) {
    uno::menu015::lobby_controls.store(false);
    g_pointer_scene.store(0, std::memory_order_relaxed);
    g_streamer_state.Clear();
    g_display_scene.store(0, std::memory_order_relaxed);
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
    g_discord_activity.store(discord::PackActivity(discord::Scene::unknown),std::memory_order_relaxed);
#endif
    g_camera_prompts.store(CameraPrompts::kHidden, std::memory_order_relaxed);
    return;
  }
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  {
    std::lock_guard lock(g_camera_preference_mutex);
    const bool video_allowed = g_track_camera_preference &&
        uno::menu015::Text("uno_video_chat") == "true" &&
        memory->Readable(kSavedVideoEnabled,1) &&
        *memory->TranslateVirtual(kSavedVideoEnabled) == 1 &&
        uno::menu015::CaptureDriverAvailable();
    g_camera_portrait_active.store(video_allowed, std::memory_order_relaxed);
    if (g_track_camera_preference && memory->Readable(kSavedAvatarEnabled,1)) {
      const auto avatar = *memory->TranslateVirtual(kSavedAvatarEnabled);
      g_portrait_mode.store(avatar == 1 ? avatars::Mode::kAvatar : avatars::Mode::kGamerpic,
                            std::memory_order_relaxed);
    }
    if (g_video_capture_allowed != video_allowed) {
      uno::camera015::SetUsbCamHostCaptureAllowed(video_allowed);
      g_video_capture_allowed = video_allowed;
      REXSYS_DEBUG("UNO: saved Video setting {} host capture",
                    video_allowed ? "enabled" : "disabled");
    }
  }
  const auto scene = rex::memory::load_and_swap<uint32_t>(
      memory->TranslateVirtual(kActiveScene));

  uint64_t scene_key = 0;
  uint32_t vtable = 0;
  auto camera_prompts = CameraPrompts::kHidden;
  if (scene && scene % alignof(uint32_t) == 0 && memory->Readable(scene,4)) {
    vtable = rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(scene));
    if (vtable == kMainMenuVtable) {
      FinishStartupAudio();
      if (g_fresh_gamerpic_default.load(std::memory_order_acquire)) {
        // The saved preference byte is not the live portrait selection. Stock
        // Player Settings uses this native getter/setter pair (mode 0 Avatar,
        // mode 1 Gamerpic). Apply once only for a fresh profile, on its guest
        // title thread after the main scene and live menu owner exist.
        constexpr uint32_t table=0x924A8688, active=0x923EDF40;
        constexpr uint32_t getter=0x920AA048, setter=0x920A9FA0;
        constexpr uint32_t title_object=0x9242E4B0;
        auto* thread=uno::native015::ThreadState::Get();
        uno::native015::Dispatcher dispatcher(*kernel);
        if(thread && memory->Readable(active+4,4) && memory->Readable(title_object,4) &&
           memory->Readable(table,52) && memory->Writable(kSavedAvatarEnabled,1) &&
           dispatcher.GetFunction(getter) && dispatcher.GetFunction(setter)) {
          const auto read=[&](uint32_t a){return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));};
          const auto user=read(active+4), object=read(title_object);
          if(user<4 && object && memory->Readable(object,4)) {
            const auto vt=read(object);
            if(vt && vt<=UINT32_MAX-72 && memory->Readable(vt+68,4) && dispatcher.GetFunction(read(vt+68))) {
              uint64_t get_args[]{table,user,1};
              auto mode=dispatcher.ExecuteTrap(thread,getter,get_args,3);
              if(mode==0) {
                uint64_t set_args[]{table,user,1,1,1};
                dispatcher.ExecuteTrap(thread,setter,set_args,5);
                mode=dispatcher.ExecuteTrap(thread,getter,get_args,3);
              }
              if(mode==1 && g_fresh_gamerpic_default.exchange(false,std::memory_order_acq_rel)) {
                *memory->TranslateVirtual(kSavedAvatarEnabled)=0;
                g_portrait_mode.store(avatars::Mode::kGamerpic,std::memory_order_relaxed);
                REXSYS_INFO("UNO: applied fresh native Gamerpic default.");
              }
            }
          }
        }
      }
    }
    if (LayoutFor(vtable) || vtable == kMatchVtable || DesktopMenuGlyphs(vtable) ||
        DesktopEscapeBack(vtable) || vtable == kGameRulesVtable)
      scene_key = (uint64_t{vtable} << 32) | scene;
    // Do not override a player who reaches portrait settings before a deferred
    // fresh-default application can be verified.
    if (vtable == kPlayerSettingsVtable) g_fresh_gamerpic_default.store(false,std::memory_order_release);
    // Match the visibility rules in the TU5 Player Settings refresh at 0x920974C8.
    if (vtable == kPlayerSettingsVtable && memory->Readable(scene,180) &&
        *memory->TranslateVirtual(scene + 138) && *memory->TranslateVirtual(scene + 172)) {
      const auto zoom = rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(scene + 176));
      camera_prompts = CameraPrompts::kZoom;
      if (zoom != 1) {
        camera_prompts = *memory->TranslateVirtual(scene + 137) ? CameraPrompts::kAdjustView :
                                                                CameraPrompts::kAdjustViewAndPreview;
      }
    }
  }
  // The controls page is index zero in the actual TU5 How To Play scene.
  // Other native pages keep every original instruction and graphic.
  g_how_controls_scene.store(
      vtable==kHowToPlayVtable && scene_key && memory->Readable(scene+128,4) &&
      rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(scene+128))==0
          ? scene_key : 0,std::memory_order_release);
  g_pointer_scene.store(scene_key, std::memory_order_relaxed);
  // Opening the Guide pauses a single-player hand too, so the pause menu is there behind it.
  static bool guide_was_open = false;
  const bool guide_open_now = rexglue_guide::IsOpen();
  if (guide_open_now && !std::exchange(guide_was_open, true)) g_pause_wanted.store(true, std::memory_order_relaxed);
  if (!guide_open_now) guide_was_open = false;
  if (g_pause_wanted.exchange(false, std::memory_order_relaxed) && vtable == kMatchVtable) {
    // Offline only: press Start so the game's own pause menu opens. Online hands carry on.
    const auto read=[&](uint32_t a)->std::optional<uint32_t>{if(!a||a%4||!memory->Readable(a,4))return {};return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));};
    std::optional<uint32_t> online;
    if(auto board=read(kMatchBoard);board&&*board&&*board<=UINT32_MAX-1592)
      if(auto mode=read(*board+1588);mode&&*mode&&*mode<=UINT32_MAX-4)
        if(auto model=read(*mode);model&&*model&&read(*model)==0x92061C78) online=read(*mode+4);  // the game model
    if (online && !*online) {
      const auto user = read(kActiveMenuUser).value_or(0) & 0xff;
      std::lock_guard lock(g_native_prompt_mutex);
      g_prompt_keys = {scene_key, user < 4 ? user : 0u, {uint16_t(0x5814)}, 0, false,
                       std::chrono::steady_clock::now() + std::chrono::seconds(2), true};
    }
  }
  g_camera_prompts.store(camera_prompts, std::memory_order_relaxed);
  ObserveNativeMenuPrompts(*kernel, scene, vtable);
  ObserveLeaderboardPointer(*kernel, scene_key);
  // No cosmetics in the lobby (Bradley): they cover its Wins, Losses and Rank. They show at the table.
  ObservePlayerMatchPointer(*kernel, scene_key);
  ObservePrivateSeats(*kernel, scene_key);
  ObserveVolumeSliders(*kernel, scene_key);
  ObserveRuleChoosers(*kernel, scene_key);
  uno::menu015::lobby_controls.store(vtable==kGameLobbyVtable);
  g_display_scene.store(vtable, std::memory_order_relaxed);
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
  auto public_scene=discord::Scene::menu;
  uint32_t public_round=0;
  // The scene hook runs on the game thread. Read the known public flash
  // round at a bounded rate, never on the Discord/UI worker.
  static uint64_t round_scene_key=0;
  static uint32_t sampled_round=0;
  static auto round_sample_at=discord::Clock::time_point{};
  if(vtable==kGameLobbyVtable) public_scene=discord::Scene::lobby;
  else if(vtable==kMatchVtable) {
    // Read only the validated native match mode, never account or lobby identity.
    const auto read=[&](uint32_t a)->std::optional<uint32_t>{if(!a||a%4||!memory->Readable(a,4))return {};return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));};
    std::optional<uint32_t> online;
    if(auto board=read(kMatchBoard);board&&*board&&*board<=UINT32_MAX-1592)
      if(auto mode=read(*board+1588);mode&&*mode&&*mode<=UINT32_MAX-4)
        if(auto model=read(*mode);model&&*model&&*model<=UINT32_MAX-64&&read(*model)==0x92061C78)
          if(auto seats=read(*model+60);seats&&*seats>=2&&*seats<=4) online=read(*mode+4);
    public_scene=discord::MatchScene(online);
    const auto now=discord::Clock::now();
    if(round_scene_key!=scene_key || now-round_sample_at>=std::chrono::seconds(1)) {
      round_scene_key=scene_key;round_sample_at=now;sampled_round=0;
      if(auto board=read(kMatchBoard);board&&*board&&*board<=UINT32_MAX-11)
        if(auto object=read(*board+8);object&&*object&&read(*object)) {
          FlashProperties properties(*kernel,*object);
          if(properties)sampled_round=discord::ValidRound(properties.Number("_root.DiscardPile.RoundNumber"));
        }
    }
    public_round=sampled_round;
  } else if(vtable==kPauseMenuVtable||vtable==kRoundSummaryVtable||vtable==kGameSummaryVtable||vtable==kCommandCardsVtable) {
    const auto prior=g_discord_activity.load(std::memory_order_relaxed);
    public_scene=discord::IsMatch(discord::ActivityScene(prior))?discord::ActivityScene(prior):discord::Scene::match;
    public_round=discord::ActivityRound(prior);
  } else if(!vtable) public_scene=discord::Scene::unknown;
  if(!discord::IsMatch(public_scene)){round_scene_key=0;sampled_round=0;round_sample_at={};}
  g_discord_activity.store(discord::PackActivity(public_scene,public_round),std::memory_order_relaxed);
#endif
#if defined(UNO_ANDROID_PORT)
  if(rexglue_guide::IsOpen()){
    std::lock_guard lock(g_native_prompt_mutex);
    g_prompt_keys={};
    if(g_native_pointer_tap.summary_touch_handle)g_native_pointer_tap={};
  }
#endif
  ApplyNativePointerTap(*kernel, scene_key);
  ObserveListRows(*kernel, scene_key);
#if defined(UNO_ANDROID_PORT)
  ApplyAndroidPause(*kernel,scene_key);
#endif
  ApplyMenuPointer(*kernel, scene_key);
  ApplyMatchPointer(*kernel, scene_key);
  ObserveStreamerMatch(*kernel, scene_key);
  ObserveMatchPrompts(*kernel, scene_key);
}

void MainMenuDialog::SyncLauncherAchievements() {
  const auto now = std::time(nullptr);
  if (now == last_achievement_check_) return;
  last_achievement_check_ = now;
  auto* kernel = REX_RUNTIME();
  if (!kernel || kernel->GetTitleID() != 0x584107F3) return;
  auto& manager = kernel->GetAchievementManager();
  const auto achievements = manager.ListAchievements();
  if (achievements.empty()) return;

  const bool connected = rl_ach_connected();
  if (!connected) {
    launcher_achievements_ready_ = false;
    reported_achievements_.clear();
  }
  unsigned original_unlocked = 0;
  for (const auto& achievement : achievements) {
    if (connected && !launcher_achievements_ready_) {
      rl_ach_native_define(achievement.id, achievement.label.c_str(),
                           achievement.description.c_str(), achievement.gamerscore);
    }
    if (!manager.IsUnlocked(achievement.id)) continue;
    if (achievement.id >= 1 && achievement.id <= 12) ++original_unlocked;
    if (connected && reported_achievements_.insert(achievement.id).second) {
      if (launcher_achievements_ready_) rl_ach_native(achievement.id);
      else rl_ach_native_earlier(achievement.id);
    }
  }
  launcher_achievements_ready_ = connected;
  if (original_unlocked == 12) RecordAchievementCompletion();
}

#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
static discord::DesktopPresence& UnoDiscordPresence() { static discord::DesktopPresence instance; return instance; }
static void UpdateUnoDiscordPresence() {
#if defined(__ANDROID__)
  if(!g_discord_android_ready.Ready()){UnoDiscordPresence().Stop();return;}
#endif
  const auto activity=g_discord_activity.load(std::memory_order_relaxed);
  UnoDiscordPresence().Tick((uno::menu015::Text("uno_discord_presence")=="true") && !(uno::menu015::Text("uno_streamer_mode")=="true"),
    discord::ActivityScene(activity),rex::platform::GetExecutableFolder(),discord::Clock::now(),discord::ActivityRound(activity));
}
namespace {
struct PresencePulse {
  struct Token { std::atomic_bool active{true}, pending{false}; };
  std::shared_ptr<Token> token=std::make_shared<Token>();
  std::jthread pump;
  explicit PresencePulse(rex::ui::IUISystem& ui) {
    if(!discord::ApplicationId(UNO_DISCORD_APPLICATION_ID))return;
    pump=std::jthread([&ui,weak=std::weak_ptr(token)](std::stop_token stop) {
      using namespace std::chrono_literals;
      while(!stop.stop_requested()) {
        if(auto t=weak.lock();t&&t->active.load()&&!t->pending.exchange(true))
          ui.PostTask([weak] {
            if(auto t=weak.lock();t&&t->active.load()){t->pending.store(false);UpdateUnoDiscordPresence();}
          });
        std::this_thread::sleep_for(250ms);
      }
    });
  }
  ~PresencePulse(){token->active.store(false);pump.request_stop();if(pump.joinable())pump.join();}
};
std::unique_ptr<PresencePulse> g_presence_pulse;
}
#endif
// A sign-in may complete during the logos; presentation waits for real guest Home.
static std::atomic_bool g_visible_home_for_signin_toast{false};
bool HasShownMainMenuForSigninToast() {
  return g_visible_home_for_signin_toast.load(std::memory_order_acquire);
}
MainMenuDialog::MainMenuDialog(rex::ui::IUISystem& ui,std::filesystem::path live_config)
    : ui_(ui),live_config_(std::move(live_config)) {
  g_visible_home_for_signin_toast.store(false,std::memory_order_release);
  uno::camera015::Start();
  input_guard_=ui_.AddEventListener(*this);
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
  g_presence_pulse=std::make_unique<PresencePulse>(ui_);
#endif
}

MainMenuDialog::~MainMenuDialog() {
  uno::camera015::StopUnoUsbCamHost();
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
  g_presence_pulse.reset();
  UnoDiscordPresence().Stop();
#endif

  FlushProgressionPlaytime();
  input_guard_={};
  CancelVolumeSliderPointer();
}

void MainMenuDialog::OnUIEvent(const rex::ui::UIEvent& event) {
  if(event.GetType()==rex::ui::UIEvent::Type::kFocus && !ui_.IsFocused())OnLostFocus();
}
void MainMenuDialog::OnLostFocus() {
#if defined(UNO_ANDROID_PORT)
  g_android_perf_focus_epoch.fetch_add(1,std::memory_order_relaxed);
#endif
  g_pause_wanted.store(true,std::memory_order_relaxed);
  FlushProgressionPlaytime();
  escape_owned_=false;
  volume_mouse_owned_.store(false,std::memory_order_relaxed);
  volume_mouse_suppressed_.store(false,std::memory_order_relaxed);
  CancelVolumeSliderPointer();
  std::lock_guard lock(g_native_prompt_mutex);
  if(g_native_pointer_tap.keyboard_back)g_native_pointer_tap={};
#if defined(UNO_ANDROID_PORT)
  if(g_native_pointer_tap.summary_touch_handle)g_native_pointer_tap={};
  g_prompt_keys={};
#endif
}
bool MainMenuDialog::VolumeStagePointer(const rex::InputEvent& event,float& x,float& y) const {
  const auto scale=std::min(width_/960.f,height_/540.f);
  if(!(scale>0))return false;
  x=(event.x-(width_-960.f*scale)*.5f)/scale;
  y=(event.y-(height_-540.f*scale)*.5f)/scale;
  return std::isfinite(x)&&std::isfinite(y);
}
// The player's own Back key, which Escape stands in for on menus.
rex::VirtualKey BackKey() {
  if (const auto setting = REX_SETTINGS().Find("hid.keybind_b")) {
    if (const auto chords = rex::ParseKeyChordList(setting.value()->GetText()); chords && !chords->empty())
      return chords->front().key;
  }
  return rex::VirtualKey::kBack;
}
void MainMenuDialog::OnInputEvent(rex::InputEvent& event) {
  using Type=rex::InputEvent::Type;
  if(event.type==Type::kResize){width_=float(event.width);height_=float(event.height);return;}
  if(event.type==Type::kFocusLost){OnLostFocus();return;}
  if(event.type==Type::kKeyUp && event.key==rex::VirtualKey::kEscape){
    if(std::exchange(escape_owned_,false))event.handled=true;
    if(std::exchange(escape_as_back_,false))event.key=BackKey();
    return;
  }
  if(event.type==Type::kButtonUp && event.button==rex::MouseButton::kLeft && volume_mouse_owned_.exchange(false)){
    // SDL3 may report stale button-up coordinates after the UI acquires or releases capture.
    // Commit the last actual motion sample; release must not move the slider again.
    ReleaseVolumeSliderPointer();volume_mouse_suppressed_.store(true);event.handled=true;return;
  }
  if(event.handled || !ui_.IsFocused() || rexglue_guide::IsOpen()){
    if(volume_mouse_owned_.exchange(false))CancelVolumeSliderPointer();return;
  }
  if(event.type==Type::kKeyDown && event.key==rex::VirtualKey::kEscape){
    if(event.repeat){if(escape_owned_)event.handled=true;if(escape_as_back_)event.key=BackKey();return;}
    escape_owned_=false;escape_as_back_=false;
    if(event.modifiers!=rex::KeyModifiers::kNone||capture_keyboard_)return;
    const auto scene=g_pointer_scene.load(std::memory_order_relaxed);const auto vtable=uint32_t(scene>>32);
    if(vtable==kCommandCardsVtable){
      // Escape is "Do Not Show Again" here: the X button, as a click on the prompt sends it.
      std::lock_guard lock(g_native_prompt_mutex);
      if(!g_prompt_keys.scene)
        g_prompt_keys={scene,0u,{uint16_t(0x5802)},0,false,std::chrono::steady_clock::now()+std::chrono::seconds(1)};
      escape_owned_=true;event.handled=true;return;
    }
    // Menus treat Start as Select, so pass Escape on as Back everywhere except
    // the match table, where it still pauses.
    if(!DesktopEscapeBack(vtable)){
      if(vtable!=kMatchVtable&&(LayoutFor(vtable)||DesktopMenuGlyphs(vtable))){
        escape_as_back_=true;event.key=BackKey();
      }
      return;
    }
    std::lock_guard lock(g_native_prompt_mutex);constexpr size_t kBackPrompt=1;
    // Consume Escape on the exact known back/cancel screens even if their
    // first native prompt sample is pending. Otherwise the guest keyboard
    // mapping can activate the selected menu item instead of going back.
    // The guest-thread dispatcher still validates the scene and handle.
    g_native_pointer_tap={scene,kBackPrompt,true};escape_owned_=true;event.handled=true;return;
  }
  const auto key=g_pointer_scene.load(std::memory_order_relaxed);float x=0,y=0;
  if(event.type==Type::kButtonDown&&event.button==rex::MouseButton::kLeft&&!capture_mouse_&&VolumeStagePointer(event,x,y)&&HandleVolumeSliderPointer(key,x,y,true,true)){
    volume_mouse_owned_.store(true);volume_mouse_suppressed_.store(true);event.handled=true;
  }else if(event.type==Type::kMotion&&volume_mouse_owned_.load()){
    if(!VolumeStagePointer(event,x,y)||!HandleVolumeSliderPointer(key,x,y,false,true)){volume_mouse_owned_.store(false);CancelVolumeSliderPointer();return;}
    volume_mouse_suppressed_.store(true);event.handled=true;
  }
}

#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)

#endif

void MainMenuDialog::OnDraw(ImGuiIO& io) {
  uno::camera015::TickUI();
  if(width_<=0||height_<=0){width_=io.DisplaySize.x*io.DisplayFramebufferScale.x;height_=io.DisplaySize.y*io.DisplayFramebufferScale.y;}
  const bool popup=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
  capture_mouse_=io.WantCaptureMouse||popup;
  capture_keyboard_=io.WantCaptureKeyboard||io.WantTextInput||popup;
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
  UpdateUnoDiscordPresence();
#endif
  if (const auto change = live_config_.Poll(LiveSettingsFile::Clock::now())) {
    const auto editable = [](const char* name) {
      return uno::menu015::Editable(name);
    };
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
    if (change->discord_presence && editable("uno_discord_presence"))
      (void)uno::menu015::Set("uno_discord_presence", (*change->discord_presence)?"true":"false");
#endif
    if(change->hdr_paper_white&&editable("gpu.d3d12.hdr_brightness"))(void)uno::menu015::Set("gpu.d3d12.hdr_brightness",std::to_string(*change->hdr_paper_white));
    if(change->hdr_black_millinits&&editable("gpu.d3d12.hdr_black_millinits"))(void)uno::menu015::Set("gpu.d3d12.hdr_black_millinits",std::to_string(*change->hdr_black_millinits));
    if(change->deadzone_percent&&editable("uno.controller_deadzone_percent"))(void)uno::menu015::Set("uno.controller_deadzone_percent",std::to_string(*change->deadzone_percent));
    if(change->mono_audio&&editable("apu.sdl.mono"))(void)uno::menu015::Set("apu.sdl.mono",*change->mono_audio?"true":"false");
    if (change->streamer_mode && editable("uno_streamer_mode"))
      (void)uno::menu015::Set("uno_streamer_mode", (*change->streamer_mode)?"true":"false");
    if (change->obs_overlay && editable("uno_obs_overlay"))
      (void)uno::menu015::Set("uno_obs_overlay", (*change->obs_overlay)?"true":"false");
    if (change->show_cosmetics && editable("uno_show_cosmetics"))
      SetCosmeticsVisible(*change->show_cosmetics);
    if (change->show_fps && editable("uno_show_fps"))
      (void)uno::menu015::Set("uno_show_fps", (*change->show_fps)?"true":"false");
    if(change->card_counter&&editable("uno_card_counter"))(void)uno::menu015::Set("uno_card_counter",(*change->card_counter)?"true":"false");
    if (change->show_other_avatars && editable("uno_show_other_avatars"))
      (void)uno::menu015::Set("uno_show_other_avatars", (*change->show_other_avatars)?"true":"false");
  }
  // One percentage setting for Launcher, standalone and Guide. Preserve an
  // explicit legacy/native deadzone on first use; never override CLI/env locks.
  {

    auto& pct=uno::menu015::settings.controller_deadzone_percent;
    const auto native=REX_SETTINGS().Find("hid.left_stick_deadzone");
    if(native&&previous_deadzone_percent_<0&&pct.GetLayer()<=rex::SettingLayer::kTitle&&native.value()->GetLayer()>rex::SettingLayer::kTitle)
      (void)pct.Set(std::clamp(int(std::lround(std::strtod(native.value()->GetText().c_str(),nullptr)*100.0)),0,99));
    const int value=pct.Get();if(value!=previous_deadzone_percent_&&native&&uno::menu015::Editable("hid.left_stick_deadzone")){
      (void)uno::menu015::Set("hid.left_stick_deadzone",std::to_string(value/100.0));previous_deadzone_percent_=value;
    }
  }
#if defined(UNO_ANDROID_PORT)
  // Streamer Mode protects private Guide/UI data on Android independently.
  // The desktop browser-source endpoint is not exposed on phones/headsets,
  // including when an imported desktop settings file enables the flag.
  UpdateStreamerBrowser(false);
#else
  UpdateStreamerBrowser((uno::menu015::Text("uno_streamer_mode")=="true") && (uno::menu015::Text("uno_obs_overlay")=="true"));
#endif
  PublishAvatarVisibility((uno::menu015::Text("uno_show_other_avatars")=="true"));
  prompt_textures_.EndFrame();
  rl_ach_frame();
  SyncLauncherAchievements();
  const auto scene = g_pointer_scene.load(std::memory_order_relaxed);
  const auto* layout = LayoutFor(static_cast<uint32_t>(scene >> 32));
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const auto display_scene = g_display_scene.load(std::memory_order_relaxed);
  SampleProgressionPlaytime(display_scene != 0 && ui_.IsFocused(), static_cast<uint64_t>(reinterpret_cast<uintptr_t>(this)));
  if(display_scene==kMainMenuVtable && layout!=nullptr && ui_.IsFocused() &&
      viewport && viewport->Size.x>0 && viewport->Size.y>0)
    g_visible_home_for_signin_toast.store(true,std::memory_order_release);
  const bool paused = display_scene == kPauseMenuVtable;
  const bool guide_open = rexglue_guide::IsOpen();
#if defined(UNO_ANDROID_PORT)
  const auto touch_scene=ClassifyAndroidTouchScene(display_scene,scene);
  const auto draw_android_touch_controls=[&](const HudSafeArea* safe) {
    // Host modal, private Guide or invalid/unfocused surface owns input.
    if(guide_open||popup||touch_scene==TouchScene::hidden||!ui_.IsFocused()||!viewport||
        viewport->Size.x<=0||viewport->Size.y<=0)return false;
    const bool in_match=touch_scene==TouchScene::match;
    const int guide_row=in_match?1:0;
    uno::android_ui::GuidePlacement placement{};
    if(safe&&(display_scene==kMainMenuVtable||in_match)){
      const float clock_scale=std::clamp(std::min(viewport->Size.x/960.f,viewport->Size.y/540.f),0.6f,4.0f)*kHudEnlargement;
      const float ticker_scale=clock_scale/1.15f;
      if(in_match)placement={false,-FLT_MAX,viewport->Pos.y+safe->clock_top+2.f*clock_scale};
      else placement={true,viewport->Pos.x+safe->left+4*ticker_scale,
          viewport->Pos.y+safe->clock_top+23*clock_scale+2*ticker_scale};
    }
    auto* draw=ImGui::GetForegroundDrawList();
    // Active match only: align the visible stacked controls with the physical
    // cutout-safe clock margin, not the larger temporary swipe/gesture band.
    // Do not request gesture exclusions or change Android settings. Preserve
    // the standard full-size Pause and Guide tap targets, with a reachable
    // portion of Pause below the actual gesture-safe top. Only use this
    // compact stack when it fits; otherwise use the conservative shared boxes.
    if(in_match&&safe&&safe->clock_top_physical_known&&uno::android_ui::TouchControlsEnabled()&&
       viewport->WorkSize.x>=300&&viewport->WorkSize.y>=180){
      const auto first=uno::android_ui::GuideTouchBox(*viewport,0,placement);
      const auto second=uno::android_ui::GuideTouchBox(*viewport,1,placement);
      const float scale=first.scale;
      const float clock_scale=std::clamp(std::min(viewport->Size.x/960.f,viewport->Size.y/540.f),0.6f,4.0f)*kHudEnlargement;
      if(scale>0.f&&second.scale>0.f){
        // These floors derive from the existing validated shared box
        // (4.8-unit left margin, 2-unit touch top margin).
        const float safe_left=first.lo.x-4.8f*scale;
        const float gesture_top=first.lo.y-2.f*scale;
        const float x=std::min(first.lo.x,safe_left+2.f*clock_scale);
        const float y=viewport->Pos.y+safe->clock_top+2.f*clock_scale;
        const float width=first.hi.x-first.lo.x;
        const float minimum_accessible=15.f*scale;
        const float pause_height=40.f*scale;
        const ImVec2 pause_lo{x,y},pause_hi{x+width,y+pause_height};
        const ImVec2 guide_lo{x,pause_hi.y+4.f*scale},guide_hi{x+width,guide_lo.y+40.f*scale};
        if(y<=first.lo.y&&x>=safe_left&&pause_height>=40.f*scale&&
           pause_hi.y-std::max(y,gesture_top)>=minimum_accessible-.01f&&
           guide_hi.y<=second.hi.y&&guide_hi.x<=first.hi.x){
          const auto button=[&](ImVec2 a,ImVec2 b,const char* label){
            const bool hover=ImGui::IsMouseHoveringRect(a,b,false);
            draw->AddRectFilled(a,b,hover?IM_COL32(45,62,68,250):IM_COL32(22,32,37,229),8*scale);
            draw->AddRect(a,b,IM_COL32(231,215,154,255),8*scale);
            float font_size=15*scale;
            auto size=ImGui::GetFont()->CalcTextSizeA(font_size,FLT_MAX,0,label);
            const float text_width=b.x-a.x-16*scale;
            if(size.x>text_width){font_size*=text_width/size.x;size=ImGui::GetFont()->CalcTextSizeA(font_size,FLT_MAX,0,label);}
            guide_lang::AddText(*draw, ImGui::GetFont(),font_size,{a.x+(b.x-a.x-size.x)*.5f,a.y+(b.y-a.y-size.y)*.5f},
                IM_COL32(255,245,220,255),label);
            return hover&&ImGui::IsMouseClicked(ImGuiMouseButton_Left);
          };
          if(button(pause_lo,pause_hi,"Pause")){
            std::lock_guard lock(g_pointer_mutex);g_touch_pause_scene=scene;return true;
          }
          if(button(guide_lo,guide_hi,"RexLiveless Guide")){
            rexglue_guide::RequestOpenFromTouch(guide_row);return true;
          }
          return false;
        }
      }
    }
    if(uno::android_ui::DrawGuideTouchButton(draw,*viewport,"RexLiveless Guide",guide_row,placement)){
      rexglue_guide::RequestOpenFromTouch(guide_row);return true;
    }
    if(in_match){
      if(uno::android_ui::DrawGuideTouchButton(draw,*viewport,"Pause",0,placement)){
        std::lock_guard lock(g_pointer_mutex);g_touch_pause_scene=scene;return true;
      }
    }else if(uno::android_ui::DrawGuideTouchButton(draw,*viewport,"Game Settings",1,placement)){
      rexglue_guide::RequestSettingsFromTouch();return true;
    }
    return false;
  };
  // Signal only after the real stock main-menu scene is present on a focused
  // nonempty surface. This is not a timer or permission/session shortcut.
  uno::android_boot::ObserveVisibleHome(display_scene==kMainMenuVtable &&
      layout!=nullptr && ui_.IsFocused() && viewport && viewport->Size.x>0 && viewport->Size.y>0);
  // Coarse, match-only diagnostic windows: distinguish guest updates,
  // presented overlays, stalled intervals, process memory and OS thermal
  // state. No player identities, screen content, or network data.
  static perf::MatchWindow match_perf;
  static perf::DeviceSampleQueue<perf::DeviceState> device_samples(perf::ReadDeviceState);
  static uint64_t device_window_serial=0;
  // Publish every completed window immediately, then correlate the optional
  // asynchronous thermal/memory sample via the same local sequence number.
  if(const auto sampled=device_samples.Take()){
    const auto& result=sampled->sample;
    SDL_Log("UNO Android device window: rss_mib=%llu thermal_status=%d queue_ms=%.1f read_ms=%.1f",static_cast<unsigned long long>(result.state.resident_mib),result.state.thermal,result.queue_ms,result.read_ms);
    REXSYS_INFO("UNO Android device window: window={} sampled={} rss_mib={} thermal_status={} queue_ms={:.1f} read_ms={:.1f}",
      sampled->window,result.successful,result.state.resident_mib,result.state.thermal,result.queue_ms,result.read_ms);
  }

  static uint64_t last_focus_epoch=0;
  static uintptr_t last_runtime=0;
  const auto focus_epoch=g_android_perf_focus_epoch.load(std::memory_order_relaxed);
  const auto runtime=reinterpret_cast<uintptr_t>(REX_RUNTIME());
  if(focus_epoch!=last_focus_epoch||runtime!=last_runtime){
    match_perf.Reset();last_focus_epoch=focus_epoch;last_runtime=runtime;
  }
  if(const auto stats=match_perf.Observe(display_scene==kMatchVtable&&!paused&&!guide_open&&ui_.IsFocused(),
      perf::Clock::now(),guest_frame_count.load(std::memory_order_relaxed))){
    const auto window=++device_window_serial;
    const bool scheduled=device_samples.Submit(window);
    SDL_Log("UNO Android frame window: seconds=%.1f guest_fps=%.1f overlay_fps=%.1f max_ms=%.1f p95_upper_ms=%.1f intervals=%u >=50ms=%u >=100ms=%u", stats->seconds,stats->guest_fps,stats->overlay_fps,stats->max_ms,stats->p95_upper_ms,stats->intervals,stats->over50,stats->over100);
    REXSYS_INFO("UNO Android frame window: seconds={:.1f} guest_fps={:.1f} overlay_fps={:.1f} max_ms={:.1f} p95_upper_ms={:.1f} intervals={} >=50ms={} >=100ms={} window={} device_sample_queued={}",
      stats->seconds,stats->guest_fps,stats->overlay_fps,stats->max_ms,stats->p95_upper_ms,stats->intervals,stats->over50,stats->over100,window,scheduled);
  }
#endif
  uno::wii::runtime::BeforeNewFrame(io,ui_.IsFocused()&&(guide_open||layout!=nullptr));
  if(uno::wii::runtime::Enabled())uno::wii::runtime::BeforeRender();
  if(!guide_open)uno::steam015::Frame(io,recomp::steam_pad::Surface::native_menu,
      reinterpret_cast<uintptr_t>(REX_RUNTIME()),scene,display_scene,0,ui_.IsFocused(),scene!=0&&!popup&&!io.WantCaptureMouse);
  if ((uno::menu015::Text("uno_streamer_mode")=="true") &&
      (display_scene==kGameLobbyVtable || display_scene==kGameListVtable ||
       display_scene==kGameConnectVtable || display_scene==kQuickMatchVtable ||
       display_scene==kGameFilterVtable)) {
    // Mask the entire guest surface, not individual guessed metadata controls.
    // Background ImGui draw lists are still foreground of the guest image, and
    // allow the manually opened Guide to remain visible above this mask.
    auto* mask=ImGui::GetBackgroundDrawList();
    const ImVec2 end{viewport->Pos.x+viewport->Size.x,viewport->Pos.y+viewport->Size.y};
    mask->AddRectFilled(viewport->Pos,end,IM_COL32(17,21,37,255));
    auto* mask_font=guide_lang::Current()==0?ImGui::GetFont():rexglue_guide::ui::Semibold();
    const float mask_size=ImGui::GetFontSize();
    const auto mask_text=[&](const char* value){return mask_font->CalcTextSizeA(mask_size,FLT_MAX,0,value);};
    const auto translated_hidden=guide_lang::Trs("Streamer Mode: online lobby details hidden");
    const char* hidden=translated_hidden.c_str();
    const auto size=mask_text(hidden);
    guide_lang::AddText(*mask, mask_font,mask_size,{viewport->Pos.x+(viewport->Size.x-size.x)*0.5f,
                   viewport->Pos.y+(viewport->Size.y-size.y)*0.5f},IM_COL32_WHITE,hidden);
    const auto translated_hint=guide_lang::Trs("To browse or edit the lobby, turn off Streamer Mode in Game Settings.");
    const char* hint=translated_hint.c_str();
    const auto hint_size=mask_text(hint);
    guide_lang::AddText(*mask, mask_font,mask_size,{viewport->Pos.x+(viewport->Size.x-hint_size.x)*0.5f,
                   viewport->Pos.y+viewport->Size.y*0.54f},IM_COL32(177,195,214,255),hint);
#if defined(UNO_ANDROID_PORT)
    // The privacy mask stays in place; these two public controls let a player
    // reach Game Settings to turn Streamer Mode off without exposing the lobby.
    if(draw_android_touch_controls(nullptr))return;
#endif
    if (!guide_open && scene) {
      std::lock_guard lock(g_native_prompt_mutex);
      const bool same=g_native_prompts.scene==uint32_t(scene) &&
                      g_native_prompts.vtable==display_scene;
      const auto button=[&](size_t idx,const char* title,float side) {
        if (!same || idx>=g_native_prompts.handles.size() || !g_native_prompts.handles[idx] ||
            !g_native_prompts.positions[idx]) return;
        const auto translated_button=guide_lang::Trs(title);
        const ImVec2 size=mask_text(translated_button.c_str());
        const ImVec2 center{viewport->Pos.x+viewport->Size.x*side,
                            viewport->Pos.y+viewport->Size.y*0.65f};
        const ImVec2 lo{center.x-0.5f*size.x-22,center.y-0.5f*size.y-9};
        const ImVec2 hi{center.x+0.5f*size.x+22,center.y+0.5f*size.y+9};
        const bool hot=ImGui::IsMousePosValid() && !io.WantCaptureMouse &&
          io.MousePos.x>=lo.x && io.MousePos.x<=hi.x && io.MousePos.y>=lo.y && io.MousePos.y<=hi.y;
        mask->AddRectFilled(lo,hi,hot?IM_COL32(53,103,147,255):IM_COL32(40,66,95,255),8);
        guide_lang::AddText(*mask, mask_font,mask_size,{center.x-size.x*0.5f,center.y-size.y*0.5f},IM_COL32_WHITE,translated_button.c_str());
        if(hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
#if defined(UNO_ANDROID_PORT)
          if (io.MouseSource != ImGuiMouseSource_TouchScreen || uno::android_ui::TouchControlsEnabled()) {
            // Existing native-prompt lock already owns the tap queue.
            g_native_pointer_tap={scene,idx};
          }
#else
          g_native_pointer_tap={scene,idx};
#endif
        }
      };
      button(1,"Back",display_scene==kGameLobbyVtable?0.4f:0.5f);
      if (display_scene==kGameLobbyVtable) button(5,"Start Match",0.6f);
    }
    return;  // Never queue clicks for invisible guest widgets.
  }

  PublishHandLight(scene, display_scene, guide_open,ui_.IsFocused());
  if (layout == &kMainMenuLayout && !guide_open) {
    static std::chrono::steady_clock::time_point next_check;
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_check) {
      RecordProgressionVisit();
      rexglue_guide::sessions::ResumeCrossGameInvite();
      next_check = now + std::chrono::seconds(1);
    }
  }
  const auto notice = guide_open ? ProgressionNotice{} : CurrentProgressionNotice();
  const auto hud_safe = GetHudSafeArea(*viewport,ui_);
  const auto hud_viewport=GetHudSafeViewport(*viewport,hud_safe);
  DrawPrompts(*viewport, scene, scene ? static_cast<uint32_t>(scene >> 32) : display_scene,
              rexglue_guide::TitlePromptInput(), prompt_textures_);
    uno::SyncCardShapes();
  // The in-match Stats screen has no portrait frame; only the main menu one does.
  static bool stats_in_match = false;
  if (display_scene == kMatchVtable || display_scene == kPauseMenuVtable) stats_in_match = true;
  else if (display_scene == kMainMenuVtable) stats_in_match = false;
  if (!guide_open && !stats_in_match && display_scene == kPlayerStatsVtable) DrawStatsGamerpic(*viewport, prompt_textures_);
  if (!guide_open && display_scene == kPlayerSettingsVtable) DrawPlayerSettingsGamerpic(*viewport, prompt_textures_);
#if defined(UNO_ANDROID_PORT)
  if (touch_scene!=TouchScene::hidden) {
    const bool main_menu=display_scene==kMainMenuVtable;
#else
  if (layout || display_scene == kMatchVtable || paused) {
    const bool main_menu = layout == &kMainMenuLayout;
#endif
    DrawClock(*viewport, main_menu && !guide_open, true, hud_safe);
    if(display_scene==kMatchVtable&&!guide_open){DrawCardCounter(*viewport,scene);}
  }
  if (display_scene == kGameLobbyVtable) {
    const auto local = CurrentProgressionAppearance();
    if (!guide_open) DrawLobbyCosmetics(*viewport, prompt_textures_, local);
  }
  if (g_offline_wheel.valid && (display_scene != kMatchVtable || guide_open || paused)) {
    TraceGamerpic("table overlay off: screen=" + std::to_string(display_scene) +
                  " guide=" + std::to_string(guide_open) + " paused=" + std::to_string(paused));
  }
  if (display_scene == kMatchVtable && !guide_open) {
    if (DrawMatchProgression(*viewport, scene, prompt_textures_)) return;
  }
  else rexglue_guide::net::ClearUnoAvatar();
  // Command cards and the pause menu cover the table, and the table overlay
  // stops while they're up. Show the wheel through them, as the other seats are.
  if ((paused || display_scene == kCommandCardsVtable) && !guide_open && g_offline_wheel.valid) {
    static const std::vector<uint8_t> wheel_file=[]{
      const char* root=std::getenv("UNO_GAME_ROOT");
      if(!root) return std::vector<uint8_t>{};
      std::ifstream in(std::string(root)+"/Uno.png",std::ios::binary);
      return std::vector<uint8_t>(std::istreambuf_iterator<char>(in),{});
    }();
    auto& back = *ImGui::GetBackgroundDrawList();
    const auto dim = [](ImU32 color) { return (color & ~IM_COL32_A_MASK) | (90u << IM_COL32_A_SHIFT); };
    const auto& w = g_offline_wheel;
    back.AddRectFilledMultiColor(w.lo, w.hi, dim(w.light), dim(w.light), dim(w.dark), dim(w.dark));
    if (const auto wheel = prompt_textures_.Picture("uno-default-wheel", wheel_file))
      back.AddImage(wheel, w.lo, w.hi, {0,0}, {1,1}, IM_COL32(255,255,255,90));
  } else if (display_scene != kMatchVtable && !guide_open) {
    g_offline_wheel.valid = false;
  }
  if (paused || (layout != &kMainMenuLayout && !notice.text.empty())) {
    const float event_scale = std::clamp(
#if defined(UNO_ANDROID_PORT)
        std::min(viewport->Size.x/960.f,viewport->Size.y/540.f),
#else
        viewport->Size.y / 540.0f,
#endif
        0.6f,4.0f)*kHudEnlargement;
    const float inset = 16.0f * event_scale;
    DrawChallengeStack(hud_viewport, {hud_viewport.WorkPos.x + hud_viewport.WorkSize.x - inset,
                                   hud_viewport.WorkPos.y + hud_viewport.WorkSize.y - inset},
                       std::min(136.0f * event_scale, hud_viewport.WorkSize.x * 0.145f * kHudEnlargement),
                       event_scale, paused, notice);
  }
#if defined(UNO_ANDROID_PORT)
  if(draw_android_touch_controls(&hud_safe))return;
#endif
#if defined(UNO_ANDROID_PORT)
  // Touch is activated on release (never on a press which becomes a swipe).
  // Keep its scene, exact visible native handle and original coordinates.
  // This also leaves every non-summary glyph and non-touch route unchanged.
  struct SummaryTouchGesture {uint64_t scene=0;uint32_t handle=0;ImVec2 start{};};
  static SummaryTouchGesture summary_touch;
  const bool summary_screen=scene&&IsSummaryScene(display_scene)&&uint32_t(scene>>32)==display_scene;
  const bool touch_owns=summary_screen&&io.MouseSource==ImGuiMouseSource_TouchScreen;
  if(summary_touch.scene && (!touch_owns||summary_touch.scene!=scene||guide_open||popup||!ui_.IsFocused()))
    summary_touch={};
  if(touch_owns) {
    const float scale=std::min(viewport->Size.x/960.f,viewport->Size.y/540.f);
    const bool eligible=scale>0&&!guide_open&&!popup&&!io.WantCaptureMouse&&ui_.IsFocused()&&
      ImGui::IsMousePosValid()&&uno::android_ui::TouchControlsEnabled()&&
      !rexglue_guide::AchievementToastOwnsPointer(io.MousePos.x,io.MousePos.y);
    const float x=eligible?(io.MousePos.x-viewport->Pos.x-(viewport->Size.x-960.f*scale)/2)/scale:-1000;
    const float y=eligible?(io.MousePos.y-viewport->Pos.y-(viewport->Size.y-540.f*scale)/2)/scale:-1000;
    std::lock_guard lock(g_native_prompt_mutex);
    uint32_t hit=0;
    size_t slot=0;
    if(eligible&&g_native_prompts.scene==uint32_t(scene)&&g_native_prompts.vtable==display_scene)
      for(size_t i=0;i<g_native_prompts.positions.size()&&i<g_native_prompts.handles.size();++i) {
        const auto& pos=g_native_prompts.positions[i];
        if(pos&&x>=pos->x-15&&x<=pos->x+130&&std::abs(y-pos->y)<=18){hit=g_native_prompts.handles[i];slot=i;break;}
      }
    const bool down=ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool up=ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    if(down)summary_touch={scene,hit,{x,y}};
    if(summary_touch.scene&&(!hit||hit!=summary_touch.handle||
       std::abs(x-summary_touch.start.x)>12||std::abs(y-summary_touch.start.y)>12))summary_touch={};
    if(up) {
      if(summary_touch.scene&&hit)
        g_native_pointer_tap={scene,slot,false,hit};
      summary_touch={};
    }
    // Reserve only the Continue gesture. Other visible game summary native
    // glyphs remain on their original path below; other RoundSummary taps
    // cannot enter a roster callback.
    if(hit||summary_touch.scene)return;
  }
#endif
  if (!scene) return;

  const float menu_scale = std::min(viewport->Size.x / 960.0f, viewport->Size.y / 540.0f);
  const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  // MainMenuDialog draws before the Guide. Reserve the exact rectangle of
  // the visible toast before queuing a native click, including a touch that
  // arrives without a preceding hover. The Guide consumes the press itself.
  if (rexglue_guide::AchievementToastOwnsPointer(io.MousePos.x,io.MousePos.y)) return;
  const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
#if defined(UNO_ANDROID_PORT)
  SDL_SetNumberProperty(SDL_GetGlobalProperties(), "uno.android.list_scroll_until.ms",
      display_scene == kLeaderboardsVtable && !guide_open ? static_cast<Sint64>(SDL_GetTicks() + 500) : 0);
  SDL_SetNumberProperty(SDL_GetGlobalProperties(), "uno.android.slider_drag_until.ms",
      display_scene == kHelpOptionsVtable && !guide_open ? static_cast<Sint64>(SDL_GetTicks() + 500) : 0);
#endif
  if (display_scene != kHelpOptionsVtable || guide_open) {
    volume_mouse_owned_.store(false,std::memory_order_relaxed);
    CancelVolumeSliderPointer();
  }
  bool volume_suppressed=volume_mouse_suppressed_.exchange(false,std::memory_order_relaxed);
  const bool volume_owned=volume_mouse_owned_.load(std::memory_order_relaxed);
  if(display_scene==kHelpOptionsVtable&&!guide_open&&menu_scale>0&&ImGui::IsMousePosValid()&&
     (volume_owned||(!io.WantCaptureMouse&&!popup))){
    const float x=(io.MousePos.x-viewport->Pos.x-(viewport->Size.x-960*menu_scale)*.5f)/menu_scale;
    const float y=(io.MousePos.y-viewport->Pos.y-(viewport->Size.y-540*menu_scale)*.5f)/menu_scale;
    const bool down=ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if(down&&HandleVolumeSliderPointer(scene,x,y,clicked&&!volume_owned,true)){
      volume_mouse_owned_.store(true,std::memory_order_relaxed);volume_suppressed=true;
    }else if(volume_owned&&!down){
      ReleaseVolumeSliderPointer();
      volume_mouse_owned_.store(false,std::memory_order_relaxed);volume_suppressed=true;
    }
  }
  if (volume_suppressed || volume_mouse_owned_.load(std::memory_order_relaxed)) return;
  if (display_scene == kGameModeVtable && !guide_open && menu_scale > 0) {
    const bool pointer = !io.WantCaptureMouse && ImGui::IsMousePosValid()
#if defined(UNO_ANDROID_PORT)
        && (uno::android_ui::TouchControlsEnabled() || io.MouseSource != ImGuiMouseSource_TouchScreen)
#endif
        ;
    const float x = pointer ? (io.MousePos.x - viewport->Pos.x - (viewport->Size.x - 960 * menu_scale) / 2) / menu_scale : -1000;
    const float y = pointer ? (io.MousePos.y - viewport->Pos.y - (viewport->Size.y - 540 * menu_scale) / 2) / menu_scale : -1000;
    if (HandlePrivateSeatsPointer(scene, x, y, pointer && clicked, pointer && ImGui::IsMouseDown(ImGuiMouseButton_Left))) return;
  }

#if !defined(UNO_ANDROID_PORT)
  {
    // The wheel steps through a menu and right click is Back, as controller presses. Never on the match table;
    // the leaderboards scroll their own rows below.
    static float wheel_travel = 0;
    static uint64_t wheel_scene = 0;
    if (wheel_scene != uint64_t(scene)) { wheel_scene = scene; wheel_travel = 0; }
    const bool menu = !rexglue_guide::IsOpen() && !io.WantCaptureMouse && display_scene != kMatchVtable &&
                      (LayoutFor(display_scene) || DesktopMenuGlyphs(display_scene) || DesktopEscapeBack(display_scene));
    uint16_t pad_key = 0;
    if (menu && io.MouseWheel != 0 && display_scene != kLeaderboardsVtable) {
      wheel_travel += io.MouseWheel;
      if (std::abs(wheel_travel) >= 1) {
        pad_key = wheel_travel > 0 ? 0x5810 : 0x5811;  // D-pad up, down
        wheel_travel = 0;
      }
    }
    if (menu && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) pad_key = 0x5801;  // B
    // J changes seat in the lobby, as the right shoulder does.
    if (menu && display_scene == kGameLobbyVtable && ImGui::IsKeyPressed(ImGuiKey_J, false))
      pad_key = 0x5804;
    if (pad_key) {
      uno::native015::Memory memory(REX_RUNTIME());
      if (memory.Readable(kActiveMenuUser, 4)) {
        const uint32_t user = rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(kActiveMenuUser)) & 0xff;
        std::lock_guard lock(g_native_prompt_mutex);
        if (!g_prompt_keys.scene)
          g_prompt_keys = {scene, user < 4 ? user : 0u, {pad_key}, 0, false,
                           std::chrono::steady_clock::now() + std::chrono::milliseconds(600)};
      }
    }
  }
#endif
  if ((clicked || moved || (display_scene == kLeaderboardsVtable && io.MouseWheel != 0)) &&
      menu_scale > 0 && !rexglue_guide::IsOpen() && !io.WantCaptureMouse &&
      ImGui::IsMousePosValid()) {
    const float x = (io.MousePos.x - viewport->Pos.x -
                     (viewport->Size.x - 960 * menu_scale) / 2) / menu_scale;
    const float y = (io.MousePos.y - viewport->Pos.y -
                     (viewport->Size.y - 540 * menu_scale) / 2) / menu_scale;
    if (clicked && (display_scene == kGameRulesVtable || display_scene == kGameFilterVtable) &&
        QueueRuleArrow(scene, x, y, false)) return;
    if (clicked) {
      std::vector<uint16_t> keys;
      if (display_scene == kLeaderboardsVtable && y >= 78 && y <= 140) {
        // Tabs left to right, with the board each one reads.
        constexpr std::array<uint32_t, 4> kViews{1, 5, 4, 0xFFFF0000u};
        constexpr std::array<float, 5> kEdges{255, 381, 512, 643, 775};
        const uint32_t view = UnoBoardView();
        for (int tab = 0; tab < 4; ++tab) {
          if (x < kEdges[tab] || x >= kEdges[tab + 1]) continue;
          for (int open = 0; open < 4; ++open) {
            if (kViews[open] != view) continue;
            const int right = (tab - open + 4) % 4;
            if (right == 3) keys = {0x5812};
            else keys.assign(right, 0x5813);
          }
        }
      }
      if (!keys.empty()) {
        uno::native015::Memory memory(REX_RUNTIME());
        if (memory.Readable(kActiveMenuUser, 4)) {
          const uint32_t user = rex::memory::load_and_swap<uint32_t>(memory.TranslateVirtual(kActiveMenuUser)) & 0xff;
          std::lock_guard lock(g_native_prompt_mutex);
          if (!g_prompt_keys.scene)
            g_prompt_keys = {scene, user < 4 ? user : 0u, std::move(keys), 0, false,
                             std::chrono::steady_clock::now() + std::chrono::milliseconds(900)};
        }
        return;
      }
    }
    if (display_scene == kLeaderboardsVtable) {
      if(clicked && io.MouseSource==ImGuiMouseSource_TouchScreen && QueueAndroidLeaderboardTab(scene,x,y)) return;
      QueueLeaderboardPointerScroll(scene, x, y, io.MouseWheel);
      if (clicked && QueueLeaderboardPointerRow(scene, x, y)) return;
    }
    if (clicked && (DesktopMenuGlyphs(display_scene) || DesktopEscapeBack(display_scene))) {
      std::lock_guard lock(g_native_prompt_mutex);
      if (g_native_prompts.scene == uint32_t(scene) && g_native_prompts.vtable == display_scene) {
        std::optional<size_t> hit;
        float nearest = 400;
        for (size_t i = 0; i < g_native_prompts.positions.size(); ++i) {
#if defined(UNO_ANDROID_PORT)
          if (i==0&&IsSummaryScene(display_scene)&&io.MouseSource==ImGuiMouseSource_TouchScreen) continue;
#endif
          if (!DesktopMenuGlyphs(display_scene) && i != 1) continue;
          if (display_scene == kPlayerStatsVtable && i == 0) continue;
          const auto& pos = g_native_prompts.positions[i];
          if (!pos || x < pos->x - 15 || x > pos->x + (display_scene == kHowToPlayVtable && i >= 4 ? 112 : 130) ||
              std::abs(y - pos->y) > 18) continue;
          const float distance = std::abs(x - pos->x) + 3 * std::abs(y - pos->y);
          if (distance < nearest) { nearest = distance; hit = i; }
        }
        if (hit) {
          g_native_pointer_tap = {scene, *hit, *hit == 1 && DesktopEscapeBack(display_scene)};
          return;
        }
      }
    }
    if (clicked && PulsesPrompts(display_scene) && QueueListRow(scene, x, y)) return;
    if (!layout) {
      std::lock_guard lock(g_pointer_mutex);
      if (clicked || !g_match_pointer.pressed) {
        constexpr float kStageScale = 1280.0f / 960.0f;
        g_match_pointer = {scene, x * kStageScale, y * kStageScale, clicked};
      }
      return;
    }
    if (layout == &kPlayerMatchLayout) {
      std::optional<size_t> row;
      {
        std::lock_guard lock(g_player_match_pointer_mutex);
        row = FindPlayerMatchRow(g_player_match_pointer.scene == scene
            ? g_player_match_pointer.rows : kPlayerMatchRows, x, y, clicked);
      }
      if (row) {
        std::lock_guard lock(g_pointer_mutex);
        if (clicked || !g_menu_pointer.pressed) g_menu_pointer = {scene, *row, clicked};
      }
      return;
    }
    for (size_t row = 0; row < layout->rows.size(); ++row) {
      const auto& bounds = layout->rows[row];
      if ((clicked || bounds.focusable) &&
          x >= bounds.left && x < bounds.right && y >= bounds.top && y < bounds.bottom) {
        std::lock_guard lock(g_pointer_mutex);
        if (clicked || !g_menu_pointer.pressed) {
          g_menu_pointer = {scene, row, clicked};
        }
        break;
      }
    }
  }

  if (layout != &kMainMenuLayout) return;
  const float base_scale = std::clamp(std::min(io.DisplaySize.y / 1080.0f,
                                               io.DisplaySize.x / 1920.0f), 0.6f, 3.0f);
#if defined(UNO_ANDROID_PORT)
  const float scale = std::min(base_scale * kHudEnlargement, hud_viewport.WorkSize.x * .42f / (426.f + 24.f));
#else
  // ImGui's display size can stay at the internal rendering extent while
  // the actual window shrinks. Keep the information panel in the rightmost
  // 42% of the viewport (including its existing right inset) instead of
  // covering native menu rows at small window sizes.
  const float scale = std::min(base_scale, viewport->WorkSize.x * 0.42f / (426.0f + 24.0f)) * HudWindowScale();
#endif
  auto menu_hud_viewport=hud_viewport;
#if defined(UNO_ANDROID_PORT)
  const float bottom=std::min(viewport->WorkPos.y+viewport->WorkSize.y,
      viewport->Pos.y+viewport->Size.y-hud_safe.menu_panel_bottom);
  menu_hud_viewport.WorkSize.y=std::max(0.f,bottom-menu_hud_viewport.WorkPos.y);
  const float margin = 4.0f * scale;
#else
  const float margin = 24.0f * scale;
#endif
  const float pad = 13.0f * scale;
  const float width = std::min(426.0f * scale, menu_hud_viewport.WorkSize.x - 2 * margin);
  if (width < 2 * pad) return;

  const auto now = std::time(nullptr);
  if (message_.empty() || now != last_clock_read_) {
    last_clock_read_ = now;
    message_ = kWelcome;
    if (IsHolidaySeason(now)) message_ += " Happy Holidays!";

    const auto activity = rexglue_guide::GetOnlineActivity();
    match_count_ = "Active Matches: ";
    match_count_ += activity.matches ? std::to_string(*activity.matches)
                                    : activity.signed_in ? "Unavailable" : "Not Signed In";
  }

  auto* regular = rexglue_guide::ui::Regular();
  auto* semibold = rexglue_guide::ui::Semibold();
  // Keep the original Android phone/TV sizing. Enlarge only the text
  // inside the desktop information panel; seasonal/weekend and ticker
  // geometry keep their independent UNO layout.
#if defined(UNO_ANDROID_PORT)
  constexpr float kInformationTextScale = 1.0f;
#else
  constexpr float kInformationTextScale = 1.20f;
#endif
  const float size = 18.0f * scale * 0.80f * kInformationTextScale;
  const float wrap = width - 2 * pad;
  const auto height = [&](ImFont* font, const char* line) {
    return font->CalcTextSizeA(size, FLT_MAX, wrap, line).y;
  };
  struct MenuText {
    const char* text;
    ImFont* font;
    ImU32 color;
    bool divider = false;
  };
  std::vector<MenuText> lines;
  const auto matches = guide_lang::Trs(match_count_);
  if (HudShown("uno_show_active_matches")) lines.push_back({matches.c_str(), semibold, kPanelGold});
  if (HudShown("uno_show_welcome")) lines.push_back({message_.c_str(), regular, kPanelCream});
  if (HudShown("uno_show_credits")) {
    lines.push_back({kCreator, semibold, kPanelGold, !lines.empty()});
    lines.push_back({kThanks, regular, kPanelMuted});
  }
  const float gap = 7.0f * scale;
  float panel_height = lines.empty() ? 0 : 2 * pad + gap * (lines.size() - 1);
  for (const auto& line : lines) panel_height += height(line.font, line.text);
  const ImVec2 end{menu_hud_viewport.WorkPos.x + menu_hud_viewport.WorkSize.x - margin,
                   menu_hud_viewport.WorkPos.y + menu_hud_viewport.WorkSize.y - margin};
  const ImVec2 start{end.x - width, end.y - panel_height};
  if (start.y < menu_hud_viewport.WorkPos.y) return;

  const float event_scale = std::clamp(
#if defined(UNO_ANDROID_PORT)
        std::min(viewport->Size.x/960.f,viewport->Size.y/540.f),
#else
        viewport->Size.y / 540.0f,
#endif
        0.6f,4.0f)*kHudEnlargement;
  DrawChallengeStack(menu_hud_viewport, {end.x, start.y - gap},
                     std::min(136.0f * event_scale, menu_hud_viewport.WorkSize.x * 0.145f * kHudEnlargement),
                     event_scale, true, notice, true);
  auto* draw = ImGui::GetBackgroundDrawList();
  if (lines.empty()) return;
  DrawUnoPanel(*draw, start, end, 9 * scale);
  const float x = start.x + pad;
  float y = start.y + pad;
  for (size_t i = 0; i < lines.size(); ++i) {
    const auto& line = lines[i];
    if (line.divider) {
      draw->AddLine({x, y - gap / 2}, {end.x - pad, y - gap / 2}, IM_COL32(167, 112, 65, 130));
    }
    guide_lang::AddText(*draw, line.font, size, {x, y}, line.color, line.text, nullptr, wrap);
    y += height(line.font, line.text) + gap;
  }
}

}  // namespace uno


// Stock expiry sends a turn-timeout event but does not pass the turn. Both
// sides process it through the native advance routine in the new rules cohort.
namespace {
constexpr uint32_t kUnoGameModelVtable = 0x92061C78;
constexpr uint32_t kUnoAdvanceTurn = 0x920B0D48;

template <class T>
std::optional<T> ReadUnoTurnWord(uno::native015::Memory& memory, uint32_t address) {
  if (!address || address > UINT32_MAX - sizeof(T) || address % alignof(T)) return {};
  if (!memory.Readable(address,sizeof(T))) return {};
  return rex::memory::load_and_swap<T>(memory.TranslateVirtual(address));
}

struct UnoTimedTurn {
  uint32_t model = 0, active = 0;
};
std::optional<UnoTimedTurn> ObserveUnoTimedTurn(uno::native015::Memory& memory, uint32_t model) {
  const auto read = [&](uint32_t address) {
    return ReadUnoTurnWord<uint32_t>(memory, address).value_or(UINT32_MAX);
  };
  if (!model || model > UINT32_MAX - 1720 || read(model) != kUnoGameModelVtable ||
      read(model + 8) != 2) return {};  // Ordinary play only, not a pending penalty/wild.
  const auto seats = read(model + 60);
  const auto seat = read(model + 64);
  if (seats < 2 || seats > 4 || seat >= seats) return {};
  // Native AdvanceTurn indexes both the seat-state and per-seat flag vectors.
  for (auto offset : {96u, 128u}) {
    const auto first = read(model + offset);
    const auto last = read(model + offset + 4);
    if (!first || last < first || last - first != seats * 4 ||
        !ReadUnoTurnWord<uint32_t>(memory, first) ||
        !ReadUnoTurnWord<uint32_t>(memory, last - 4)) return {};
  }
  unsigned other_eligible = 0;
  const auto statuses = read(model + 96);
  for (uint32_t i = 0; i < seats; ++i) {
    const auto status = read(statuses + 4 * i);
    if (status > 2) return {};
    if (i != seat && status != 1) ++other_eligible;
  }
  if (!other_eligible) return {};
  return UnoTimedTurn{model, seat};
}

void PassUnoExpiredTurn(uno::native015::Runtime& kernel, UnoTimedTurn expected) {
  auto* thread = uno::native015::ThreadState::Get();
  uno::native015::Dispatcher dispatcher_storage(kernel); auto* dispatcher = &dispatcher_storage;
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  if (!thread || !dispatcher->GetFunction(kUnoAdvanceTurn)) return;
  const auto live = ObserveUnoTimedTurn(*memory, expected.model);
  if (!live || live->active != expected.active) return;
  // The native routine advances according to direction/eligible seats,
  // records the outgoing turn, and fires the game's turn-change callback.
  // Native card/pass handlers clear the timeout and action flags before
  // advancing. Do not leave the previous seat flagged when the next begins.
  for (uint32_t address : {expected.model + 1708, expected.model + 1709}) {
    if (memory->Writable(address,1)) rex::memory::store_and_swap<uint8_t>(memory->TranslateVirtual(address), 0);
  }
  uint64_t args[] = {expected.model, 0, 0};
  dispatcher->ExecuteTrap(thread, kUnoAdvanceTurn, args, 3);
}
}

REX_HOOK_RAW(sub_920BC910) {
  auto* kernel = REX_RUNTIME();
  const uint32_t input = ctx.r3.u32;
  UnoTimedTurn expired;
  if (kernel && input == REX_LOAD_U32(uno::kMatchBoard) && input &&
      REX_LOAD_U32(input + 2256) == 1) {
    const auto mode = REX_LOAD_U32(input + 1588);
    if (mode && REX_LOAD_U32(mode + 4)) {
      const auto model = REX_LOAD_U32(mode);
      uno::native015::Memory observed(kernel);
      const auto turn = ObserveUnoTimedTurn(observed, model);
      if (turn && turn->active == REX_LOAD_U32(input + 4)) expired = *turn;
    }
  }
  __imp__sub_920BC910(ctx, base);
  if (expired.model && REX_LOAD_U32(uno::kMatchBoard) == input &&
      REX_LOAD_U32(input + 2256) == 2) PassUnoExpiredTurn(*kernel, expired);
}

// The game's "turn timed out" command: it is replicated, so every machine runs it
// once for the same seat and passes the turn there. (The timed-out player's own
// machine has already passed in sub_920BC910, so the seat no longer matches.)
REX_HOOK_RAW(sub_920B9970) {
  auto* kernel = REX_RUNTIME();
  const uint32_t command = ctx.r3.u32, model = ctx.r4.u32;
  uint32_t seat = UINT32_MAX;
  std::optional<UnoTimedTurn> turn;
  if (kernel && command && model) {
    uno::native015::Memory memory(kernel);
    seat = REX_LOAD_U32(command + 4);
    turn = ObserveUnoTimedTurn(memory, model);
  }
  __imp__sub_920B9970(ctx, base);
  const bool pass = turn && turn->active == seat;
  REXSYS_INFO("UNO turn timeout: seat {} active {} {}", seat,
              turn ? static_cast<int>(turn->active) : -1, pass ? "passed" : "not passed");
  if (pass) PassUnoExpiredTurn(*kernel, *turn);
}

// These two native lookups decide whether to request the host's deck. An
// unrelated locally mounted pack can otherwise shadow the host's theme ID.
REX_HOOK_RAW(sub_9208DCF8) {
  constexpr uint32_t kJoinDeckLookup = 0x9209FB74;
  constexpr uint32_t kPeerDeckLookup = 0x920815E8;
  if ((ctx.lr == kJoinDeckLookup || ctx.lr == kPeerDeckLookup) &&
      rexglue_guide::sessions::UnoLocalDeckConflictsWithHost(ctx.r4.u64)) {
    ctx.r3.u64 = 0;
    return;
  }
  return __imp__sub_9208DCF8(ctx, base);
}

// Video Chat Off reports an unavailable camera without querying host devices.
// When enabled, the saved in-game opt-in still controls opening the device.
extern "C" REX_FUNC(__imp__XUsbcamGetState) {
  if (uno::menu015::Text("uno_video_chat") != "true") {
    ctx.r3.u64 = 0;
    return;
  }
  ctx.r3.u64 = uno::camera015::IsUsbCamHostDeviceAvailable() ? 2 : 0;
}
static bool UnoCanSendVideo() {
  bool capture_allowed;
  {
    std::lock_guard lock(uno::g_camera_preference_mutex);
    capture_allowed = uno::g_video_capture_allowed;
  }
  return capture_allowed && uno::menu015::CaptureDriverAvailable();
}

REX_HOOK_RAW(sub_92174498) {
  // The session polls this call site for the local player's video tile.
  // Player Settings still needs the physical device query for its controls.
  if (ctx.lr == 0x920F7408 &&
      (uno::menu015::Text("uno_video_chat") != "true" || !UnoCanSendVideo())) {
    ctx.r3.u64 = 0;
    return;
  }
  return __imp__sub_92174498(ctx, base);
}

// TU5 bit 0 receives video and bit 1 sends it. The local webcam preference
// and physical device must never disable the independently configured receiver.
static uint8_t UnoSessionVideoMode(uint8_t mode, bool video_enabled) {
  if (!video_enabled) return 0;
  if (mode > 3) return mode;
  const uint8_t receive = (uno::menu015::Text("uno_hide_remote_video")=="true") ? 0 : 1;
  const uint8_t send = (mode & 2) && UnoCanSendVideo() ? 2 : 0;
  return receive | send;
}

REX_HOOK_RAW(sub_920F72E0) {
  const bool video_enabled = uno::menu015::Text("uno_video_chat") == "true";
  if (!video_enabled || ctx.r4.u32 <= 3) {
    ctx.r4.u64 = UnoSessionVideoMode(ctx.r4.u32, video_enabled);
  }
  return __imp__sub_920F72E0(ctx, base);
}

// The session can write a default directly before calling the setter. Apply
// the same rules when it negotiates the actual stream with an individual peer.
REX_HOOK_RAW(sub_920FA210) {
  constexpr uint32_t kLocalVideoMode = 19002;
  const bool video_enabled = uno::menu015::Text("uno_video_chat") == "true";
  const uint32_t mode_address = ctx.r3.u32 + kLocalVideoMode;
  const auto negotiated = UnoSessionVideoMode(REX_LOAD_U8(mode_address), video_enabled);
  REX_STORE_U8(mode_address, negotiated);
  if (!negotiated || !ctx.r4.u32) {
    return __imp__sub_920FA210(ctx, base);
  }

  const auto negotiate = [&] {
    // TU5 also checks the physical-camera flag when receiving. Enable that
    // check only for this negotiation; leave the advertised camera flag alone
    // so the native lobby and match can still select the gamerpic.
    const auto local_camera_address = mode_address - 1;
    const auto local_camera = REX_LOAD_U8(local_camera_address);
    if ((negotiated & 1) && !local_camera) REX_STORE_U8(local_camera_address, 1);
    __imp__sub_920FA210(ctx, base);
    if ((negotiated & 1) && !local_camera) REX_STORE_U8(local_camera_address, local_camera);
  };

  constexpr uint32_t kPeerAddress = 392;
  constexpr uint32_t kPeerVideoMode = 434;
  const uint32_t original_peer = ctx.r4.u32;
  uno::native015::Memory memory_storage(REX_RUNTIME()); auto* memory = memory_storage.Valid() ? &memory_storage : nullptr;
  if(!memory || !memory->Readable(original_peer,kPeerVideoMode+1)) return;
  const auto* peer_info = memory->TranslateVirtual(original_peer);
  rexglue_guide::net::XnAddr address;
  address.Read(peer_info + kPeerAddress);
  const auto xuid = address.Xuid();
  const uint8_t peer_mode = peer_info[kPeerVideoMode];
  uint8_t filtered_mode = peer_mode;
  if (uno::menu015::Text("uno_video_friends_only") == "true") {
    const auto profile = rexglue_guide::live::Snapshot();
    const bool is_friend = xuid && profile.signed_in &&
        std::any_of(profile.friends.begin(), profile.friends.end(), [&](const auto& person) {
          return person.profile.xuid == xuid;
        });
    if (!is_friend) filtered_mode = 0;
  }
  // Clear the peer's send bit so UNO won't open an incoming stream.
  // Preserve the peer's receive bit and leave the local camera mode alone.
  if (filtered_mode <= 3 && rexglue_guide::net::UnoVideoHidden(xuid)) {
    filtered_mode &= ~uint8_t{2};
  }
  if (filtered_mode == peer_mode) return negotiate();

  // The guest reads this peer record synchronously during negotiation.
  const auto peer_copy = memory->SystemHeapAlloc(kPeerVideoMode + 1);
  if (!peer_copy) return;
  auto* copy = memory->TranslateVirtual(peer_copy);
  std::memcpy(copy, peer_info, kPeerVideoMode + 1);
  copy[kPeerVideoMode] = filtered_mode;
  ctx.r4.u64 = peer_copy;
  negotiate();
  memory->SystemHeapFree(peer_copy);
}

// The TU5 capture worker only consumes reads that return IO_PENDING. The
// runtime fills the frame synchronously and the XDK wrapper releases its
// request context before we publish the completed event to the worker.
REX_HOOK_RAW(sub_92174980) {
  constexpr uint32_t kCaptureReadReturn = 0x9217A038;
  constexpr uint32_t kCapturePitch = 160 * 2;
  constexpr uint32_t kCaptureBytes = kCapturePitch * 120;
  constexpr uint32_t kIoPending = 997;

  if (ctx.lr != kCaptureReadReturn || !ctx.r4.u32 || !ctx.r5.u32 ||
      REX_LOAD_U32(ctx.r4.u32) != kCapturePitch) {
    return __imp__sub_92174980(ctx, base);
  }

  const auto overlapped = ctx.r5.u32;
  auto* rt=REX_RUNTIME();
  if(!rt)return __imp__sub_92174980(ctx,base);
  rex::kernel::Pinned<rex::kernel::IGuestEvent> event(rt->GetObjectTable().Get(REX_LOAD_U32(overlapped+12)));
  __imp__sub_92174980(ctx, base);
  if (!event || ctx.r3.u32 != 0) return;

  REX_STORE_U32(overlapped + 4, kCaptureBytes);
  REX_STORE_U32(overlapped + 24, 0);
  event->Set();
  ctx.r3.u64 = kIoPending;
}

// CCreditsScene::OnInit uses this specific call site to populate edtCredits.
// The same guest routine sets other text throughout the game.
REX_HOOK_RAW(sub_92096588) {
  if (ctx.lr != 0x920979E8 || !ctx.r3.u32) return __imp__sub_92096588(ctx, base);

  uno::native015::Memory memory_storage(REX_RUNTIME()); auto* memory = memory_storage.Valid() ? &memory_storage : nullptr;
  if(!memory)return __imp__sub_92096588(ctx,base);
  const uint32_t combined = uno::PrependCredits(*memory, ctx.r4.u32);
  if (!combined) return __imp__sub_92096588(ctx, base);

  // The edit control consumes the string in the synchronous XUI set-text message.
  ctx.r4.u64 = combined;
  __imp__sub_92096588(ctx, base);
  memory->SystemHeapFree(combined);
}

// These callbacks report game events after UNO has accepted them. The board
// identifies the local seat even in sessions with AI or remote players.
REX_HOOK_RAW(sub_920C1038) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  if (!board || ctx.r3.u32 != board) return __imp__sub_920C1038(ctx, base);
  uno::HandLightCapture sample;
  sample.board = board;
  sample.index = REX_LOAD_U32(board + uno::kSelectedCardOffset);
  auto* previous = std::exchange(uno::g_hand_light_capture, &sample);
  __imp__sub_920C1038(ctx, base);
  uno::g_hand_light_capture = previous;
  std::lock_guard lock(uno::g_hand_light_mutex);
  uno::g_last_hand_light = sample;
}

REX_HOOK_RAW(sub_920ABEA8) {
  // Sole call which serializes the local hand in stock selection order.
  // Ignore every other formatter caller (discard pile, other players, etc.).
  if (ctx.lr == 0x920C1230 && ctx.r4.u32 && uno::g_hand_light_capture) {
    auto& sample = *uno::g_hand_light_capture;
    if (sample.count < sample.colors.size()) {
      const auto kind = REX_LOAD_U32(ctx.r4.u32 + 4);
      const auto color = REX_LOAD_U32(ctx.r4.u32);
      sample.colors[sample.count] = kind < 13 && color < 4 ? int(color) : -1;
    }
    ++sample.count;
  }
  __imp__sub_920ABEA8(ctx, base);
}

REX_HOOK_RAW(sub_920BEE10) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local = board && ctx.r3.u32 == board && ctx.r4.u32 == REX_LOAD_U32(board + 4);
  const auto card = local && ctx.r6.u32 ? REX_LOAD_U32(ctx.r6.u32 + 4) : UINT32_MAX;
  // TU5 encodes the natural color in the first word. Color calls on wild
  // cards are not colored cards played and must not inflate this total.
  const auto color = card < 13u ? REX_LOAD_U32(ctx.r6.u32) : UINT32_MAX;
  __imp__sub_920BEE10(ctx, base);
  if (local) {
    uno::RecordProgressionPlay(color < 4u ? std::optional<unsigned>{color} : std::nullopt);
    uno::RecordCommunityProgress(uno::ChallengeGoal::Cards, card);
    using R = uno::avatars::Reaction;
    constexpr std::array<R,5> action{R::kSkip,R::kDrawTwo,R::kReverse,R::kWildColor,R::kDrawFour};
    if (card <= 14) uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed),
                                        card < 10 ? R::kPlayCard : action[card-10]);
  }
}


// TU5's native Game Summary declares all players tied at the highest score
// winners. Read the same roster used by its summary initializer, before the
// transition changes ownership of the board. The dedicated scoreless
// summary instead uses the current DiscardPile WinningSeat set by RoundOver.
std::optional<bool> UnoNativeMatchWon(bool scoreless) {
  constexpr uint32_t kRoster = 0x92431CEC;
  auto* kernel = REX_RUNTIME();
  if (!kernel) return {};
  uno::native015::Memory memory_storage(kernel); auto* memory = &memory_storage;
  const auto read = [&](uint32_t a) -> std::optional<uint32_t> {
    if (!a || a > UINT32_MAX - 3 || a % 4) return {};
    if (!memory->Readable(a,4)) return {};
    return rex::memory::load_and_swap<uint32_t>(memory->TranslateVirtual(a));
  };
  const auto board = read(uno::kMatchBoard), first = read(kRoster + 52), last = read(kRoster + 56);
  if (!board || !*board || *board > UINT32_MAX - 7 || !first || !last || !*first ||
      *last < *first || (*last - *first) % 4 || *last - *first > 16) return {};
  const uint32_t seats = (*last - *first) / 4;
  const auto local = read(*board + 4);
  if (!local || *local >= seats) return {};
  if (scoreless) {
    if (*board > UINT32_MAX - 11) return {};
    const auto flash_object = read(*board + 8);
    if (!flash_object || !*flash_object || !read(*flash_object)) return {};
    uno::FlashProperties flash(*kernel, *flash_object);
    if (!flash) return {};
    const auto winning_seat = flash.Number("_root.DiscardPile.WinningSeat");
    const auto round = flash.Number("_root.DiscardPile.RoundNumber");
    if (!winning_seat || !round || !std::isfinite(*winning_seat) || !std::isfinite(*round) ||
        *round < 0 || *winning_seat < 0 || *winning_seat >= float(seats) ||
        std::floor(*winning_seat) != *winning_seat) return {};
    const auto local_player = read(*first + *local * 4);
    const auto winner = read(*first + uint32_t(*winning_seat) * 4);
    if (!winner || !*winner || !local_player || !*local_player) return {};
    return uint32_t(*winning_seat) == *local;
  }
  uint32_t high = 0;
  std::optional<uint32_t> own;
  unsigned players = 0;
  for (uint32_t i = 0; i < seats; ++i) {
    const auto player = read(*first + i * 4);
    if (!player) return {};
    if (!*player) continue;
    if (*player > UINT32_MAX - 63) return {};
    const auto points = read(*player + 60);
    if (!points || *points > INT32_MAX) return {};
    ++players;
    high = std::max(high, *points);
    if (i == *local) own = *points;
  }
  if (players < 2 || !own || !high) return {};
  return *own == high;
}

// This call site selects the match summary only after the native board reports
// a winner. The same transition function also handles navigation and exits.
REX_HOOK_RAW(sub_920808D8) {
  const bool finished_match = ctx.lr == 0x9209D9B8 &&
                              (ctx.r4.u32 == 0x92060974 || ctx.r4.u32 == 0x920609B0);
  const bool scoreless = ctx.r4.u32 == 0x92060974;  // GameSummaryScorelessScene.xur
  const auto outcome = finished_match ? UnoNativeMatchWon(scoreless) : std::nullopt;
  // The same guest value is assigned by Theme Decks, loaded for match play,
  // and transmitted through the native session's deck property.
  const auto deck = finished_match ? rexglue_guide::sessions::UnoProgressionDeck(REX_LOAD_U64(0x9242E918))
                                   : std::nullopt;
  __imp__sub_920808D8(ctx, base);
  if (finished_match) {
    rexglue_guide::sessions::NotifyUnoGameSummary();
    uno::RecordProgressionMatch(outcome, deck);
    uno::RecordCommunityProgress(uno::ChallengeGoal::FinishMatches);
  }
}

REX_HOOK_RAW(sub_920BF6C0) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local = board && ctx.r3.u32 == board + 1592 && ctx.r4.u32 == REX_LOAD_U32(board + 4);
  __imp__sub_920BF6C0(ctx, base);
  if (local) {
    uno::RecordCommunityProgress(uno::ChallengeGoal::CallUno);
    uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed), uno::avatars::Reaction::kCallUno);
  }
}

REX_HOOK_RAW(sub_920C00C0) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local_winner =
      board && ctx.r3.u32 == board + 1592 && ctx.r5.u32 == REX_LOAD_U32(board + 4);
  __imp__sub_920C00C0(ctx, base);
  if (local_winner) {
    uno::RecordCommunityProgress(uno::ChallengeGoal::WinRounds);
    uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed), uno::avatars::Reaction::kWin);
  }
}


REX_HOOK_RAW(sub_920BEB58) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local = board && ctx.r3.u32 == board + 1592 &&
                     ctx.r4.u32 < 4 && ctx.r4.u32 == REX_LOAD_U32(board + 4);
  __imp__sub_920BEB58(ctx, base);
  if (local) uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed),
                               uno::avatars::Reaction::kDrawCard);
}

REX_HOOK_RAW(sub_920BF788) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local = board && ctx.r3.u32 == board + 1592 &&
                     ctx.r4.u32 < 4 && ctx.r4.u32 == REX_LOAD_U32(board + 4);
  __imp__sub_920BF788(ctx, base);
  if (local) uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed),
                               uno::avatars::Reaction::kChallenge);
}

REX_HOOK_RAW(sub_920BF2C0) {
  const auto board = REX_LOAD_U32(uno::kMatchBoard);
  const bool local = board && ctx.r3.u32 == board + 1592 &&
                     ctx.r4.u32 < 4 && ctx.r4.u32 == REX_LOAD_U32(board + 4);
  __imp__sub_920BF2C0(ctx, base);
  if (local) uno::avatars::React(uno::g_pointer_scene.load(std::memory_order_relaxed),
                               uno::avatars::Reaction::kSkip);
}











#if defined(UNO_HAS_DISCORD_SOCIAL_SDK) && defined(__ANDROID__)
extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeDiscordReady(JNIEnv*,jclass,jlong epoch,jboolean ready) {
  uno::g_discord_android_ready.Publish(epoch,ready==JNI_TRUE);
}
#endif
