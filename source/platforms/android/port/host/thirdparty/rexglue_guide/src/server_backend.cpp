#if defined(UNO_ANDROID_PORT)
#include <SDL3/SDL_log.h>
#endif
#include "uno_public_profile.h"
#include "uno_name_filter.h"
#include "uno_message_privacy.h"
#include "session_owner_scope.h"
// Backend that talks to a RexLiveless server (U:\NewReTip\Server).
//
// The account token is remembered in <data dir>/account.json. While signed in,
// /api/sync runs every few seconds: it is the presence heartbeat and returns
// friends, friend requests and notifications. If the server can't be reached
// the remembered profile still signs in, offline, and keeps retrying.

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <limits>
#include <optional>
#include <map>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>
#include <rex/logging/log_category.h>

#include "assets.h"
#include "backend.h"
#include "sign_in_friends.h"
#include "http.h"
#include "image.h"
#include "gamerpic_cache_budget.h"
#include "sync_owner_envelope.h"
#include "catalogue_retry.h"

// Paths as UTF-8: path.string() throws on Windows for names outside the code page.
#ifndef UNO_PATH_UTF8
#define UNO_PATH_UTF8
inline std::string PathUtf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}
#endif

namespace rexglue_guide {
namespace {

using json = nlohmann::json;

constexpr double kSyncInterval = 3.0;
// Syncs that may fail in a row (a slow or dropped request over the internet)
// before the Guide says the connection is lost.
constexpr int kSyncFailuresBeforeLost = 3;
// Override with REXLIVELESS_SERVER=http(s)://host:port.
constexpr const char* kDefaultServer = "https://rexliveless.xyz";
constexpr const char* kDefaultHost = "rexliveless.xyz";

uint64_t ParseXuid(const json& j) {
  return sync_owner::ParseXuid(j);
}

int64_t ParseAccountCreation(const json& value, int64_t now = std::time(nullptr)) {
  constexpr int64_t kEarliestRexLiveless = 946684800;
  const auto valid = [&](int64_t n) { return n >= kEarliestRexLiveless && n <= now ? n : 0; };
  if (value.is_number_integer()) {
    if (value.is_number_unsigned() && value.get<uint64_t>() > uint64_t(std::numeric_limits<int64_t>::max()))
      return 0;
    const auto stamp = value.get<int64_t>();
    return valid(stamp > 99999999999LL ? stamp / 1000 : stamp);
  }
  if (!value.is_string()) return 0;
  const auto& storage = value.get_ref<const std::string&>();
  const std::string_view s(storage);
  const auto digit = [](char c) { return c >= '0' && c <= '9'; };
  const auto num = [&](size_t start, size_t width, int& out) {
    if (start > s.size() || s.size() - start < width) return false;
    const auto field = s.substr(start, width);
    if (!std::all_of(field.begin(), field.end(), digit)) return false;
    const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(), out);
    return error == std::errc() && end == field.data() + field.size();
  };
  int y = 0, m = 0, d = 0;
  if (s.size() < 10 || s.size() > 36 || s[4] != '-' || s[7] != '-' ||
      !num(0, 4, y) || !num(5, 2, m) || !num(8, 2, d)) return 0;
  using namespace std::chrono;
  const year_month_day day{year(y), month(unsigned(m)), std::chrono::day(unsigned(d))};
  if (!day.ok()) return 0;
  const auto midnight = duration_cast<seconds>(sys_days(day).time_since_epoch()).count();
  if (s.size() == 10) return valid(midnight);

  int hour = 0, minute = 0, second = 0;
  if (s.size() < 19 || (s[10] != 'T' && s[10] != ' ') || s[13] != ':' || s[16] != ':' ||
      !num(11, 2, hour) || !num(14, 2, minute) || !num(17, 2, second) ||
      hour > 23 || minute > 59 || second > 59) return 0;
  size_t pos = 19;
  if (pos < s.size() && s[pos] == '.') {
    const size_t start = ++pos;
    while (pos < s.size() && digit(s[pos])) ++pos;
    if (pos == start || pos - start > 9) return 0;
  }
  int offset_minutes = 0;
  if (pos < s.size() && s[pos] == 'Z') {
    ++pos;
  } else if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) {
    const bool west = s[pos++] == '-';
    int h = 0, min = 0;
    if (!num(pos, 2, h)) return 0;
    pos += 2;
    if (pos < s.size()) {
      if (s[pos] == ':') ++pos;
      if (!num(pos, 2, min)) return 0;
      pos += 2;
    }
    if (h > 14 || min > 59 || (h == 14 && min)) return 0;
    offset_minutes = (h * 60 + min) * (west ? -1 : 1);
  }
  if (pos != s.size()) return 0;
  return valid(midnight + hour * 3600 + minute * 60 + second - offset_minutes * 60);
}

std::optional<int> ProfileGamerpic(const json& profile) {
  const auto it = profile.find("gamerpic");
  if (it == profile.end()) return std::nullopt;
  if (it->is_string()) {
    const auto& value = it->get_ref<const std::string&>();
    int parsed = -1;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && parsed >= 0)
      return parsed;
    return std::nullopt;
  }
  if (!it->is_number_integer()) return std::nullopt;
  if (it->is_number_unsigned()) {
    const uint64_t value = it->get<uint64_t>();
    if (value <= static_cast<uint64_t>(std::numeric_limits<int>::max())) return int(value);
  } else {
    const int64_t value = it->get<int64_t>();
    if (value >= 0 && value <= std::numeric_limits<int>::max()) return int(value);
  }
  return std::nullopt;
}

// The saved picture is only a fallback for an omitted/invalid field from
// the same already-known account. A valid server value, including zero,
// always wins, so an explicit selection on another port is not overridden.
int LoginGamerpic(const json& profile, uint64_t owner, const Profile& remembered) {
  if (const auto picture = ProfileGamerpic(profile)) return *picture;
  return owner && owner == remembered.xuid ? remembered.gamerpic : 0;
}

bool UsableGamerpicPng(const std::string& bytes) {
  const auto* data = reinterpret_cast<const uint8_t*>(bytes.data());
  constexpr unsigned char signature[]{137, 80, 78, 71, 13, 10, 26, 10};
  if (bytes.size() < 24 || bytes.size() > 4 * 1024 * 1024 ||
      !std::equal(std::begin(signature), std::end(signature), data)) return false;
  const auto be32 = [&](size_t i) {
    return uint32_t(data[i]) << 24 | uint32_t(data[i+1]) << 16 |
           uint32_t(data[i+2]) << 8 | uint32_t(data[i+3]);
  };
  const auto w = be32(16), h = be32(20);
  if (!w || !h || w > 1024 || h > 1024) return false;
  int width = 0, height = 0;
  return !image::Decode(data, bytes.size(), &width, &height).empty();
}

Profile ParseProfile(const json& j) {
  Profile p;
  p.gamertag = j.value("gamertag", "");
  if (names::IsBlockedPlayer(p.gamertag)) p.gamertag = names::kBlockedName;
  p.xuid = ParseXuid(j.value("xuid", json()));
  p.gamerpic = ProfileGamerpic(j).value_or(0);
  p.gamerscore = j.value("gamerscore", 0u);
  p.motto = j.value("motto", "");
  if (const auto z = j.find("zone"); z != j.end() && z->is_string()) p.zone = z->get<std::string>();
  for (const char* key : {"created_at", "created", "account_created_at"}) {
    if (const auto field = j.find(key); field != j.end()) p.created_at = ParseAccountCreation(*field);
    if (p.created_at) break;
  }
  for (const json& platform : j.value("platforms", json::array())) {
    if (platform.is_string()) p.platforms.push_back(platform.get<std::string>());
  }
  return p;
}

// A gamertag (letters, digits, spaces) as a path segment.
std::string PathSegment(const std::string& s) {
  std::string out;
  constexpr char hex[]="0123456789ABCDEF";
  for(unsigned char c:s){
    if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='~')
      out.push_back(char(c));
    else {out.push_back('%');out.push_back(hex[c>>4]);out.push_back(hex[c&15]);}
  }
  return out;
}

std::string ErrorOf(const http::Response& r) {
  if (r.status == 0) return r.error.empty() ? "Can't reach the RexLiveless server." : r.error;
  try {
    const json j = json::parse(r.body);
    if (j.contains("error")) return j["error"].get<std::string>();
  } catch (...) {
  }
  return "The RexLiveless server had a problem (" + std::to_string(r.status) + ").";
}

NotificationKind KindOf(const std::string& kind) {
  if (kind == "invite") return NotificationKind::kInvite;
  if (kind == "crate") return NotificationKind::kCrate;
  if (kind == "blueprint") return NotificationKind::kBlueprint;
  if (kind == "friend_request") return NotificationKind::kFriendRequest;
  if (kind == "friend_accepted") return NotificationKind::kFriendOnline;
  return NotificationKind::kSystem;
}

class ServerBackend final : public Backend {
 public:
  explicit ServerBackend(std::filesystem::path data_dir)
      : account_path_(data_dir / "account.json"),
        gamerpic_dir_(data_dir / "gamerpics"),
        theme_dir_(data_dir / "themes"),
        title_dir_(data_dir / "titles"),
        game_gamerpic_dir_(data_dir / "game_gamerpics"),
        achievement_icon_dir_(data_dir / "achievement_icons") {
    const char* env = std::getenv("REXLIVELESS_SERVER");
    server_url_ = env && *env ? env : kDefaultServer;
    http::ParseUrl(server_url_, &endpoint_);
    sign_in_friends::Shared().ConfigureMail(static_cast<Backend*>(this),
                                              data_dir / "guide-mail-receipts.txt", server_url_);
    LoadAccount();
    // A remembered account is who the player is from the start: titles read
    // the profile at boot, before the Guide's sign-in (SignInRemembered) has
    // been to the server, and one that sees it change afterwards takes it for
    // another player (Nuts & Bolts makes player 1 anew, without its save).
    if (!token_.empty() && remembered_.xuid) {
      me_ = remembered_;
      signed_in_ = true;
      PublishSnapshot();
    }
  }

  void Update(double now) override {
    now_ = now;
    worker_.Pump();
    images_.Pump();
    PumpGameGamerpics();
    if (signed_in_) {
      std::vector<std::string> wanted;
      { auto& store = PublicProfileStore(); std::lock_guard lock(store.mutex); wanted.swap(store.wanted); }
      for (const std::string& tag : wanted)
        worker_.Post(endpoint_, "GET", "/api/users/" + PathSegment(tag), "", token_, [tag](const http::Response& r) {
          if (r.status != 200) return;
          try {
            const Profile found = ParseProfile(json::parse(r.body).at("profile"));
            auto& store = PublicProfileStore();
            std::lock_guard lock(store.mutex);
            store.seen[tag] = found;
          } catch (...) {
          }
        });
    }
    if (!gamerpics_listed_) ListGamerpics();
    if (!themes_listed_) ListThemes();
    if (!titles_listed_) ListTitles();
    if (signed_in_ && !sync_in_flight_ && now - last_sync_ >= kSyncInterval) Sync();
  }

  ~ServerBackend() override { sign_in_friends::Shared().Forget(static_cast<Backend*>(this)); }

  bool signed_in() const override { return signed_in_; }
  uint64_t auth_generation() const override { return auth_generation_; }
  const Profile& me() const override { return me_; }
  std::string remembered_gamertag() const override { return token_.empty() ? "" : remembered_.gamertag; }
  int remembered_gamerpic() const override { return remembered_.gamerpic; }

  void CreateAccount(const std::string& gamertag, const std::string& password, int gamerpic,
                     Callback done) override {
    const auto attempt = ++login_attempt_;
    Post("POST", "/api/account/create", {{"gamertag", gamertag}, {"password", password}, {"gamerpic", gamerpic}},
         [this, attempt, done](const http::Response& r) {
           if (attempt != login_attempt_) return done({false, "The sign-in attempt changed."});
           FinishLogin(r, done);
         });
  }

  void SignIn(const std::string& gamertag, const std::string& password, Callback done) override {
    const auto attempt = ++login_attempt_;
    Post("POST", "/api/account/login", {{"gamertag", gamertag}, {"password", password}},
         [this, attempt, done](const http::Response& r) {
           if (attempt != login_attempt_) return done({false, "The sign-in attempt changed."});
           FinishLogin(r, done);
         });
  }

  void SignInRemembered(Callback done) override {
    if (token_.empty()) return done({false, "No saved account."});
    const auto generation = auth_generation_;
    const auto attempt = ++login_attempt_;
    const auto gamerpic_revision = gamerpic_revision_;
    Post("POST", "/api/sync", SyncBody(), [this, generation, attempt, gamerpic_revision, done](const http::Response& r) {
      if (generation != auth_generation_ || attempt != login_attempt_)
        return done({false, "The remembered account changed."});
      if (r.status == 401) {
        // The remembered account (signed in from the start) is no longer valid.
        if (signed_in_) SignOut();
        else ForgetToken();
        return done({false, "Please sign in again."});
      }
      // Reachable or not, the remembered profile is signed in.
      ++auth_generation_;
      ClearGamerpicRequests();
      achievements_in_flight_ = false;
      me_ = remembered_;
      signed_in_ = true;
      first_sync_ = true;
      sync_in_flight_ = false;  // Any pending periodic sync belongs to the prior auth generation.
      last_sync_ = now_;
      if (r.status != 200 || !ApplySync(r.body, gamerpic_revision == gamerpic_revision_)) { connected_=false; SyncSoon(); }
      PublishSnapshot();
      done({});
    });
  }

  void SignOut() override {
    ++login_attempt_;
    ++auth_generation_;
    ClearGamerpicRequests();
    if (!token_.empty()) Post("POST", "/api/account/logout", json::object(), nullptr);
    ForgetToken();
    signed_in_ = false;
    connected_ = false;
    first_sync_ = true;
    sync_in_flight_ = false;
    me_ = {};
    ResetOwnerState();
    PublishSnapshot();
  }

  void SetGamerpic(int gamerpic, Callback done) override {
    if (!signed_in_) return done({false, "Sign in to save your gamerpic."});
    const auto generation = auth_generation_;
    Post("POST", "/api/profile", {{"gamerpic", gamerpic}}, [this, gamerpic, generation, done](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
      if (r.status != 200 && r.status != 204) return done({false, ErrorOf(r)});
      RememberConfirmedGamerpic(gamerpic);
      done({});
    });
  }

  void SetMotto(const std::string& motto) override {
    if(!SocialReady())return;
    me_.motto = motto;
    PostSocial("/api/profile", {{"motto", motto}}, nullptr);
  }

  void SetZone(const std::string& zone) override {
    if(!SocialReady())return;
    me_.zone = zone;
    PostSocial("/api/profile", {{"zone", zone}}, nullptr);
  }

  const std::vector<Friend>& friends() const override { return friends_; }
  const std::vector<FriendRequest>& friend_requests() const override { return requests_; }

  void SendFriendRequest(const std::string& gamertag, Callback done) override {
    PostSocial("/api/friends/request", {{"gamertag", gamertag}}, [this, done](const http::Response& r) {
      if (r.status != 200) return done({false, ErrorOf(r)});
      SyncSoon();
      done({});
    });
  }

  void AnswerFriendRequest(const std::string& gamertag, bool accept) override {
    if(!SocialReady())return;
    std::erase_if(requests_, [&](const FriendRequest& f) { return f.from.gamertag == gamertag; });
    std::erase_if(notifications_, [&](const Notification& n) {
      return n.kind == NotificationKind::kFriendRequest && n.from == gamertag;
    });
    PostSocial("/api/friends/answer", {{"gamertag", gamertag}, {"accept", accept}},
         [this](const http::Response&) { SyncSoon(); });
  }

  void RemoveFriend(const std::string& gamertag) override {
    if(!SocialReady())return;
    std::erase_if(friends_, [&](const Friend& f) { return f.profile.gamertag == gamertag; });
    PublishSnapshot();
    PostSocial("/api/friends/remove", {{"gamertag", gamertag}}, [this](const http::Response&) { SyncSoon(); });
  }

  void SendInvite(const std::string& gamertag, const std::string& session_id, Callback done) override {
    PostSocial("/api/invites", {{"to", gamertag}, {"session_id", session_id}, {"title_id", title_id_}},
         [done](const http::Response& r) {
           if (done) done(r.status == 200 ? Result{} : Result{false, ErrorOf(r)});
         });
  }

  const std::vector<Notification>& notifications() const override {
    if (!g_messages_friends_only) return notifications_;
    std::vector<Notification> keep;
    for (const auto& n : notifications_)
      if (n.kind != NotificationKind::kMessage || n.from.empty() || HasFriend(n.from)) keep.push_back(n);
    if (!std::ranges::equal(keep, friends_notifications_, {}, &Notification::id, &Notification::id) ||
        !std::ranges::equal(keep, friends_notifications_, {}, &Notification::unread, &Notification::unread))
      friends_notifications_ = std::move(keep);
    return friends_notifications_;
  }

  void MarkRead(uint64_t id) override {
    if(!SocialReady())return;
    for (auto& n : notifications_) {
      if (n.id == id) n.unread = false;
    }
    PostSocial("/api/notifications/read", {{"id", id}}, nullptr);
  }

  void Dismiss(uint64_t id) override {
    if(!SocialReady())return;
    std::erase_if(notifications_, [&](const Notification& n) { return n.id == id; });
    if (id) PostSocial("/api/notifications/dismiss", {{"id", id}}, nullptr);
  }

  void SetTitle(const std::string& title_id, const std::string& presence) override {
    title_id_ = title_id;
    presence_ = presence;
  }

  void ReportAchievements(const std::string& title_id, const std::vector<AchievementRecord>& unlocked) override {
    if (!signed_in_ || !connected_ || achievements_in_flight_) return;
    // Unlocks are stored per install, not per account. The first account
    // signed in here owns everything already unlocked; any other account only
    // gets what was unlocked after it first signed in on this install.
    const int64_t since = AchievementsSince(me_.xuid);
    json list = json::array();
    std::vector<uint32_t> ids;
    for (const auto& a : unlocked) {
      if (reported_.count(a.id)) continue;
      if (a.unlocked < since) {
        reported_.insert(a.id);
        continue;
      }
      list.push_back({{"id", a.id}, {"gamerscore", a.gamerscore}, {"label", a.label}, {"unlocked", a.unlocked}});
      ids.push_back(a.id);
    }
    if (list.empty()) return;
    achievements_in_flight_ = true;
    const auto generation = auth_generation_;
    Post("POST", "/api/achievements", {{"title_id", title_id}, {"achievements", list}},
         [this, ids, generation](const http::Response& r) {
           if (!signed_in_ || generation != auth_generation_) return;
           achievements_in_flight_ = false;
           if (r.status != 200) return;
           reported_.insert(ids.begin(), ids.end());
           try {
             me_.gamerscore = json::parse(r.body).value("gamerscore", me_.gamerscore);
           } catch (...) {
           }
         });
  }

  const std::vector<Message>& messages() const override {
    if (!g_messages_friends_only) return messages_;
    std::vector<Message> keep;
    for (const auto& m : messages_)
      if (HasFriend(m.with) || std::ranges::any_of(messages_, [&](const Message& o) { return o.sent && o.with == m.with; }))
        keep.push_back(m);
    if (!std::ranges::equal(keep, friends_messages_, {}, &Message::id, &Message::id) ||
        !std::ranges::equal(keep, friends_messages_, {}, &Message::unread, &Message::unread))
      friends_messages_ = std::move(keep);
    return friends_messages_;
  }
  bool HasFriend(const std::string& gamertag) const {
    return std::ranges::any_of(friends_, [&](const Friend& f) { return f.profile.gamertag == gamertag; });
  }
  mutable std::vector<Message> friends_messages_;
  mutable std::vector<Notification> friends_notifications_;

  void SendTextMessage(const std::string& gamertag, const std::string& text, Callback done) override {
    PostSocial("/api/messages", {{"to", gamertag}, {"text", text}}, [this, done](const http::Response& r) {
      if (r.status != 200) return done({false, ErrorOf(r)});
      SyncSoon();
      done({});
    });
  }

  void MarkConversationRead(const std::string& gamertag) override {
    if(!SocialReady())return;
    bool any = false;
    for (auto& m : messages_) {
      any |= m.unread && m.with == gamertag;
      if (m.with == gamertag) m.unread = false;
    }
    if (any) PostSocial("/api/messages/read", {{"with", gamertag}}, nullptr);
  }

  std::vector<int> gamerpic_choices() const override {
    std::vector<int> choices;
    for (int i = 0; i < assets::kGamerpicCount; ++i) choices.push_back(i);
    choices.insert(choices.end(), server_gamerpics_.begin(), server_gamerpics_.end());
    return choices;
  }

  void UploadPhoto(std::string png, Callback done) override {
    if (!signed_in_) return done({false, "Sign in to save your gamerpic."});
    const auto generation = auth_generation_;
    worker_.Post(endpoint_, "PUT", "/api/profile/photo", png, token_,
                 [this, png, generation, done](const http::Response& r) {
                   if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
                   if (r.status != 200) return done({false, ErrorOf(r)});
                   std::string note;  // e.g. others see it once an admin trusts the account
                   try {
                     const json j = json::parse(r.body);
                     note = j.value("note", "");
                     const int gamerpic = ProfileGamerpic(j).value_or(-1);
                     if (gamerpic < kFirstServerGamerpic)
                       return done({false, "RexLiveless did not return a saved gamerpic."});
                     gamerpic_png_.Put(gamerpic, png);
                     std::error_code ec;
                     std::filesystem::create_directories(gamerpic_dir_, ec);
                     std::ofstream(gamerpic_dir_ / (std::to_string(gamerpic) + ".png"), std::ios::binary | std::ios::trunc) << png;
                     own_photo_ = gamerpic;
                     RememberConfirmedGamerpic(gamerpic);
                   } catch (...) {
                     SyncSoon();
                     return done({false, "RexLiveless did not return a readable gamerpic."});
                   }
                   done({.note = note});
                 },
                 "image/png");
  }

  // Server gamerpics are kept in <data dir>/gamerpics/<number>.png; a number
  // never changes picture, so the copy there never goes stale.
  std::string ServerGamerpic(int gamerpic) override {
    if (gamerpic < kFirstServerGamerpic) return {};
    if (auto hit = gamerpic_png_.Get(gamerpic)) return std::move(*hit);
    if (gamerpic_requested_.contains(gamerpic)) return {};
    const auto now = std::chrono::steady_clock::now();
    if (const auto retry = gamerpic_retry_.find(gamerpic); retry != gamerpic_retry_.end()) {
      if (now < retry->second) return {};
      gamerpic_retry_.erase(retry);
    }
    const auto path = gamerpic_dir_ / (std::to_string(gamerpic) + ".png");
    if (auto png = picture_cache::ReadBounded(path); !png.empty() && UsableGamerpicPng(png)) {
      gamerpic_png_.Put(gamerpic, png);
      return png;
    }
    // A failed or partial cache must not mask an account's real image.
    // Refetch through the existing authenticated endpoint instead of decoding
    // arbitrary or oversized bytes from disk.
    if (gamerpic_requested_.insert(gamerpic).second) {
      const auto generation = auth_generation_;
      // Signed in: a player's own photo is only theirs to see until an admin
      // trusts them.
      worker_.Post(endpoint_, "GET", "/api/gamerpics/" + std::to_string(gamerpic), "", token_,
                   [this, gamerpic, path, generation](const http::Response& r) {
                     if (generation != auth_generation_) return;
                     gamerpic_requested_.erase(gamerpic);
                     const bool usable=r.status==200 && UsableGamerpicPng(r.body);
#if defined(UNO_ANDROID_PORT)
                     if(signed_in_&&me_.gamerpic==gamerpic){
                       const bool png=r.body.size()>=8 && r.body.compare(1,3,"PNG")==0;
                       const bool jpeg=r.body.size()>=3 && static_cast<unsigned char>(r.body[0])==0xff && static_cast<unsigned char>(r.body[1])==0xd8;
                       SDL_Log("UNO Android own picture fetch: status=%d bytes=%zu png=%d jpeg=%d usable=%d",r.status,r.body.size(),png,jpeg,usable);
                     }
#endif
                     if (!usable) {
                       // Missing or private pictures must not retry disk and network in the
                       // match's portrait pump on every frame or every seat refresh.
                       if (gamerpic_retry_.size() >= 256) gamerpic_retry_.erase(gamerpic_retry_.begin());
                       gamerpic_retry_[gamerpic] = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                       return;
                     }
                     std::error_code ec;
                     std::filesystem::create_directories(gamerpic_dir_, ec);
                     std::ofstream(path, std::ios::binary | std::ios::trunc) << r.body;
                     gamerpic_png_.Put(gamerpic, r.body);
                   });
    }
    return {};
  }

  const std::vector<ServerTheme>& themes() const override { return themes_; }
  bool themes_ready() const override { return !themes_version_.empty(); }
  int theme_quota() const override { return signed_in_ ? theme_quota_ : 0; }

  void SaveTheme(int id, const std::string& name, const std::string& data, bool nsfw,
                 std::function<void(const Result&, int)> done) override {
    json body = {{"name", name}, {"nsfw", nsfw}};
    try {
      body["data"] = json::parse(data);
    } catch (...) {
      return done({false, "That theme couldn't be read."}, 0);
    }
    const auto generation = auth_generation_;
    Post("POST", id ? "/api/themes/" + std::to_string(id) : "/api/themes", body, [this, done, generation](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."}, 0);
      if (r.status != 200) return done({false, ErrorOf(r)}, 0);
      done({}, StoreTheme(r.body));
    });
  }

  void SetThemeImage(int id, std::string image, Callback done) override {
    const std::string path = "/api/themes/" + std::to_string(id) + "/image";
    const auto generation = auth_generation_;
    auto finish = [this, done, generation](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
      if (r.status != 200) return done({false, ErrorOf(r)});
      StoreTheme(r.body);
      done({});
    };
    if (image.empty()) {
      worker_.Post(endpoint_, "DELETE", path, "", token_, finish);
    } else {
      const bool png = image.size() > 4 && image.compare(1, 3, "PNG") == 0;
      worker_.Post(endpoint_, "PUT", path, std::move(image), token_, finish, png ? "image/png" : "image/jpeg");
    }
  }

  void LikeTheme(int id, bool like, Callback done) override {
    const auto generation = auth_generation_;
    Post("POST", "/api/themes/" + std::to_string(id) + "/like", {{"like", like}}, [this, done, generation](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
      if (r.status != 200) return done({false, ErrorOf(r)});
      StoreTheme(r.body);
      done({});
    });
  }

  void SetThemeInUse(int id) override { theme_in_use_ = id; }

  void DeleteTheme(int id, Callback done) override {
    const auto generation = auth_generation_;
    worker_.Post(endpoint_, "DELETE", "/api/themes/" + std::to_string(id), "", token_, [this, id, done, generation](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
      if (r.status != 200) return done({false, ErrorOf(r)});
      std::erase_if(themes_, [id](const ServerTheme& t) { return t.id == id; });
      done({});
    });
  }

  // Kept in <data dir>/themes/<id>_<updated>.img: a change to the theme is a
  // new file.
  std::string ThemeImage(int id, int64_t updated) override {
    const std::string name = std::to_string(id) + "_" + std::to_string(updated);
    if (id <= 0 || updated < 0) return {};
    if (auto hit = theme_images_.Get(name)) return std::move(*hit);
    if (theme_images_requested_.contains(name)) return {};
    const auto now = std::chrono::steady_clock::now();
    if (auto retry=theme_image_retry_.find(name); retry!=theme_image_retry_.end()) {
      if (now<retry->second) return {};
      theme_image_retry_.erase(retry);
    }
    const auto path = theme_dir_ / (name + ".img");
    if (auto bytes=picture_cache::ReadBounded(path,image::kMaxThemeImageBytes);
        !bytes.empty() && image::ThemeImageFits(bytes.data(),bytes.size())) {
      theme_images_.Put(name,bytes);
      return bytes;
    }
    // Theme files are public media, not account requests. Bound the queue
    // and use the existing media worker so gallery scrolling cannot starve sync.
    if (theme_images_requested_.size() >= 24) return {};
    if (theme_images_requested_.insert(name).second) {
      const std::string url = "/api/themes/" + std::to_string(id) + "/image?v=" + std::to_string(updated);
      images_.Post(endpoint_, "GET", url, "", "", [this, name, path](const http::Response& r) {
        theme_images_requested_.erase(name);
        if (r.status != 200 || !image::ThemeImageFits(r.body.data(),r.body.size())) {
          if (theme_image_retry_.size()>=128) theme_image_retry_.erase(theme_image_retry_.begin());
          theme_image_retry_[name]=std::chrono::steady_clock::now()+std::chrono::seconds(15);
          return;
        }
        std::error_code ec;
        std::filesystem::create_directories(theme_dir_, ec);
        // Do not follow a symlink to overwrite an unrelated file.
        const auto status=std::filesystem::symlink_status(path,ec);
        if (ec==std::errc::no_such_file_or_directory || (!ec && (!std::filesystem::exists(status) || std::filesystem::is_regular_file(status)))) {
          std::ofstream(path, std::ios::binary | std::ios::trunc) << r.body;
        }
        theme_images_.Put(name,r.body);
      });
    }
    return {};
  }

  const TitleInfo* title(const std::string& title_id) const override {
    auto it = titles_.find(title_id);
    return it == titles_.end() ? nullptr : &it->second;
  }

  // Kept in <data dir>/titles/<id>_<version>.img, as theme pictures are.
  std::string TitleIcon(const std::string& title_id, int64_t version) override {
    if (!version) return {};
    const std::string name = title_id + "_" + std::to_string(version);
    if (auto it = title_icons_.find(name); it != title_icons_.end()) return it->second;
    const auto path = title_dir_ / (name + ".img");
    if (std::ifstream file(path, std::ios::binary); file) {
      std::string image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      if (!image.empty()) return title_icons_[name] = std::move(image);
    }
    if (title_icons_requested_.insert(name).second) {
      const std::string url = "/api/titles/" + title_id + "/icon?v=" + std::to_string(version);
      worker_.Post(endpoint_, "GET", url, "", "", [this, name, path](const http::Response& r) {
        if (r.status != 200 || r.body.empty()) return;  // not asked again: the icon is gone
        std::error_code ec;
        std::filesystem::create_directories(title_dir_, ec);
        std::ofstream(path, std::ios::binary | std::ios::trunc) << r.body;
        title_icons_[name] = r.body;
      });
    }
    return {};
  }

  void ReportTitleInfo(const std::string& title_id, const std::string& name, uint32_t achievements_total,
                       uint32_t gamerscore_total, const std::map<uint32_t, std::string>& boards) override {
    if (!signed_in_ || !connected_ || title_reported_ == title_id || title_report_in_flight_) return;
    json board_names = json::object();
    for (const auto& [id, board] : boards) board_names[std::to_string(id)] = board;
    title_report_in_flight_ = true;
    Post("POST", "/api/titles/" + title_id + "/report",
         {{"name", name}, {"achievements_total", achievements_total}, {"gamerscore_total", gamerscore_total},
          {"boards", board_names}},
         [this, title_id](const http::Response& r) {
           title_report_in_flight_ = false;
           if (r.status != 200) return;
           title_reported_ = title_id;
           try {
             const TitleInfo t = ParseTitle(json::parse(r.body).at("title"));
             titles_[t.title_id] = t;
           } catch (...) {
           }
         });
  }

  void PlayerGames(const std::string& gamertag, std::function<void(const Result&, std::vector<PlayedGame>)> done) override {
    worker_.Post(endpoint_, "GET", "/api/users/" + PathSegment(gamertag) + "/games", "", token_, [done](const http::Response& r) {
      if (r.status != 200) return done({false, ErrorOf(r)}, {});
      std::vector<PlayedGame> games;
      try {
        for (const json& g : json::parse(r.body).value("games", json::array())) {
          games.push_back({.title_id = g.value("title_id", ""),
                           .name = g.value("name", ""),
                           .icon = g.value("icon", int64_t(0)),
                           .last_played = g.value("last_played", int64_t(0)),
                           .achievements = g.value("achievements", 0u),
                           .achievements_total = g.value("achievements_total", 0u),
                           .gamerscore = g.value("gamerscore", 0u),
                           .gamerscore_total = g.value("gamerscore_total", 0u)});
        }
      } catch (...) {
        return done({false, "The server's answer couldn't be read."}, {});
      }
      done({}, std::move(games));
    });
  }

  void PlayerGame(const std::string& gamertag, const std::string& title_id,
                  std::function<void(const Result&, PlayedGameDetail)> done) override {
    const std::string path = "/api/users/" + PathSegment(gamertag) + "/games/" + title_id;
    worker_.Post(endpoint_, "GET", path, "", token_, [done](const http::Response& r) {
      if (r.status != 200) return done({false, ErrorOf(r)}, {});
      PlayedGameDetail detail;
      try {
        const json j = json::parse(r.body);
        for (const json& a : j.value("achievements", json::array())) {
          detail.achievements.push_back({a.value("id", 0u), a.value("gamerscore", 0u), a.value("label", ""),
                                         a.value("unlocked", int64_t(0)), a.value("icon", int64_t(0))});
        }
        for (const json& b : j.value("boards", json::array())) {
          detail.boards.push_back({b.value("id", 0u), b.value("name", ""), b.value("rank", 0u), b.value("total", 0u),
                                   b.value("rating", 0.0)});
        }
      } catch (...) {
        return done({false, "The server's answer couldn't be read."}, {});
      }
      done({}, std::move(detail));
    });
  }

  const std::vector<GamerpicGame>* gamerpic_games(std::string* error) override {
    if (error) *error = gamerpic_games_error_;
    if (gamerpic_games_ready_) return &gamerpic_games_;
    // Asked again a while after a failure.
    if (!gamerpic_games_in_flight_ && signed_in_ && now_ - gamerpic_games_failed_at_ >= 15.0) {
      gamerpic_games_in_flight_ = true;
      worker_.Post(endpoint_, "GET", "/api/gamerpic-catalog", "", token_, [this](const http::Response& r) {
        gamerpic_games_in_flight_ = false;
        try {
          if (r.status != 200) throw std::runtime_error(ErrorOf(r));
          std::vector<GamerpicGame> games;
          for (const json& g : json::parse(r.body).value("titles", json::array())) {
            games.push_back({g.value("id", ""), g.value("name", ""), g.value("count", 0)});
          }
          gamerpic_games_ = std::move(games);
          gamerpic_games_ready_ = true;
          gamerpic_games_error_.clear();
        } catch (const std::exception& e) {
          gamerpic_games_failed_at_ = now_;
          gamerpic_games_error_ = e.what();
        }
      });
    }
    return nullptr;
  }

  void GameGamerpics(const std::string& title_id,
                     std::function<void(const Result&, std::vector<std::string>)> done) override {
    worker_.Post(endpoint_, "GET", "/api/gamerpic-catalog/" + title_id, "", token_, [done](const http::Response& r) {
      if (r.status != 200) return done({false, ErrorOf(r)}, {});
      std::vector<std::string> ids;
      try {
        for (const json& id : json::parse(r.body).value("ids", json::array())) ids.push_back(id.get<std::string>());
      } catch (...) {
        return done({false, "The server's answer couldn't be read."}, {});
      }
      done({}, std::move(ids));
    });
  }

  // From the archive's CDN, kept in <data dir>/game_gamerpics/<title>_<id>.png
  // (a picture there never changes).
  std::string GameGamerpicImage(const std::string& title_id, const std::string& id, bool* missing, bool fetch) override {
    if (!picture_cache::SafeArchiveName(title_id,id)) {
      if(missing)*missing=true;
      return {};
    }
    const std::string name = title_id + "_" + id;
    if (missing) *missing = game_gamerpic_missing_.count(name) > 0;
    if (auto hit = game_gamerpic_png_.Get(name)) return std::move(*hit);
    if (game_gamerpic_requested_.count(name)) return {};
    const auto path = game_gamerpic_dir_ / (name + ".png");
    // Avoid probing the disk every render for an uncached visible grid tile.
    if (const auto it=game_gamerpic_disk_retry_.find(name);
        it==game_gamerpic_disk_retry_.end()||now_>=it->second) {
      if (game_gamerpic_disk_retry_.size()>=512)
        game_gamerpic_disk_retry_.erase(game_gamerpic_disk_retry_.begin());
      game_gamerpic_disk_retry_[name]=now_+1.0;
      if (auto png=picture_cache::ReadBounded(path);!png.empty()&&UsableGamerpicPng(png)){
        game_gamerpic_png_.Put(name,png);return png;
      }
    }
    if (!fetch || game_gamerpic_missing_.count(name) || game_gamerpic_requested_.count(name)) return {};
    if (auto it = game_gamerpic_retry_at_.find(name); it != game_gamerpic_retry_at_.end() && now_ < it->second) return {};
    // Wanted (PumpGameGamerpics sends for it).
    game_gamerpic_wanted_[name] = {title_id, id, now_};
    return {};
  }

  void SetGameGamerpic(const std::string& title_id, const std::string& id, Callback done) override {
    if (!signed_in_) return done({false, "Sign in to save your gamerpic."});
    const auto generation = auth_generation_;
    Post("POST", "/api/profile/game-gamerpic", {{"title_id", title_id}, {"id", id}}, [this, generation, done](const http::Response& r) {
      if (!signed_in_ || generation != auth_generation_) return done({false, "The signed-in account changed."});
      if (r.status != 200) return done({false, ErrorOf(r)});
      int gamerpic = -1;
      try {
        const json body = json::parse(r.body);
        const auto& profile = body.contains("profile") ? body.at("profile") : body;
        gamerpic = ProfileGamerpic(profile).value_or(-1);
      } catch (...) {
      }
      if (gamerpic < 0) {
        SyncSoon();
        return done({false, "RexLiveless did not return a saved gamerpic. Your profile will refresh."});
      }
      RememberConfirmedGamerpic(gamerpic);
      done({});
    });
  }

  bool is_admin() const override { return signed_in_ && is_admin_; }

  void AchievementIconIds(const std::string& title_id,
                          std::function<void(const Result&, std::vector<uint32_t>)> done) override {
    worker_.Post(endpoint_, "GET", "/api/titles/" + title_id + "/achievement-icons", "", "",
                 [done](const http::Response& r) {
                   if (r.status != 200) return done({false, ErrorOf(r)}, {});
                   std::vector<uint32_t> ids;
                   try {
                     for (const auto& [id, version] : json::parse(r.body).value("icons", json::object()).items()) {
                       ids.push_back(uint32_t(std::strtoul(id.c_str(), nullptr, 10)));
                     }
                   } catch (...) {
                     return done({false, "The server's answer couldn't be read."}, {});
                   }
                   done({}, std::move(ids));
                 });
  }

  void UploadAchievementIcon(const std::string& title_id, uint32_t id, std::string image, Callback done) override {
    const bool png = image.size() > 4 && image.compare(1, 3, "PNG") == 0;
    worker_.Post(endpoint_, "PUT", "/api/titles/" + title_id + "/achievements/" + std::to_string(id) + "/icon",
                 std::move(image), token_,
                 [done](const http::Response& r) {
                   if (done) done(r.status == 200 ? Result{} : Result{false, ErrorOf(r)});
                 },
                 png ? "image/png" : "image/jpeg");
  }

  // Kept in <data dir>/achievement_icons/<title>_<id>_<version>.img.
  std::string AchievementIconImage(const std::string& title_id, uint32_t id, int64_t version) override {
    if (!version) return {};
    const std::string name = title_id + "_" + std::to_string(id) + "_" + std::to_string(version);
    if (auto it = achievement_icons_.find(name); it != achievement_icons_.end()) return it->second;
    const auto path = achievement_icon_dir_ / (name + ".img");
    if (std::ifstream file(path, std::ios::binary); file) {
      std::string image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      if (!image.empty()) return achievement_icons_[name] = std::move(image);
    }
    if (achievement_icons_requested_.insert(name).second) {
      const std::string url = "/api/titles/" + title_id + "/achievements/" + std::to_string(id) + "/icon?v=" +
                              std::to_string(version);
      images_.Post(endpoint_, "GET", url, "", "", [this, name, path](const http::Response& r) {
        if (r.status != 200 || r.body.empty()) return;  // not asked again: the icon is gone
        std::error_code ec;
        std::filesystem::create_directories(achievement_icon_dir_, ec);
        std::ofstream(path, std::ios::binary | std::ios::trunc) << r.body;
        achievement_icons_[name] = r.body;
      });
    }
    return {};
  }

  bool connected() const override { return connected_; }
  std::string server_name() const override { return "RexLiveless (" + endpoint_.host + ":" + std::to_string(endpoint_.port) + ")"; }
  std::string unofficial_server() const override {
    // By host, so REXLIVELESS_SERVER naming the real server another way
    // (a trailing slash, its port) doesn't count.
    std::string host = endpoint_.host;
    std::transform(host.begin(), host.end(), host.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return host == kDefaultHost ? "" : endpoint_.host + ":" + std::to_string(endpoint_.port);
  }

  AccountIdentity Identity() const override {
    std::lock_guard lock(snapshot_mutex_);
    return {snapshot_.signed_in,snapshot_.connected,snapshot_.me.xuid,snapshot_generation_};
  }
  AccountDisplay Display() const override {
    std::lock_guard lock(snapshot_mutex_);
    if(!snapshot_.signed_in || !snapshot_.me.xuid) return {};
    return {{snapshot_.signed_in,snapshot_.connected,snapshot_.me.xuid,snapshot_generation_},
            snapshot_.me.gamerpic,snapshot_.me.gamertag};
  }
  bool HasFriend(AccountIdentity expected,uint64_t friend_xuid) const override {
    std::lock_guard lock(snapshot_mutex_);
    if(!snapshot_.signed_in || !expected.signed_in || !expected.xuid || !friend_xuid ||
       expected.xuid!=snapshot_.me.xuid || expected.generation!=snapshot_generation_) return false;
    return std::any_of(snapshot_.friends.begin(),snapshot_.friends.end(),[&](const Friend& f){return f.profile.xuid==friend_xuid;});
  }
  bool MatchesSessionOwner(const session_scope::Owner& owner) const override {
    std::lock_guard lock(snapshot_mutex_);
    return owner.Matches(snapshot_);
  }
  LiveSnapshot Snapshot() const override {
    std::lock_guard lock(snapshot_mutex_);
    return snapshot_;
  }

 private:
  void Post(const std::string& method, const std::string& path, const json& body,
            std::function<void(const http::Response&)> done) {
    worker_.Post(endpoint_, method, path, body.dump(), token_, std::move(done));
  }

  bool SocialReady()const {return signed_in_ && me_.xuid && !token_.empty();}
  void PostSocial(const std::string& path,const json& body,
                  std::function<void(const http::Response&)> done){
    if(!SocialReady()){
      if(done)done(http::Response{.error="Sign in to RexLiveless first."});
      return;
    }
    const auto owner=me_.xuid,generation=auth_generation_;
    // Post captures this account's existing token. A stale completion may
    // never mutate the replacement account or report success in its Guide.
    Post("POST",path,body,[this,owner,generation,done=std::move(done)](const http::Response& response){
      if(!SocialReady()||me_.xuid!=owner||auth_generation_!=generation)return;
      if(done)done(response);
    });
  }

  // SetTitle's presence is the game's name (for now).
  json SyncBody() const {
    return {{"presence", presence_},
            {"title_id", title_id_},
            {"title_name", presence_},
            {"theme_id", theme_in_use_},
            {"platform", ThisPlatform()}};
  }

  void Sync() {
    sync_in_flight_ = true;
    const auto generation = auth_generation_;
    const auto gamerpic_revision = gamerpic_revision_;
    Post("POST", "/api/sync", SyncBody(), [this, generation, gamerpic_revision](const http::Response& r) {
      if (generation != auth_generation_) return;
      sync_in_flight_ = false;
      last_sync_ = now_;
      if (r.status == 401 && signed_in_) {
        SignOut();
        if (on_notification) on_notification({.text = "You were signed out. Please sign in again."});
        return;
      }
      const bool good = r.status == 200 && ApplySync(r.body, gamerpic_revision == gamerpic_revision_);
      if (!good) {
        ++failed_syncs_;
        REXSYS_WARN("RexLiveless: sync failed ({} {}), {} in a row", r.status, r.error, failed_syncs_);
        if (connected_ && failed_syncs_ >= kSyncFailuresBeforeLost) {
          if (on_notification) on_notification({.text = "Lost connection to RexLiveless."});
          connected_ = false;
          PublishSnapshot();
        }
        // Try again soon rather than a full interval later.
        last_sync_ = now_ - kSyncInterval + 1.0;
        return;
      }
      failed_syncs_ = 0;
    });
  }

  void SyncSoon() { last_sync_ = now_ - kSyncInterval + 0.2; }

  void ResetOwnerState() {
    connected_ = false;
    sync_in_flight_ = false;
    achievements_in_flight_ = false;
    first_sync_ = true;
    friends_.clear();
    requests_.clear();
    notifications_.clear();
    messages_.clear();
    newest_notification_ = 0;
    newest_message_ = 0;
    own_photo_ = 0;
    theme_quota_ = 0;
    is_admin_ = false;
    themes_.clear();
    themes_version_.clear();
    themes_listed_ = false;
    theme_catalogue_retry_.Succeeded();
    theme_in_use_ = 0;
    public_ip_.clear();
    xts_port_ = relay_port_ = 0;
    relay_key_.clear();
    failed_syncs_ = 0;
    reported_.clear();
  }

  void ClearGamerpicRequests() {
    gamerpic_requested_.clear();
    gamerpic_retry_.clear();
  }

  void RememberConfirmedGamerpic(int gamerpic) {
    ++gamerpic_revision_;
    me_.gamerpic = remembered_.gamerpic = gamerpic;
    SaveAccount();
    PublishSnapshot();
    SyncSoon();
  }

  void FinishLogin(const http::Response& r, const Callback& done) {
    if (r.status != 200) return done({false, ErrorOf(r)});
    try {
      const json j = json::parse(r.body);
      const auto& profile = j.at("profile");
      auto next_token = j.at("token").get<std::string>();
      auto next_profile = ParseProfile(profile);
      if (next_token.empty() || !next_profile.xuid)
        return done({false, "RexLiveless did not return a valid account."});
      next_profile.gamerpic = LoginGamerpic(profile, next_profile.xuid, remembered_);
      if (next_profile.xuid != me_.xuid || !signed_in_) ResetOwnerState();
      token_ = std::move(next_token);
      me_ = std::move(next_profile);
    } catch (...) {
      return done({false, "The RexLiveless server sent a bad answer."});
    }
    remembered_ = me_;
    SaveAccount();
    ++auth_generation_;
    ClearGamerpicRequests();
    achievements_in_flight_ = false;
    signed_in_ = true;
    first_sync_ = true;
    reported_.clear();
    PublishSnapshot();
    Sync();
    done({});
  }

  bool ApplySync(const std::string& body, bool accept_gamerpic = true) {
    json j;
    try {
      j = json::parse(body);
    } catch (...) {
      return false;
    }
    if (!signed_in_ || !sync_owner::SameAccountEnvelope(j, me_.xuid)) return false;
    uint64_t friends_roster_xuid = 0;
    const bool was_connected = connected_;
    connected_ = true;
    if (!was_connected && !first_sync_ && on_notification) {
      on_notification({.text = "Connected to RexLiveless."});
    }
    if (j.contains("me")) {
      const auto server_profile = ParseProfile(j["me"]);
      if (server_profile.xuid && server_profile.xuid == me_.xuid) {
        friends_roster_xuid = server_profile.xuid;
        const Profile previous = me_;
        const int previous_gamerpic = previous.gamerpic;
        me_ = server_profile;
        if (!me_.created_at) me_.created_at = previous.created_at;
        if (me_.gamertag.empty()) me_.gamertag=previous.gamertag;
        if (!j["me"].contains("motto")) me_.motto=previous.motto;
        if (!j["me"].contains("gamerscore")) me_.gamerscore=previous.gamerscore;
        if (!j["me"].contains("platforms")) me_.platforms=previous.platforms;
        if (!accept_gamerpic || !ProfileGamerpic(j["me"])) me_.gamerpic = previous_gamerpic;
        if (me_.gamerpic != previous_gamerpic) gamerpic_retry_.erase(me_.gamerpic);
      }
      if (me_.gamertag != remembered_.gamertag || me_.gamerpic != remembered_.gamerpic ||
          me_.created_at != remembered_.created_at) {
        remembered_ = me_;
        SaveAccount();
      }
    }
    public_ip_ = j.value("public_ip", "");
    xts_port_ = j.value("xts_port", uint16_t(0));
    relay_port_ = j.value("relay_port", uint16_t(0));
    relay_key_ = j.value("relay_key", "");

    std::vector<Friend> friends;
    for (const json& f : j.value("friends", json::array())) {
      Friend fr;
      fr.profile = ParseProfile(f);
      fr.online = f.value("online", false);
      fr.status = f.value("presence", "");
      fr.title_id = f.value("title_id", "");
      fr.last_seen = f.value("last_seen", int64_t(0));
      if (fr.status.empty() && fr.online) fr.status = "Online";
      if (!first_sync_ && fr.online && on_notification) {
        auto old = std::find_if(friends_.begin(), friends_.end(),
                                [&](const Friend& o) { return o.profile.xuid == fr.profile.xuid; });
        if (old != friends_.end() && !old->online) {
          on_notification({.kind = NotificationKind::kFriendOnline,
                           .from = fr.profile.gamertag,
                           .from_xuid = fr.profile.xuid,
                           .from_gamerpic = fr.profile.gamerpic,
                           .text = "is now online"});
        }
      }
      friends.push_back(std::move(fr));
    }
    if (j.contains("friends")) friends_ = std::move(friends);

    if (j.contains("requests")) requests_.clear();
    for (const json& r : j.value("requests", json::array())) {
      requests_.push_back({ParseProfile(r), r.value("time", int64_t(0))});
    }

    std::vector<Notification> notifications;
    uint64_t newest = newest_notification_;
    for (const json& n : j.value("notifications", json::array())) {
      Notification note;
      note.id = n.value("id", uint64_t(0));
      note.kind = KindOf(n.value("kind", ""));
      note.from = n.value("from", "");
      note.from_xuid = ParseXuid(n.value("from_xuid", json()));
      note.from_gamerpic = n.value("from_gamerpic", 0);
      note.text = n.value("text", "");
      note.time = n.value("time", int64_t(0));
      note.unread = n.value("unread", true);
      if (n.contains("data") && n["data"].is_object()) note.session_id = n["data"].value("session_id", "");
      // Inbox messages have an authoritative inbox ID; notification IDs
      // are unrelated and would otherwise duplicate mail toasts.
      if (note.kind != NotificationKind::kMessage && note.id > newest_notification_ &&
          !first_sync_ && on_notification) on_notification(note);
      newest = std::max(newest, note.id);
      notifications.push_back(std::move(note));
    }
    if (j.contains("notifications")) notifications_ = std::move(notifications);
    newest_notification_ = newest;

    std::vector<Message> messages;
    std::vector<Notification> live_mail;
    const sign_in_friends::Identity mail_identity{me_.xuid, auth_generation_};
    const bool notify_live_messages = signed_in_ && friends_roster_xuid == me_.xuid &&
        sign_in_friends::Shared().HasMailBaseline(static_cast<Backend*>(this), mail_identity);
    uint64_t newest_message = newest_message_;
    for (const json& m : j.value("messages", json::array())) {
      Message msg;
      msg.id = m.value("id", uint64_t(0));
      msg.with = m.value("with", "");
      msg.with_gamerpic = m.value("with_gamerpic", 0);
      msg.sent = m.value("sent", false);
      msg.text = m.value("text", "");
      msg.time = m.value("time", int64_t(0));
      msg.unread = m.value("unread", false);
      if (notify_live_messages && msg.id > newest_message_ && !msg.sent && msg.unread && on_notification) {
        live_mail.push_back({.id = msg.id, .kind = NotificationKind::kMessage, .from = msg.with});
      }
      newest_message = std::max(newest_message, msg.id);
      messages.push_back(std::move(msg));
    }
    if (j.contains("messages")) messages_ = std::move(messages);
    newest_message_ = newest_message;
    own_photo_ = j.value("photo", own_photo_);
    theme_quota_ = j.value("theme_quota", 0);
    is_admin_ = j.value("admin", false);
    if (j.value("themes_version", themes_version_) != themes_version_ && !themes_in_flight_) ListThemes();
    if (j.value("titles_version", titles_version_) != titles_version_ && !titles_in_flight_) ListTitles();
    ApplyGamerpicList(j);
    first_sync_ = false;
    PublishSnapshot();
    const auto roster = j.find("friends");
    if (signed_in_ && !token_.empty()) {
      sign_in_friends::Shared().Observe(static_cast<Backend*>(this), {me_.xuid, auth_generation_},
                                        friends_roster_xuid, roster != j.end() && roster->is_array(),
                                        friends_);
      const auto inbox = j.find("messages");
      sign_in_friends::Shared().ObserveMail(static_cast<Backend*>(this), mail_identity,
                                            friends_roster_xuid, inbox != j.end() && inbox->is_array(),
                                            messages_);
    }
    if (on_notification)
      for (const auto& notice : live_mail) on_notification(notice);
    return true;
  }

  void ListThemes() {
    if(themes_in_flight_||!theme_catalogue_retry_.Ready(now_))return;
    themes_listed_ = true;
    themes_in_flight_ = true;
    const auto generation=auth_generation_;
    // Signed in, it says which this player likes.
    worker_.Post(endpoint_, "GET", "/api/themes", "", token_, [this,generation](const http::Response& r) {
      themes_in_flight_ = false;
      if(generation!=auth_generation_){themes_listed_=false;theme_catalogue_retry_.Succeeded();return;}
      try {
        if(r.status!=200)throw std::runtime_error("Theme catalogue unavailable");
        const json j = json::parse(r.body);
        if(!j.contains("themes")||!j["themes"].is_array())throw std::runtime_error("Invalid theme catalogue");
        std::vector<ServerTheme> themes;
        for (const json& t : j["themes"]) themes.push_back(ParseTheme(t));
        auto version=j.value("version", "");
        themes_ = std::move(themes);
        themes_version_ = std::move(version);
        theme_catalogue_retry_.Succeeded();
      } catch (...) {
        themes_listed_=false;
        theme_catalogue_retry_.Failed(now_);
      }
    });
  }

  // Sends for the wanted game gamerpics, newest first, a couple at a time: a
  // long list scrolled past wants a picture per row for a moment, and only
  // the ones still on screen are worth the wait.
  void PumpGameGamerpics() {
    constexpr int kAtOnce = 2;
    constexpr double kForgetAfter = 0.5;  // seconds not asked for: off screen
    std::erase_if(game_gamerpic_wanted_, [this](const auto& w) { return now_ - w.second.asked > kForgetAfter; });
    while (game_gamerpics_in_flight_ < kAtOnce && !game_gamerpic_wanted_.empty()) {
      auto newest = std::max_element(game_gamerpic_wanted_.begin(), game_gamerpic_wanted_.end(),
                                     [](const auto& a, const auto& b) { return a.second.asked < b.second.asked; });
      const std::string name = newest->first;
      const WantedGamerpic want = newest->second;
      game_gamerpic_wanted_.erase(newest);
      game_gamerpic_requested_.insert(name);
      ++game_gamerpics_in_flight_;
      const auto path = game_gamerpic_dir_ / (name + ".png");
      static const http::Endpoint kCdn{"assets.xboxgamer.pics", 443, true};
      images_.Post(kCdn, "GET", "/titles/" + want.title_id + "/" + want.id + ".png", "", "",
                   [this, name, path](const http::Response& r) {
                     --game_gamerpics_in_flight_;
                     game_gamerpic_requested_.erase(name);
                     if (r.status != 200 || !UsableGamerpicPng(r.body)) {
                       // Not there: never. Otherwise (no connection...) again in a while.
                       if (r.status == 404) game_gamerpic_missing_.insert(name);
                       else game_gamerpic_retry_at_[name] = now_ + 15.0;
                       return;
                     }
                     std::error_code ec;
                     std::filesystem::create_directories(game_gamerpic_dir_, ec);
                     std::ofstream(path, std::ios::binary | std::ios::trunc) << r.body;
                     game_gamerpic_png_.Put(name, r.body);
                   });
    }
  }

  void ListTitles() {
    if(titles_in_flight_||!title_catalogue_retry_.Ready(now_))return;
    titles_listed_ = true;
    titles_in_flight_ = true;
    worker_.Post(endpoint_, "GET", "/api/titles", "", "", [this](const http::Response& r) {
      titles_in_flight_ = false;
      try {
        if(r.status!=200)throw std::runtime_error("Title catalogue unavailable");
        const json j = json::parse(r.body);
        if(!j.contains("titles")||!j["titles"].is_array())throw std::runtime_error("Invalid title catalogue");
        std::map<std::string, TitleInfo> titles;
        for (const json& t : j["titles"]) {
          TitleInfo info = ParseTitle(t);
          titles[info.title_id] = std::move(info);
        }
        auto version=j.value("version", "");
        titles_ = std::move(titles);
        titles_version_ = std::move(version);
        title_catalogue_retry_.Succeeded();
      } catch (...) {
        titles_listed_=false;
        title_catalogue_retry_.Failed(now_);
      }
    });
  }

  static TitleInfo ParseTitle(const json& t) {
    TitleInfo info;
    info.title_id = t.value("title_id", "");
    info.name = t.value("name", "");
    info.icon = t.value("icon", int64_t(0));
    for (const auto& [id, name] : t.value("boards", json::object()).items()) {
      if (name.is_string()) info.boards[uint32_t(std::strtoul(id.c_str(), nullptr, 10))] = name.get<std::string>();
    }
    for (const json& id : t.value("hidden_boards", json::array())) {
      if (id.is_number_unsigned()) info.hidden_boards.push_back(id.get<uint32_t>());
    }
    info.achievements_total = t.value("achievements_total", 0u);
    info.gamerscore_total = t.value("gamerscore_total", 0u);
    return info;
  }

  static ServerTheme ParseTheme(const json& t) {
    ServerTheme theme;
    theme.id = t.value("id", 0);
    theme.name = t.value("name", "");
    theme.author = t.value("author", "");
    theme.author_xuid = ParseXuid(t.value("author_xuid", json()));
    theme.data = t.value("data", json::object()).dump();
    theme.has_image = t.value("has_image", false);
    theme.nsfw = t.value("nsfw", false);
    theme.likes = t.value("likes", 0);
    theme.users = t.value("users", 0);
    theme.liked = t.value("liked", false);
    theme.created = t.value("created", int64_t(0));
    theme.updated = t.value("updated", int64_t(0));
    return theme;
  }

  // A theme the server sent back after a change, into the list; its id.
  int StoreTheme(const std::string& body) {
    try {
      const ServerTheme theme = ParseTheme(json::parse(body).at("theme"));
      auto it = std::find_if(themes_.begin(), themes_.end(), [&](const ServerTheme& t) { return t.id == theme.id; });
      if (it != themes_.end()) *it = theme;
      else themes_.insert(themes_.begin(), theme);
      return theme.id;
    } catch (...) {
      return 0;
    }
  }

  void ListGamerpics() {
    if(gamerpics_in_flight_||!gamerpic_catalogue_retry_.Ready(now_))return;
    gamerpics_listed_ = true;
    gamerpics_in_flight_=true;
    worker_.Post(endpoint_, "GET", "/api/gamerpics", "", "", [this](const http::Response& r) {
      gamerpics_in_flight_=false;
      try {
        if(r.status!=200||!ApplyGamerpicList(json::parse(r.body)))throw std::runtime_error("Gamerpic catalogue unavailable");
      } catch (...) {
        gamerpics_listed_=false;
        gamerpic_catalogue_retry_.Failed(now_);
      }
    });
  }

  bool ApplyGamerpicList(const json& j) {
    if (!j.contains("gamerpics") || !j["gamerpics"].is_array()) return false;
    std::vector<int> next;
    std::set<int> seen;
    for (const json& g : j["gamerpics"]) {
      const int n=ProfileGamerpic(g).value_or(0);
      if (n>=kFirstServerGamerpic&&seen.insert(n).second)next.push_back(n);
    }
    server_gamerpics_=std::move(next);
    gamerpics_listed_=true;
    gamerpic_catalogue_retry_.Succeeded();
    return true;
  }

  void PublishSnapshot() {
    std::lock_guard lock(snapshot_mutex_);
    snapshot_generation_ = auth_generation_;
    snapshot_.signed_in = signed_in_;
    snapshot_.connected = connected_;
    snapshot_.me = me_;
    snapshot_.friends = friends_;
    snapshot_.public_ip = public_ip_;
    snapshot_.token = token_;
    snapshot_.server_host = endpoint_.host;
    snapshot_.server_port = endpoint_.port;
    snapshot_.server_tls = endpoint_.tls;
    snapshot_.xts_port = xts_port_;
    snapshot_.relay_port = relay_port_;
    snapshot_.relay_key = relay_key_;
  }

  void LoadAccount() {
    std::ifstream file(account_path_);
    if (!file) {
      REXSYS_INFO("RexLiveless: no saved account at {}", PathUtf8(account_path_));
      return;
    }
    try {
      const json j = json::parse(file);
      // The remembered profile and token are both bound to their issuing
      // server. Parse all fields before assigning any live state.
      if (j.value("server", "") != server_url_) return;
      auto next_token = j.value("token", "");
      Profile next;
      next.gamertag = j.value("gamertag", "");
      next.xuid = ParseXuid(j.value("xuid", json()));
      next.gamerpic = ProfileGamerpic(j).value_or(0);
      next.created_at = ParseAccountCreation(j.value("created_at", json()));
      if (!next.xuid) next_token.clear();
      remembered_ = std::move(next);
      token_ = std::move(next_token);
    } catch (...) {
      REXSYS_WARN("RexLiveless: {} is not valid JSON", PathUtf8(account_path_));
      return;
    }
    REXSYS_INFO("RexLiveless: saved account {} at {} ({})", remembered_.gamertag, PathUtf8(account_path_),
                 token_.empty() ? "signed out" : "signed in");
  }

  // Written whole to account.json.tmp, then moved over account.json, so a
  // failed or cut-short write never leaves half a file. A failure is logged:
  // without the file the player has to sign in again next time.
  void SaveAccount() {
    std::error_code ec;
    std::filesystem::create_directories(account_path_.parent_path(), ec);
    if (ec) {
      REXSYS_WARN("RexLiveless: can't create {} to save the account: {}", PathUtf8(account_path_.parent_path()),
                   ec.message());
      return;
    }
    char xuid[17];
    std::snprintf(xuid, sizeof(xuid), "%016llX", static_cast<unsigned long long>(remembered_.xuid));
    const json j = {{"server", server_url_},
                    {"token", token_},
                    {"gamertag", remembered_.gamertag},
                    {"xuid", xuid},
                    {"gamerpic", remembered_.gamerpic},
                    {"created_at", remembered_.created_at}};
    std::filesystem::path temp = account_path_;
    temp += ".tmp";
    {
      std::ofstream file(temp, std::ios::trunc);
      if (!file) {
        REXSYS_WARN("RexLiveless: can't write {}: {}", PathUtf8(temp), std::strerror(errno));
        return;
      }
      file << j.dump(2);
      file.close();
      if (!file) {
        REXSYS_WARN("RexLiveless: couldn't finish writing {}", PathUtf8(temp));
        std::filesystem::remove(temp, ec);
        return;
      }
    }
    std::filesystem::rename(temp, account_path_, ec);
    if (ec) {
      REXSYS_WARN("RexLiveless: can't save the account to {}: {}", PathUtf8(account_path_), ec.message());
      std::filesystem::remove(temp, ec);
      return;
    }
    REXSYS_INFO("RexLiveless: saved the account to {}", PathUtf8(account_path_));
  }

  void ForgetToken() {
    token_.clear();
    SaveAccount();
  }

  // <data dir>/achievements.json: {"owner": xuid, "accounts": {xuid: first sign-in}}.
  // Returns the earliest unlock time that counts for this account (0 = all).
  int64_t AchievementsSince(uint64_t xuid) {
    if (!xuid) return INT64_MAX;
    if (xuid == since_xuid_) return since_;
    since_xuid_ = xuid;
    since_ = ReadAchievementsSince(xuid);
    return since_;
  }

  int64_t ReadAchievementsSince(uint64_t xuid) {
    char key[17];
    std::snprintf(key, sizeof(key), "%016llX", static_cast<unsigned long long>(xuid));
    const auto path = account_path_.parent_path() / "achievements.json";
    json j = json::object();
    if (std::ifstream file(path); file) {
      try {
        j = json::parse(file);
      } catch (...) {
        j = json::object();
      }
    }
    bool changed = false;
    if (!j.contains("owner") || !j["owner"].is_string()) {
      j["owner"] = key;
      changed = true;
    }
    if (!j.contains("accounts") || !j["accounts"].is_object()) j["accounts"] = json::object();
    if (!j["accounts"].contains(key)) {
      j["accounts"][key] = int64_t(std::time(nullptr));
      changed = true;
    }
    if (changed) std::ofstream(path, std::ios::trunc) << j.dump(2);
    if (j["owner"].get<std::string>() == key) return 0;
    return j["accounts"][key].get<int64_t>();
  }

  std::filesystem::path account_path_;
  std::filesystem::path gamerpic_dir_;
  std::filesystem::path theme_dir_;
  std::filesystem::path title_dir_;
  std::filesystem::path game_gamerpic_dir_;
  std::filesystem::path achievement_icon_dir_;
  std::string server_url_;
  http::Endpoint endpoint_;
  http::Worker worker_;
  http::Worker images_;  // game gamerpics from the archive's CDN, apart from the server's requests

  std::string token_;
  Profile remembered_;
  Profile me_;
  uint64_t auth_generation_ = 1;
  uint64_t login_attempt_ = 0;
  uint64_t gamerpic_revision_ = 0;
  bool signed_in_ = false;
  bool connected_ = false;
  bool first_sync_ = true;
  bool sync_in_flight_ = false;
  bool achievements_in_flight_ = false;
  double now_ = 0.0;
  double last_sync_ = -100.0;
  uint64_t newest_notification_ = 0;
  uint64_t newest_message_ = 0;
  int failed_syncs_ = 0;
  std::vector<Message> messages_;
  std::vector<int> server_gamerpics_;
  int own_photo_ = 0;  // the account's uploaded photo, 0 if none
  bool gamerpics_listed_ = false;
  bool gamerpics_in_flight_=false;
  CatalogueRetry gamerpic_catalogue_retry_,theme_catalogue_retry_,title_catalogue_retry_;
  picture_cache::Budget<int> gamerpic_png_;
  std::map<int, std::chrono::steady_clock::time_point> gamerpic_retry_;
  std::set<int> gamerpic_requested_;
  std::vector<ServerTheme> themes_;
  std::string themes_version_;
  bool themes_listed_ = false;
  bool themes_in_flight_ = false;
  int theme_quota_ = 0;
  bool is_admin_ = false;
  std::map<std::string, std::string> achievement_icons_;  // "<title>_<id>_<version>" -> file
  std::set<std::string> achievement_icons_requested_;
  int theme_in_use_ = 0;
#if defined(UNO_ANDROID_PORT)
  picture_cache::Budget<std::string> theme_images_{32u*1024u*1024u,32};
#else
  picture_cache::Budget<std::string> theme_images_{64u*1024u*1024u,64};
#endif
  std::set<std::string> theme_images_requested_;
  std::map<std::string,std::chrono::steady_clock::time_point> theme_image_retry_;
  std::map<std::string, TitleInfo> titles_;
  std::string titles_version_;
  bool titles_listed_ = false;
  bool titles_in_flight_ = false;
  std::string title_reported_;  // this session's ReportTitleInfo went through
  bool title_report_in_flight_ = false;
  std::map<std::string, std::string> title_icons_;
  std::set<std::string> title_icons_requested_;
  std::vector<GamerpicGame> gamerpic_games_;
  bool gamerpic_games_ready_ = false;
  bool gamerpic_games_in_flight_ = false;
  double gamerpic_games_failed_at_ = -100.0;
  std::string gamerpic_games_error_;
  picture_cache::Budget<std::string> game_gamerpic_png_;
  std::map<std::string, double> game_gamerpic_disk_retry_;
  std::set<std::string> game_gamerpic_requested_;
  std::set<std::string> game_gamerpic_missing_;          // the CDN said 404
  struct WantedGamerpic {
    std::string title_id, id;
    double asked = 0.0;  // now_ when last asked for
  };
  std::map<std::string, WantedGamerpic> game_gamerpic_wanted_;
  int game_gamerpics_in_flight_ = 0;
  std::map<std::string, double> game_gamerpic_retry_at_;  // after another failure
  std::string title_id_;
  std::string presence_;
  std::string public_ip_;
  uint16_t xts_port_ = 0;
  uint16_t relay_port_ = 0;
  std::string relay_key_;
  std::set<uint32_t> reported_;
  uint64_t since_xuid_ = 0;
  int64_t since_ = 0;

  std::vector<Friend> friends_;
  std::vector<FriendRequest> requests_;
  std::vector<Notification> notifications_;

  mutable std::mutex snapshot_mutex_;
  uint64_t snapshot_generation_=0;
  LiveSnapshot snapshot_;
};

}  // namespace

std::unique_ptr<Backend> CreateServerBackend(std::filesystem::path data_dir) {
  return std::make_unique<ServerBackend>(std::move(data_dir));
}

}  // namespace rexglue_guide

