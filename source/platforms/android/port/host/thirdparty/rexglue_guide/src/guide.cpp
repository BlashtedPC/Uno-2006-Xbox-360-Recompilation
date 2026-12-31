// The Guide: install, the dialog's frame, opening and closing, page stacks.

#include <rexglue_guide/guide.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <deque>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <rex/settings_registry.h>
#include <rex/platform/file.h>
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/ui/ui_system.h>
#include <rex/utility.h>

#include "audio.h"
#include "uno_voice_control015.h"
#include "../../../src/uno_steam_pointer015.h"
#if defined(UNO_ANDROID_PORT)
#include "../../../src/uno_android_guide_button.h"
#endif
#include "guide_dialog.h"
#include "sign_in_friends.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "live.h"
#include "live_sessions.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {

// The XUID of the gamer card a title asked for (XShowGamerCardUI), until the
// Guide opens on it; 0 for none.
std::atomic<uint64_t> g_gamercard_request{0};
std::atomic<bool> g_review_request{false};
std::atomic<bool> g_signin_request{false};
std::atomic<int> g_achievements_request{-1};
std::atomic<int> g_friends_request{-1};
std::atomic<bool> g_input_held{false};
#if defined(UNO_ANDROID_PORT)
std::atomic<int> g_touch_open_row{-1};
std::atomic_bool g_touch_settings_requested{false};
int g_touch_close_row=0;
// Guide draw-thread state; only short-lived numeric properties cross to SDL.
// Each consumed gesture invalidates its owner, even at a blade boundary.
struct AndroidBladeSwipeLease {
  Sint64 owner=0,next_owner=0;
  const void* dialog=nullptr;
  int blade=-1;
  Uint64 refreshed=0;
  void Revoke(){
    if(owner){
      SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_owner",0);
      SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_until.ms",0);
    }
    owner=0;dialog=nullptr;blade=-1;refreshed=0;
  }
  void Refresh(const void* who,int where,bool allowed){
    if(!allowed){Revoke();return;}
    const auto now=SDL_GetTicks();
    if(!owner||dialog!=who||blade!=where||
        SDL_GetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_owner",0)!=owner){
      Revoke();
      // Positive tokens only; never negate the minimum signed integer.
      next_owner=next_owner==INT64_MAX?1:next_owner+1;
      owner=next_owner;dialog=who;blade=where;
      SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_owner",owner);
    }
    if(!refreshed||now-refreshed>=80){
      SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_until.ms",static_cast<Sint64>(now+300));
      refreshed=now;
    }
  }
  int Consume(const void* who,int where,bool allowed){
    if(!allowed||!owner||dialog!=who||blade!=where){Revoke();return 0;}
    const auto until=SDL_GetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_until.ms",0);
    if(until<=0||SDL_GetTicks()>=static_cast<Uint64>(until)||
        SDL_GetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_owner",0)!=owner){Revoke();return 0;}
    const auto event=SDL_GetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_swipe_event",0);
    if(event!=owner&&event!=-owner)return 0;
    const int delta=event>0?1:-1;Revoke();return delta;
  }
} g_blade_swipe;
#endif

// Titles' text entry (XamShowKeyboardUI) waiting for the on-screen keyboard.
std::mutex g_title_keyboard_mutex;
std::deque<KeyboardRequest> g_title_keyboards;
bool g_accept_title_keyboards=false; // guarded by g_title_keyboard_mutex

rex::ScopeGuard g_dialog_guard;
GuideDialog* g_dialog = nullptr;

// Config::leaderboard_block, for the game's threads (set once, at Install), and
// when the player was last told a score wasn't posted (steady-clock seconds).
std::function<std::string()> g_leaderboard_block;
std::atomic<int64_t> g_leaderboard_told{INT64_MIN};
// Config::build, set once at Install.
std::string g_build;
constexpr int64_t kLeaderboardTellEvery = 30;
class UnoGuideSettings final : public rex::SettingOwner {
 public:
  UnoGuideSettings(): SettingOwner("uno") {}
  REX_SETTING(std::string, guide_key, "Backtick", "Keyboard shortcut for the RexLiveless Guide");
  REX_SETTING(bool, streamer_mode, false, "Hide private RexLiveless details and pop-ups" );
  REX_SETTING(bool, obs_overlay, false, "Enable public-only OBS overlay while Streamer Mode is on" );
};
UnoGuideSettings guide_settings;
std::string NormalizeKey(std::string_view token) {
  std::string name;
  for (char ch: token) {
    if(ch==' '||ch=='\t'||ch=='_'||ch=='-')continue;
    name += ch>='A'&&ch<='Z'?char(ch-'A'+'a'):ch;
  }
  if(name=="backquote"||name=="backtick"||name=="grave"||name=="tilde"||name=="`"||name=="~"||name=="oem3")return "graveaccent";
  if(name=="return")return "enter";
  if(name=="esc")return "escape";
  return name;
}
bool GuideKeyPressed() {
  const auto& io=ImGui::GetIO();
  if(io.KeyCtrl||io.KeyAlt||io.KeySuper||io.WantTextInput)return false;
  auto value=guide_settings.guide_key.Get();
  std::string_view tokens(value);
  for(int i=0;i<2&&!tokens.empty();++i){
    const auto comma=tokens.find(',');const auto name=NormalizeKey(tokens.substr(0,comma));
    if(!name.empty())for(int k=ImGuiKey_Tab;k<ImGuiKey_GamepadStart;++k){
      const auto key=static_cast<ImGuiKey>(k);
      if(ImGui::IsKeyPressed(key,false)&&NormalizeKey(ImGui::GetKeyName(key))==name)return true;
    }
    if(comma==tokens.npos)break;tokens.remove_prefix(comma+1);
  }
  return false;
}


}  // namespace

std::mutex g_credits_mutex;

std::vector<Credit>& AppCredits() {
  static std::vector<Credit> credits;
  return credits;
}

GuideDialog::GuideDialog(rex::ui::IUISystem& ui, Config config)
    : ui_system_(ui), config_(std::move(config)) {
  // REXGLUE_GUIDE_DATA lets a second copy on the same PC use another account.
  if (const char* dir = std::getenv("REXGLUE_GUIDE_DATA"); dir && *dir) config_.data_dir = dir;
  if (config_.data_dir.empty()) config_.data_dir = rex::platform::GetExecutableFolder() / "guide";
  sessions::SetLobbyFolder(config_.data_dir);
  if (config_.title_name.empty()) config_.title_name = "This Game";
  LoadPreferences();
  LayoutBlades();
  backend_ = &BackendFor(0);
  textures_.server_gamerpic = [this](int gamerpic) { return backend_->ServerGamerpic(gamerpic); };
  input_.SetUiThread(&ui_system_);
}

GuideDialog::~GuideDialog() {
  voice015::SamplePtt(false);
  for (const auto& toast : toasts_) sign_in_friends::Shared().Unqueue(&toast);
  FlushSettings(true);
  CancelKeyboards();
  for (int user = 0; user < live::kMaxUsers; ++user) live::Attach(user, nullptr);
  achievement_listener_.reset();
}

ui::TextureRef GuideDialog::ExactLocalGamerpic(AccountIdentity expected,int picture_id) {
  const auto identity_matches=[&] {
    const auto current=live::Identity();
    return expected.signed_in && expected.xuid && expected.generation && current.signed_in &&
           current.xuid==expected.xuid && current.generation==expected.generation;
  };
  // The UI-thread backend is authoritative if its owner and generation still
  // match; the published display snapshot can lag a newly loaded picture ID.
  // Never borrow a previous account's image or another controller's Guide.
  const bool owner_ok=identity_matches();
  const bool primary=backends_[0] && backend_==backends_[0].get();
  const bool backend_ok=primary&&backend_->signed_in()&&backend_->me().xuid==expected.xuid;
  if(!owner_ok||!backend_ok){
#if defined(UNO_ANDROID_PORT)
    static int last=-1;const int state=int(owner_ok)|int(primary)<<1|int(backend_ok)<<2;
    if(state!=last){last=state;SDL_Log("UNO Android Guide pic guard: owner=%d primary=%d backend=%d",owner_ok,primary,backend_ok);}
#endif
    return {};
  }
  const int current_id=backend_->me().gamerpic;
  // When no picture has been assigned, use the same stock default as the Guide.
  // A configured server/custom ID must still load the exact picture, never a placeholder.
  const auto exact=textures_.ExactGamerpic(current_id<0&&picture_id<0?0:current_id);
  const bool still_current=identity_matches()&&backend_->signed_in()&&backend_->me().xuid==expected.xuid&&backend_->me().gamerpic==current_id;
#if defined(UNO_ANDROID_PORT)
  const auto category=[](int i){return i<0?0:i<assets::kGamerpicCount?1:2;};
  static int last=-1;const int state=category(current_id)|category(picture_id)<<2|int(current_id==picture_id)<<4|int(bool(exact))<<5|int(still_current)<<6;
  if(state!=last){last=state;SDL_Log("UNO Android Guide pic route: current_kind=%d snapshot_kind=%d same=%d exact=%d current=%d",category(current_id),category(picture_id),current_id==picture_id,bool(exact),still_current);}
#endif
  return still_current?exact:ui::TextureRef{};
}
ui::TextureRef live::ExactGuideLocalGamerpic(AccountIdentity expected,int picture_id) {
  return g_dialog ? g_dialog->ExactLocalGamerpic(expected,picture_id) : ui::TextureRef{};
}
void GuideDialog::CancelKeyboards() {
  // Stop accepting requests first: the async dispatcher must not wait forever during unload.
  std::deque<KeyboardRequest> pending;
  {std::lock_guard lock(g_title_keyboard_mutex);g_accept_title_keyboards=false;pending.swap(g_title_keyboards);}
  keyboard_.Cancel();
  for(auto& request:pending)if(request.done)request.done(std::nullopt);
}

void GuideDialog::CaptureMouse() {
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(display_);
  ImGui::SetNextWindowFocus();
  ImGui::Begin("##rexglue_guide", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav);
  ImGui::End();
}

void GuideDialog::PumpTitleKeyboards() {
  if (keyboard_.active() || external_keyboard_open_) return;
  KeyboardRequest next;
  {
    std::lock_guard lock(g_title_keyboard_mutex);
    if (g_title_keyboards.empty()) return;
    next = std::move(g_title_keyboards.front());
    g_title_keyboards.pop_front();
  }
  keyboard_.Open(std::move(next));
}

void GuideDialog::OnDraw(ImGuiIO& io) {
  // Publish the UI thread's capture state to the guest input hooks.
  struct InputCaptureScope {
    const GuideDialog& dialog;
#if defined(UNO_ANDROID_PORT)
    bool BladeSwipeAllowed()const{
      return dialog.ui_system_.IsFocused()&&dialog.screen_==Screen::kGuide&&!dialog.closing_&&
        dialog.open_t_>=.95f&&!dialog.busy_&&!dialog.message_&&!dialog.external_keyboard_open_&&
        !dialog.keyboard_.active()&&dialog.blade_>=0&&
        size_t(dialog.blade_)<dialog.stacks_.size()&&dialog.stacks_[size_t(dialog.blade_)].size()==1;
    }
#endif
    ~InputCaptureScope() {
      g_input_held = dialog.input_held();
#if defined(UNO_ANDROID_PORT)
      // Publish only while a normal Guide page owns input. Expire on
      // suspension, stalled frames or destruction even if no draw follows.
      const bool scroll = dialog.ui_system_.IsFocused() && dialog.screen_ != Screen::kClosed && !dialog.closing_ &&
          !dialog.busy_ && !dialog.message_ && !dialog.external_keyboard_open_ &&
          !dialog.keyboard_.active();
      static Uint64 last_refresh = 0;
      const auto now=SDL_GetTicks();
      if (scroll && (!last_refresh || now-last_refresh>=80)) {
        SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_scroll_until.ms",static_cast<Sint64>(now+300));
        last_refresh=now;
      } else if (!scroll && last_refresh) {
        SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.guide_scroll_until.ms",0);
        last_refresh=0;
      }
      g_blade_swipe.Refresh(&dialog,dialog.blade_,BladeSwipeAllowed());
#endif
    }
  } input_capture{*this};
  NoteWindowFocus(ui_system_.IsFocused());

  // A host that compiles its own ImGui into the executable (reNut, for its
  // overlay) runs the Guide's ImGui calls on that copy, whose current context
  // is the host's, not this drawer's: drawing there broke the host's frames.
  // Draw in the drawer's context, then hand the host's back.
  struct ContextScope {
    ImGuiContext* previous = ImGui::GetCurrentContext();
    explicit ContextScope(ImGuiContext* ctx) { ImGui::SetCurrentContext(ctx); }
    ~ContextScope() { ImGui::SetCurrentContext(previous); }
  } context_scope(io.Ctx);

  if(screen_!=Screen::kClosed&&!Stack().empty()){
    const auto& page=Current();
    const auto tag=uno::steam015::Tag(page.title,uno::steam015::Tag(page.arg,1+uint64_t(page.kind)+uint64_t(Stack().size())*1024+uint64_t(blade_)*65536));
    const uint64_t modal=uint64_t(keyboard_.active())|(uint64_t(external_keyboard_open_)<<1)|(uint64_t(bool(message_))<<2)|(uint64_t(bool(busy_))<<3);
    uno::steam015::Frame(io,recomp::steam_pad::Surface::guide,reinterpret_cast<uintptr_t>(REX_RUNTIME()),1,tag,modal,ui_system_.IsFocused(),!modal);
  }
  bool ptt=false;
  if (ui_system_.IsFocused() && screen_==Screen::kClosed && !keyboard_.active() && !external_keyboard_open_ && !io.WantTextInput && voice015::settings.voice_chat.Get()) {
    const auto binding=NormalizeKey(voice015::settings.push_to_talk_key.Get());
    for(int i=ImGuiKey_Tab;i<ImGuiKey_GamepadStart && !binding.empty();++i){
      const auto key=static_cast<ImGuiKey>(i);
      if(ImGui::IsKeyDown(key)&&NormalizeKey(ImGui::GetKeyName(key))==binding){ptt=true;break;}
    }
  }
  voice015::SamplePtt(ptt);
  const float dt = std::min(io.DeltaTime, 0.1f);
  time_ += dt;
  display_ = io.DisplaySize;
  SetScale(std::clamp(std::min(display_.y / 1080.0f, display_.x / 1920.0f), 0.2f, 4.0f));
  bool signin_changed = false;
  for (int user = 0; user < live::kMaxUsers; ++user) {
    Backend* b = backends_[user].get();
    if (!b) continue;
    b->Update(time_);
    if (b->signed_in() != was_signed_in_[user]) {
      was_signed_in_[user] = b->signed_in();
      signin_changed = true;
    }
  }
  live::Pump();
  if (backends_[0]) live::RefreshUnoGamerpic(*backends_[0]);
  if (signin_changed) live::NotifySigninChanged();
  UpdateAchievementOwner();
  WatchAchievements();
  ReportTitle();
  ClearStaleSocialBusy();
  ClearStaleThemeDraft();
  PumpExternalKeyboard();
  PumpPhotoPicks();
  PumpThemeImagePicks();
  FollowSelectedTheme();
  PumpMenus();
  // A designer left some other way than Back (a page stack reset) has nothing
  // to show for.
  if (draft_ && !DesignerOpen()) draft_.reset();
  ApplyShownTheme();
  FlushSettings();

  NavInput in = input_.Poll(dt, keyboard_.active(), screen_ == Screen::kClosed ? -1 : controller_);
  pad_ = in.pad_used;
  // A click on the Back / Close hint does what the key does.
  if (screen_ != Screen::kClosed && !keyboard_.active() && back_hint_.z > back_hint_.x &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      ImGui::IsMouseHoveringRect({back_hint_.x, back_hint_.y}, {back_hint_.z, back_hint_.w}, false)) {
    in.back = true;
  }
  back_hint_ = {};  // set again when it is drawn
  Startup();

  // The app's keyboard is up for the Guide: it has the screen and the input.
  if (external_keyboard_open_) {
    toggle_requested_ = false;
    window_holds_input_ = false;
    DrawServerWarning(ImGui::GetForegroundDrawList());
    DrawToasts(ImGui::GetForegroundDrawList(), dt);
    return;
  }

  // The on-screen keyboard has the input, over the Guide when that's up (its
  // own text entry) or over the game (the title's).
  PumpTitleKeyboards();
  if (keyboard_.active()) {
    toggle_requested_ = false;
    window_holds_input_ = false;
    CaptureMouse();
    // Typing on the physical keyboard: the drawer only turns the window's text
    // input on (SDL's, without which typed characters never arrive, while keys
    // like Backspace do) for an ImGui text field, which this keyboard isn't. So
    // tell ImGui one wants text this frame; it's off again once the keyboard
    // closes.
    ImGui::GetCurrentContext()->PlatformImeData.WantTextInput = true;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    if (screen_ != Screen::kClosed) {
      Draw(fg);
    } else {
      // Over the game: blurred and darkened behind it, as the Guide is.
      blurred_ = DrawBlurredGame(fg, 1.0f);
      fg->AddRectFilled(ImVec2(0, 0), display_, WithAlpha(color::kBackdrop, blurred_ ? 0.65f : 1.0f));
    }
    keyboard_.Update(in, display_, dt);
    // The theme's picture across its top, as on the open blade.
    keyboard_.Draw(fg, textures_, display_, screen_ != Screen::kClosed,
                   [this](ImDrawList* dl, ImVec2 p0, ImVec2 p1) { DrawThemeBackground(dl, p0, p1, 0.0f, 1.0f); });
    if (!keyboard_.active()) drain_ = true;  // until the closing press is let go
    DrawServerWarning(ImGui::GetForegroundDrawList());
    DrawToasts(ImGui::GetForegroundDrawList(), dt);
    textures_.EndFrame();
    return;
  }

  if (GuideKeyPressed()) toggle_requested_ = true;
  bool opened_mail = false;
#if defined(UNO_ANDROID_PORT)
  const int touch_open_row=g_touch_open_row.exchange(-1);
  const bool settings_from_touch=g_touch_settings_requested.exchange(false)&&screen_==Screen::kClosed;
  const bool opened_from_touch=screen_==Screen::kClosed&&(settings_from_touch||touch_open_row>=0);
  if(opened_from_touch){
    g_touch_close_row=settings_from_touch?0:touch_open_row;
    if(settings_from_touch){ShowMenu("uno.game_settings",true);PumpMenus();}
    else if(!(opened_mail=OpenAchievementToast(0,-1)||OpenMailToast(0,-1,dt)))OpenFor(0,-1);
    drain_=true;toggle_requested_=false;in.guide_from=-1;
  }
#endif
  if (toggle_requested_.exchange(false)) {
    // The keyboard's Guide key belongs to player 1.
    if ((opened_mail = OpenToast(0, -1, dt))) {
      drain_ = true;
    } else if (screen_ != Screen::kClosed && !closing_) Close();
    else if (screen_ == Screen::kClosed) OpenFor(0, -1);
  } else if (in.guide_from >= 0) {
    const int player = PlayerFor(in.guide_from);
    if (player < 0) {
      // A controller that's no player: nothing to open.
    } else if ((opened_mail = OpenToast(player, in.guide_from, dt))) {
      drain_ = true;
    } else if (screen_ == Screen::kClosed) {
      OpenFor(player, in.guide_from);
    } else if (!closing_ && player == user_) {
      Close();
    } else if (!closing_ && !busy_ && !keyboard_.active()) {
      OpenFor(player, in.guide_from);  // another player's Guide button: theirs now
    }
  }
  const uint64_t requested_gamercard = g_gamercard_request.exchange(0);
  if (requested_gamercard) ShowTitleGamercard(requested_gamercard);
  if (g_review_request.exchange(false)) {
    if (screen_ == Screen::kClosed) OpenFor(0, -1);
    NotSupported("Send Feedback", "RexLiveless does not currently support sending player feedback.");
  }
  const bool opened_gamercard = requested_gamercard && screen_ == Screen::kGuide;
  if (g_signin_request.exchange(false)) ShowTitleSignIn();
  if (screen_ != Screen::kSignIn) {
    const auto open_title_page = [&](int user, int blade, PageKind kind, const std::string& title) {
      user_ = user;
      controller_ = user;
      backend_ = &BackendFor(user);
      message_.reset();
      OpenGuide();
      blade_ = BladeOf(blade);
      Push({kind, title});
      drain_ = true;
      if (!std::exchange(title_ui_, true)) {
        if (auto* kernel = REX_RUNTIME()) kernel->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, 1);
      }
    };
    if (const int user = g_achievements_request.exchange(-1); user >= 0) {
      open_title_page(user, kGamesBlade, PageKind::kAchievements, config_.title_name);
    } else if (const int user = g_friends_request.exchange(-1); user >= 0) {
      open_title_page(user, kSocialBlade, PageKind::kFriends, "Friends");
    }
  }

  if (screen_ != Screen::kClosed) {
    open_t_ = closing_ ? std::max(0.0f, open_t_ - dt / 0.14f) : std::min(1.0f, open_t_ + dt / 0.18f);
    if (closing_ && open_t_ <= 0.0f) {
      screen_ = Screen::kClosed;
      closing_ = false;
      drain_ = true;
      if (std::exchange(title_ui_, false)) {
        if (auto* kernel = REX_RUNTIME()) kernel->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, 0);
      }
    }
  }
  if (screen_ != Screen::kClosed) {
    window_holds_input_ = false;
    CaptureMouse();
#if defined(UNO_ANDROID_PORT)
    const bool close_touch = !opened_from_touch && !opened_gamercard && !opened_mail && !closing_ && !busy_ &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        uno::android_ui::GuideTouchHit(*ImGui::GetMainViewport(),g_touch_close_row);
    const auto nested = [&] {
      return screen_ == Screen::kGuide && size_t(blade_) < stacks_.size() &&
             stacks_[size_t(blade_)].size() > 1;
    };
    const auto back_row = uno::android_ui::BackTouchRow(g_touch_close_row);
    const bool back_touch = !opened_from_touch && !opened_gamercard && !opened_mail && !close_touch && !closing_ && !busy_ &&
        (message_ || nested()) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        uno::android_ui::GuideTouchHit(*ImGui::GetMainViewport(), back_row);
    if (close_touch) Close();
    else if (back_touch) {
      // Consume this pointer activation before any blade, slider or row sees it.
      // Use normal Back behavior to close an open confirmation before any page pop.
      if (message_) HandleInput(NavInput{.back = true}, dt);
      else Pop();
    } else if (!closing_ && !opened_gamercard && !opened_mail) {
      const int swipe=!opened_from_touch?g_blade_swipe.Consume(this,blade_,input_capture.BladeSwipeAllowed()):0;
      if(swipe)SwitchBlade(swipe);
      else HandleInput(opened_from_touch ? NavInput{} : in, dt);
    }
    auto* draw=ImGui::GetForegroundDrawList();
    Draw(draw);
    if (!closing_ && !busy_) {
      uno::android_ui::DrawGuideTouchButton(draw,*ImGui::GetMainViewport(),"Close Guide",g_touch_close_row);
      if (message_ || nested()) uno::android_ui::DrawGuideTouchButton(draw,*ImGui::GetMainViewport(),"Back",back_row);
    }
#else
    if (!closing_ && !opened_gamercard && !opened_mail) HandleInput(in, dt);
    Draw(ImGui::GetForegroundDrawList());
#endif
  } else {
    if (drain_ && !in.pad_held && !ImGui::IsAnyMouseDown()) drain_ = false;
    // Detached menus show over the game, under the toasts.
    DrawMenuWindows(ImGui::GetForegroundDrawList(), drain_ ? NavInput{} : in, dt);
  }
  DrawServerWarning(ImGui::GetForegroundDrawList());
  DrawToasts(ImGui::GetForegroundDrawList(), dt);
  textures_.EndFrame();
}

void GuideDialog::Startup() {
  if (started_) return;
  if (time_ < 1.0f || display_.x <= 0) return;
  if (config_.ready_for_sign_in && !config_.ready_for_sign_in()) return;
  started_ = true;
  // Player 1, from any controller.
  user_ = 0;
  controller_ = -1;
  backend_ = &BackendFor(0);
  if (!backend_->remembered_gamertag().empty()) {
    backend_->SignInRemembered([this](const Result& r) {
      if (r.ok) SignedInToast(0);
      else if (user_ == 0) OpenSignIn();
    });
  } else if (!config_.sign_in_at_startup || config_.sign_in_at_startup()) {
    OpenSignIn();
  }
}

Backend& GuideDialog::BackendFor(int user) {
  if (!backends_[user]) {
    const std::filesystem::path dir =
        user == 0 ? config_.data_dir : config_.data_dir / ("player" + std::to_string(user + 1));
    const char* mock = std::getenv("REXLIVELESS_MOCK");
    backends_[user] = mock && *mock == '1' ? CreateMockBackend(dir) : CreateServerBackend(dir);
    backends_[user]->on_notification = [this, user](const Notification& n) { OnNotification(user, n); };
    live::Attach(user, backends_[user].get());
  }
  return *backends_[user];
}

int GuideDialog::PlayerFor(int controller) const {
  if (controller == kGuideFromSdl) return 0;
  if (controller == kGuideFromKeyboard) return std::max(0, Input::KeyboardPlayer());
  const int player = config_.player_for_controller ? config_.player_for_controller(controller) : controller;
  return player >= 0 && player < live::kMaxUsers ? player : -1;
}

void GuideDialog::OpenFor(int user, int controller) {
  user_ = user;
  controller_ = controller;
  backend_ = &BackendFor(user);
  message_.reset();
  if (backend_->signed_in()) {
    OpenGuide();
  } else {
    OpenSignIn();
  }
}

std::string GuideDialog::PlayerLabel() const {
  return user_ == 0 ? std::string() : "Player " + std::to_string(user_ + 1);
}

void GuideDialog::OpenGuide() {
  ClearStaleThemeDraft();
  voice015::SamplePtt(false);
  screen_ = Screen::kGuide;
  closing_ = false;
  open_t_ = 0.0f;
  if (draft_) {
    // Closed mid-design: back where they were.
    blade_ = BladeOf(kSettingsBlade);
  } else {
    LayoutBlades();  // with any menus added since
    ResetStacks();
    blade_ = BladeOf(kHomeBlade);
  }
  slide_ = 0.0f;
  audio::Play(Sound::kOpen);
}

void GuideDialog::OpenSignIn() {
  ClearStaleThemeDraft();
  voice015::SamplePtt(false);
  screen_ = Screen::kSignIn;
  closing_ = false;
  open_t_ = 0.0f;
  signin_stack_ = {Page{PageKind::kSignInHome, user_ == 0 ? "Sign In" : "Sign In - " + PlayerLabel()}};
  audio::Play(Sound::kOpen);
}

void GuideDialog::Close() {
  if (screen_ == Screen::kClosed) return;
  closing_ = true;
  audio::Play(Sound::kClose);
}

void GuideDialog::LayoutBlades() {
  std::vector<BladeSlot> left, right;
  for (const auto& menu : AppMenus()) {
    if (menu->place == MenuPlace::kLeftBlade) left.insert(left.begin(), {.menu = menu->id});
    if (menu->place == MenuPlace::kRightBlade) right.push_back({.menu = menu->id});
  }
  blades_ = std::move(left);
  for (int b = 0; b < kBladeCount; ++b) blades_.push_back({.builtin = b});
  blades_.insert(blades_.end(), right.begin(), right.end());
  stacks_.resize(blades_.size());
  for (size_t b = 0; b < stacks_.size(); ++b) {
    if (stacks_[b].empty()) stacks_[b] = {RootPage(int(b))};
  }
  blade_ = std::clamp(blade_, 0, int(blades_.size()) - 1);
}

int GuideDialog::BladeOf(int builtin) const {
  for (size_t b = 0; b < blades_.size(); ++b) {
    if (blades_[b].builtin == builtin) return int(b);
  }
  return 0;
}

Page GuideDialog::RootPage(int blade) const {
  const BladeSlot& slot = blades_[size_t(blade)];
  if (!slot.menu.empty()) {
    const auto menu = FindAppMenu(slot.menu);
    return {PageKind::kMenu, menu ? menu->title : "", slot.menu};
  }
  switch (slot.builtin) {
    case kSocialBlade: return {PageKind::kSocial, "Social"};
    case kGamesBlade: return {PageKind::kGames, "Games & Apps"};
    case kSettingsBlade: return {PageKind::kSettings, "Settings"};
    default: return {PageKind::kHome, ""};
  }
}

void GuideDialog::ResetStacks() {
  for (size_t b = 0; b < stacks_.size(); ++b) stacks_[b] = {RootPage(int(b))};
}

void GuideDialog::Push(Page page) {
  Stack().push_back(std::move(page));
  slide_ = 1.0f;
}

void GuideDialog::Pop() {
  if (Current().kind == PageKind::kThemeDesigner && !LeaveDesigner([this] { Pop(); })) return;
  if (Stack().size() > 1) {
    Stack().pop_back();
    slide_ = -1.0f;
    audio::Play(Sound::kBack);
    // Backed out of choosing a gamerpic for a profile already made.
    if (Stack().size() == 1) FinishSignUp();
  } else if (screen_ == Screen::kGuide) {
    Close();
  } else {
    Close();  // leaving the sign-in screen plays offline
  }
}

void GuideDialog::SwitchBlade(int delta) {
  const int next = std::clamp(blade_ + delta, 0, int(blades_.size()) - 1);
  if (next == blade_) return;
  blade_ = next;
  // The settings blade keeps a theme being designed.
  if (!(draft_ && blade_ == BladeOf(kSettingsBlade))) stacks_[size_t(blade_)] = {RootPage(blade_)};
  slide_ = float(delta);
  audio::Play(delta < 0 ? Sound::kPageLeft : Sound::kPageRight);
}

void ConfigureFonts(ImFontAtlas* atlas) {
  ui::ConfigureFonts(atlas);
}

void AddCredit(std::string who, std::string what) {
  std::lock_guard lock(g_credits_mutex);
  AppCredits().push_back({std::move(who), std::move(what)});
}

bool RegisterSettings() {
  auto voice_registered=REX_SETTINGS().Register(voice015::settings);
  if(!voice_registered&&!REX_SETTINGS().Find("uno.voice_chat"))return false;
  auto registered=REX_SETTINGS().Register(guide_settings);
  if(!registered&&!REX_SETTINGS().Find("uno.guide_key"))return false;
  return true;
}
void Install(rex::ui::IUISystem& ui, Config config) {
  if(g_dialog||!RegisterSettings())return;
  const auto console=REX_SETTINGS().Find("ui.bind.console");
  if(console&&(*console)->GetLayer()<=rex::SettingLayer::kTitle&&NormalizeKey((*console)->GetText())=="graveaccent") (void)(*console)->SetText(rex::SettingLayer::kTitle,"");
  g_leaderboard_block = config.leaderboard_block;
  g_build = config.build;
  g_dialog = new GuideDialog(ui, std::move(config));
  g_dialog_guard = ui.AddDialog(*g_dialog);
  {std::lock_guard lock(g_title_keyboard_mutex);g_accept_title_keyboards=true;}
}

void CancelTitleKeyboards() { if(g_dialog)g_dialog->CancelKeyboards(); }

void Shutdown() {
  if (g_dialog) {
    sessions::RemoveHostedLobby();
    g_dialog_guard.Reset();
    delete g_dialog;
    g_dialog = nullptr;
  }
  g_achievements_request = -1;
  g_friends_request = -1;
  g_input_held = false;
#if defined(UNO_ANDROID_PORT)
  g_touch_open_row=-1;g_touch_settings_requested=false;g_blade_swipe.Revoke();
#endif
  audio::Shutdown();
}

bool ShowTitleKeyboard(KeyboardRequest request) {
  std::lock_guard lock(g_title_keyboard_mutex);
  if(!g_accept_title_keyboards)return false;
  g_title_keyboards.push_back(std::move(request));
  return true;
}

bool IsOpen() {
  return g_input_held.load();
}
bool AchievementToastOwnsPointer(float x,float y) {
  return g_dialog && g_dialog->AchievementToastOwnsPointer(x,y);
}

#if defined(UNO_ANDROID_PORT)
void RequestOpenFromTouch(int button_row){g_touch_open_row=button_row;}
void RequestSettingsFromTouch(){g_touch_settings_requested=true;}
#endif
bool SignedIn(int user) {
  return live::Identity(user).signed_in;
}

void live::RequestPlayerReview() {
  g_review_request = true;
}

void live::RequestGamercard(uint64_t xuid) {
  g_gamercard_request = xuid;
}

void live::RequestSignIn() {
  g_signin_request = true;
}

void live::RequestAchievements(int user) {
  g_achievements_request = user;
}

void live::RequestFriends(int user) {
  g_friends_request = user;
}

const std::string& live::Build() {
  return g_build;
}

std::string live::LeaderboardBlockReason() {
  return g_leaderboard_block ? g_leaderboard_block() : std::string();
}

std::string live::LeaderboardBlocked() {
  std::string why = LeaderboardBlockReason();
  if (why.empty()) return why;
  const int64_t now =
      std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  int64_t told = g_leaderboard_told.load();
  if ((told == INT64_MIN || now - told >= kLeaderboardTellEvery) && g_leaderboard_told.compare_exchange_strong(told, now)) {
    live::Post([why](Backend& b) {
      if (b.on_notification) b.on_notification({.text = "Not posted to the leaderboard: " + why + "."});
    });
  }
  return why;
}

}  // namespace rexglue_guide


