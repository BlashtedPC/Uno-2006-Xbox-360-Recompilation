#pragma once
// State shared between the Guide (UI thread) and the XAM function overrides,
// which run on the game's threads.

#include <functional>
#include <memory>

#include "backend.h"

namespace rexglue_guide::ui {
struct TextureRef;
}  // namespace rexglue_guide::ui

namespace rexglue_guide::live {

constexpr int kMaxUsers = 4;

// A player's signed-in account and friends as of the last sync (user index
// 0-3, as the title numbers its players). Safe on any thread. LIVE sessions,
// stats and the title server go through player 1's (user 0).
LiveSnapshot Snapshot(int user = 0);
AccountIdentity Identity(int user = 0);
AccountDisplay Display(int user = 0);
bool HasFriend(AccountIdentity expected,uint64_t friend_xuid,int user = 0);
bool MatchesSessionOwner(const session_scope::Owner& owner,int user = 0);

// Player 1 signed in and talking to the server: what titles see as "signed
// in to LIVE".
bool Online();
// Native local identity observed from the SDK original XamUserGetXUID route.
uint64_t ObservedUnoLocalXuid();
void NoteUnoLocalXuid(uint64_t value);

// Runs work on the UI thread with player 1's backend, next frame.
void Post(std::function<void(Backend&)> work);

// Tells titles a player's profile signed in or out (XN_SYS_SIGNINCHANGED).
void NotifySigninChanged();

// XShowGamerCardUI from the title: the Guide opens on that player's gamer
// card, next frame. Any thread.
void RequestGamercard(uint64_t xuid);
void RequestPlayerReview();
// The title asked to sign in (XamShowSigninUI): opens the Guide's sign-in screen.
void RequestSignIn();
// Open this title's achievements page on the Guide's UI thread.
void RequestAchievements(int user);
void RequestFriends(int user);
// UI thread: prepare the local account's picture for UNO's next tile request.
void RefreshUnoGamerpic(Backend& backend);
std::shared_ptr<const std::vector<uint8_t>> LocalUnoGamerpicRgba(AccountIdentity expected);
// Borrow the exact current Guide-owned texture for the current UI frame only.
ui::TextureRef ExactGuideLocalGamerpic(AccountIdentity expected,int picture_id);
void RecordUnoLeaderboardGamerpic(uint64_t viewer, uint64_t xuid, int id);
// The picture on a player's RexLiveless profile; -1 if unknown. Blocks on the server.
int ProfileGamerpic(const std::string& gamertag);

// Why leaderboard scores and replays can't be posted now (Config::
// leaderboard_block), empty when they can. Any thread.
std::string LeaderboardBlockReason();
// The same, telling the player when they can't (once in a while, not for
// every view written): for a score or replay about to be posted, which then
// fails.
std::string LeaderboardBlocked();

// The app's build name (Config::build), "" for none: sent with leaderboard
// scores and replays. Any thread.
const std::string& Build();

// Guide side.
void Attach(int user, Backend* backend);
void Pump();

}  // namespace rexglue_guide::live
