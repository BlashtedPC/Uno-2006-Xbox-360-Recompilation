#include "uno_progression.h"
#include "uno_playtime_core.h"
#include "uno_xp_sync.h"
#include "uno_xp_async_scan.h"
#include <limits>
#include "uno_country_flags.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <rexglue_guide/guide.h>
#include "thirdparty/rexglue_guide/src/live.h"
#include "thirdparty/rexglue_guide/src/net.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace uno {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr unsigned kMatchXp = 100;
constexpr unsigned kChallengeXp = 300;
constexpr unsigned kMaxLevel = 100;
constexpr size_t kNightShiftChallenges = 5;
constexpr auto kFounderCutoffDay = std::chrono::sys_days(std::chrono::year{2027} / 3 / 1)
                                        .time_since_epoch().count();

enum class Event : char {
  kPlaytime = 'L', kAchievementCompletion = 'A', kFounderManualEquip = 'U', kPlayedColor = 'K', kMatchOutcome = 'W', kPlayedDeck = 'D',
  kVisit = 'V', kPlay = 'P', kMatch = 'M', kChallenge = 'C', kEquipBadge = 'B', kEquipFrame = 'F',
  kEquipPrestigeBadge = 'T', kFlag = 'G', kEquipNameplate = 'N', kHemisphere = 'H', kSeasonResult = 'S',
};

enum class SeasonGoal { Matches, Wins, Streak };

struct SeasonRule {
  const char* name;
  const char* objective;
  const char* reward;
  SeasonGoal goal;
  unsigned target;
};

constexpr std::array<SeasonRule, 4> kSeasonRules{{
    {"Spring", "Finish 100 online matches.", "Spring Blossoms", SeasonGoal::Matches, 100},
    {"Summer", "Win 40 online matches.", "Summer Honeycomb", SeasonGoal::Wins, 40},
    {"Fall", "Win 5 online matches in a row.", "Autumn Leaves", SeasonGoal::Streak, 5},
    {"Winter", "Finish 150 online matches.", "Snowman Showdown", SeasonGoal::Matches, 150},
}};
constexpr unsigned kSeasonNameplateStart = rexglue_guide::net::kUnoNameplatePrestige.size();
static_assert(kSeasonNameplateStart + kSeasonRules.size() == rexglue_guide::net::kUnoNameplateCount);

struct SeasonPeriod {
  unsigned index;
  unsigned year;
  unsigned start_month;
  unsigned key() const { return year * 4 + index; }
};

constexpr SeasonPeriod SeasonAt(unsigned year, unsigned month, bool southern) {
  const auto block = month % 12 / 3;
  return {(block + (southern ? 1 : 3)) % 4, year - (month <= 2), block ? block * 3 : 12};
}

static_assert(SeasonAt(2027, 1, false).index == 3 && SeasonAt(2027, 1, false).year == 2026);
static_assert(SeasonAt(2026, 12, true).index == 1);
static_assert(SeasonAt(2027, 9, true).index == 0);

struct Progress {
  recomp::playtime::Millis playtime_ms = 0;
  unsigned xp = 0;
  unsigned completed_matches = 0;
  std::string_view most_recent_badge;
  std::array<uint64_t, 4> color_plays{};
  std::array<uint64_t, 5> deck_plays{};
  unsigned recorded_wins = 0, recorded_losses = 0;
  std::set<int64_t> played_days;
  std::set<int64_t> challenge_days;
  std::set<unsigned> challenge_rewards;
  size_t legacy_challenges = 0;
  unsigned holidays = 0;
  unsigned longest_streak = 0;
  bool founder = false;
  bool founder_manual_equip = false;
  bool visited_main = false;
  bool all_achievements = false;
  uint8_t country_flag = 0;
  uint8_t nameplate = 0;
  uint8_t hemisphere = 0;  // Auto, Northern, Southern.
  std::map<unsigned, unsigned> seasonal_progress;
  unsigned seasonal_nameplates = 0;
  std::optional<unsigned> prestige_badge;
  std::optional<ProgressionBadge> badge;
  std::optional<ProgressionFrame> frame;
};

std::mutex g_mutex;
std::filesystem::path g_root;
recomp::playtime::Counter g_playtime_counter;
std::map<uint64_t,recomp::playtime::Millis> g_playtime_pending;
constexpr uint64_t kOfflinePlaytimeOwner = UINT64_MAX;
uint64_t g_playtime_previous_owner = 0;
uint64_t g_playtime_previous_runtime = 0;
uint64_t g_playtime_generation = 1;
std::atomic<recomp::playtime::Millis> g_playtime_last_sample{0};
std::filesystem::path g_journal;
std::optional<std::string> g_xp_device;
uint64_t g_xp_owner=0;
bool g_xp_active=false;
unsigned g_xp_shared=0,g_xp_sources=0;
recomp::playtime::Millis g_shared_time=0,g_shared_local_anchor=0;
unsigned g_shared_time_sources=0;bool g_shared_time_valid=false;
void ResetSharedPlaytime(){g_shared_time=g_shared_local_anchor=0;g_shared_time_sources=0;g_shared_time_valid=false;}
Clock::time_point g_xp_next_scan{};
xp_sync::AsyncMerge g_xp_scan;
uint64_t g_xp_scan_generation=1;
Progress g_progress;
uint64_t g_appearance_revision=1;  // guarded by g_mutex
struct AppearanceCache {
  uint64_t revision=0;
  ProgressionOwner owner;
  ProgressionAppearance value;
  bool valid=false;
  bool Matches(uint64_t rev,ProgressionOwner who)const{
    return valid&&revision==rev&&owner==who;
  }
  void Store(uint64_t rev,ProgressionOwner who,ProgressionAppearance appearance){
    revision=rev;owner=who;value=appearance;valid=true;
  }
};
AppearanceCache g_appearance_cache;
// `cosmetic` is only shown while Show Cosmetics is on. The unlock itself is
// already saved either way.
struct Notice {
  std::string text;
  std::string cosmetic;
};
std::deque<Notice> g_notices;
Clock::time_point g_notice_started;

constexpr unsigned LevelCost(unsigned level) {
  return 300 + (level - 1) * 20;
}

constexpr unsigned PrestigeCycleXp() {
  unsigned xp = 0;
  for (unsigned level = 1; level < kMaxLevel; ++level) xp += LevelCost(level);
  return xp;
}

constexpr unsigned kCycleXp = PrestigeCycleXp();
constexpr unsigned kMaxXp = kMasterPrestige * kCycleXp;
constexpr xp_sync::Rules kSyncRules{kMaxXp,kFirstChallengeCosmetic,kLastChallengeCosmetic};
// XP/rank and recorded game time merge; local achievements, competitive stats and
// equipped items remain in the device journal. The transport is the user's
// existing shared/cloud-saves folder, not a new account or network service.
unsigned EffectiveXp(){return std::max(g_progress.xp,g_xp_shared);}
void RefreshSharedXp(bool force=false){
  const auto publish=[](const xp_sync::Merged& merged){
    if(merged.devices){
      const unsigned previous=EffectiveXp();
      g_xp_shared=std::max(g_xp_shared,merged.xp);g_xp_sources=merged.devices;
      if(EffectiveXp()!=previous)++g_appearance_revision;
    }
    if(merged.local_playtime_valid&&(!g_shared_time_valid||merged.playtime_ms>=g_shared_time)){
      g_shared_time=merged.playtime_ms;g_shared_local_anchor=merged.local_playtime_ms;
      g_shared_time_sources=merged.devices;g_shared_time_valid=true;
    }
  };
  if(auto result=g_xp_scan.Take();result&&result->success&&g_xp_active&&
     result->generation==g_xp_scan_generation)publish(result->merged);
  if(!g_xp_active)return;
  const auto now=Clock::now();
  if(force){
    // The initial profile load and recorded match/challenge results need
    // immediate rank calculation. Invalidate any older background snapshot.
    ++g_xp_scan_generation;g_xp_next_scan=now+15s;
    publish(xp_sync::Merge(g_root,g_xp_owner,kSyncRules,g_xp_device.value_or("")));return;
  }
  if(now<g_xp_next_scan||g_xp_scan.Busy())return;
  g_xp_next_scan=now+15s;
  // Idle and in-match refreshes must not synchronously scan every journal.
  // The worker reads local synchronized files only and returns one generation.
  g_xp_scan.Start(g_root,g_xp_owner,kSyncRules,g_xp_scan_generation,g_xp_device.value_or(""));
}

struct Rank {
  unsigned level;
  unsigned prestige;
  unsigned HighestLevel() const { return prestige ? kMaxLevel : level; }
};

Rank RankAt(unsigned xp) {
  if (xp >= kMaxXp) return {kMaxLevel, kMasterPrestige};
  const unsigned prestige = xp / kCycleXp;
  xp -= prestige * kCycleXp;
  unsigned level = 1;
  while (level < kMaxLevel && xp >= LevelCost(level)) xp -= LevelCost(level++);
  return {level, prestige};
}

int64_t LocalDay(std::time_t now) {
  using namespace std::chrono;
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return 0;
#else
  if (!localtime_r(&now, &local)) return 0;
#endif
  const auto date = year(local.tm_year + 1900) / month(unsigned(local.tm_mon + 1)) /
                    day(unsigned(local.tm_mday));
  return sys_days(date).time_since_epoch().count();
}

bool ReadSouthernHemisphereFromOS() {
#if defined(_WIN32)
  wchar_t region[16]{};
  wchar_t latitude[40]{};
  return GetUserDefaultGeoName(region, 16) > 0 &&
         GetGeoInfoEx(region, GEO_LATITUDE, latitude, 40) > 0 && latitude[0] == L'-';
#else
  // OS region preferences, not physical location, IP address or GPS. SDL's
  // Android locale list follows the phone's configured locale/region.
  // For regions spanning the equator, use their primary population region.
  static constexpr std::string_view kSouth =
      " AO AQ AR AS AU BI BO BR BW CD CK CL CX FJ FK GS HM ID IO KE KI KM LS MG MW MZ "
      " NA NC NF NR NU NZ PE PF PG PN PY RE RW SB SC SH ST SZ TF TK TL TO TV TZ UY VU WF WS YT ZA ZM ZW ";
  int count = 0;
  SDL_Locale** locales = SDL_GetPreferredLocales(&count);
  bool southern = false;
  for (int i = 0; locales && i < count; ++i) {
    const char* country = locales[i] ? locales[i]->country : nullptr;
    if (!country || !country[0] || !country[1] || country[2]) continue;
    const auto upper = [](char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; };
    const char first = upper(country[0]), second = upper(country[1]);
    if (first < 'A' || first > 'Z' || second < 'A' || second > 'Z') continue;
    const char key[]{' ', first, second, ' '};
    southern = kSouth.find(std::string_view(key, sizeof key)) != std::string_view::npos;
    break;
  }
  SDL_free(locales);
  return southern;
#endif
}

bool DefaultSouthernHemisphere(std::chrono::steady_clock::time_point now =
                                   std::chrono::steady_clock::now()) {
  // The overlay asks every frame. Refresh the OS preference without making
  // SDL/Android cross into the OS to allocate and read a locale list each time.
  struct RegionCache {
    bool southern = false;
    std::chrono::steady_clock::time_point refresh = std::chrono::steady_clock::time_point::min();
  };
  thread_local RegionCache cache;
  if (now >= cache.refresh) {
    cache.southern = ReadSouthernHemisphereFromOS();
    cache.refresh = now + std::chrono::seconds(5);
  }
  return cache.southern;
}

SeasonPeriod SelectedSeason(int64_t local_day) {
  using namespace std::chrono;
  const year_month_day date{sys_days{days{local_day}}};
  const bool southern = DefaultSouthernHemisphere();
  return SeasonAt(unsigned(int(date.year())), unsigned(date.month()), southern);
}

std::string SeasonDates(const SeasonPeriod& period) {
  using namespace std::chrono;
  constexpr std::array<std::string_view, 12> month_names{
      "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const auto from = year_month{year(int(period.year)), month(period.start_month)};
  const auto to = from + months{2};
  const auto last_day = year_month_day_last{to.year(), month_day_last{to.month()}};
  return std::string(month_names[unsigned(from.month()) - 1]) + " 1, " +
         std::to_string(int(from.year())) + " \u2013 " + std::string(month_names[unsigned(to.month()) - 1]) +
         " " + std::to_string(unsigned(last_day.day())) + ", " + std::to_string(int(to.year()));
}

bool UnlockedNameplate(unsigned id, const Rank& rank) {
  if (id < kSeasonNameplateStart) return rexglue_guide::net::kUnoNameplatePrestige[id] <= rank.prestige;
  return id < rexglue_guide::net::kUnoNameplateCount &&
         (g_progress.seasonal_nameplates & (1u << (id - kSeasonNameplateStart)));
}

constexpr std::array<HolidayReward, size_t(Holiday::Count)> kHolidayRewards{{
    {"Midnight Deal", "Firework Finale", "Play during January for New Year's."},
    {"Heart of the Hand", "Sweetheart Ribbon", "Play during February for Valentine's Day."},
    {"Lucky Draw", "Clover Climb", "Play during March for St. Patrick's Day."},
    {"The Wild Hare", "Painted Egg Hunt", "Play in the month of Easter."},
    {"Star-Spangled Hand", "Liberty Lights", "Play during July for Independence Day."},
    {"Ghost Draw", "Spooky Vines", "Play during October for Halloween."},
    {"Full House Feast", "Harvest Table", "Play during November for Thanksgiving."},
    {"Merry Wild", "Holly and Gold", "Play during December for Christmas."},
}};

unsigned EasterMonth(int year) {
  // Gregorian computus. Easter always lands in March or April.
  const int cycle = year % 19;
  const int century = year / 100;
  const int remainder = year % 100;
  const int correction = (century - (century + 8) / 25 + 1) / 3;
  const int moon = (19 * cycle + century - century / 4 - correction + 15) % 30;
  const int weekday = (32 + 2 * (century % 4) + 2 * (remainder / 4) - moon - remainder % 4) % 7;
  const int adjust = (cycle + 11 * moon + 22 * weekday) / 451;
  return (moon + weekday - 7 * adjust + 114) / 31;
}

unsigned HolidayMask(int64_t day) {
  using namespace std::chrono;
  if (day < 0 || day > 365000) return 0;
  const year_month_day date{sys_days{days{day}}};
  const unsigned month = unsigned(date.month());
  constexpr std::array<unsigned, kHolidayRewards.size()> months{1, 2, 3, 0, 7, 10, 11, 12};
  unsigned mask = 0;
  for (unsigned i = 0; i < months.size(); ++i) {
    if (month == (months[i] ? months[i] : EasterMonth(int(date.year())))) mask |= 1u << i;
  }
  return mask;
}

bool HasHoliday(unsigned id) {
  return FindHolidayReward(id) && (g_progress.holidays & (1u << (id - kFirstHolidayCosmetic)));
}


bool EarnsFounder(Event event, int64_t day) {
  return day > 0 && day < kFounderCutoffDay &&
         (event == Event::kVisit || event == Event::kPlay || event == Event::kMatch);
}

void ApplyJournalEvent(Event event, int64_t day, unsigned reward_id) {
  ++g_appearance_revision;
  if (event == Event::kPlayedDeck) {
    if (day >= 0 && uint64_t(day) < g_progress.deck_plays.size()) ++g_progress.deck_plays[size_t(day)];
    return;
  }
  if (event == Event::kMatchOutcome) {
    if (day == 1) ++g_progress.recorded_wins;
    if (day == 0) ++g_progress.recorded_losses;
    return;
  }
  if (event == Event::kPlayedColor) {
    if (day >= 0 && uint64_t(day) < g_progress.color_plays.size()) ++g_progress.color_plays[size_t(day)];
    return;
  }
  if (event == Event::kFounderManualEquip) {
    if (day == 0 && !g_progress.founder) g_progress.founder_manual_equip = true;
    return;
  }
  if (event == Event::kSeasonResult) {
    if (day < 1970 * 4 || day > 3000 * 4 + 3 || reward_id < 1 || reward_id > 2) return;
    const auto key = unsigned(day);
    const auto season = key % kSeasonRules.size();
    const auto& rule = kSeasonRules[season];
    auto& count = g_progress.seasonal_progress[key];
    if (count == rule.target) return;
    const bool won = reward_id == 2;
    switch (rule.goal) {
      case SeasonGoal::Matches: ++count; break;
      case SeasonGoal::Wins: count += won; break;
      case SeasonGoal::Streak: count = won ? count + 1 : 0; break;
    }
    if (count == rule.target) g_progress.seasonal_nameplates |= 1u << season;
    return;
  }
  if (event == Event::kHemisphere) {
    if (day <= 2) g_progress.hemisphere = uint8_t(day);
    return;
  }
  if (event == Event::kEquipNameplate) {
    if (day < int64_t(rexglue_guide::net::kUnoNameplateCount)) {
      g_progress.nameplate = uint8_t(day);
    }
    return;
  }
  if (event == Event::kFlag) {
    if (day <= int64_t(kCountryFlagNames.size())) g_progress.country_flag = uint8_t(day);
    return;
  }
  if (event == Event::kAchievementCompletion) {
    g_progress.all_achievements = true;
    return;
  }
  if (event == Event::kEquipPrestigeBadge) {
    if (day >= 0 && day <= kMasterPrestige) g_progress.prestige_badge = unsigned(day);
    return;
  }
  if (event == Event::kEquipBadge) {
    if (day <= int(ProgressionBadge::kFullDeckTrophy) || FindChallengeReward(unsigned(day)) ||
        FindHolidayReward(unsigned(day))) {
      g_progress.badge = static_cast<ProgressionBadge>(day);
    }
    return;
  }
  if (event == Event::kEquipFrame) {
    if (day <= int(ProgressionFrame::kNightShift) || FindChallengeReward(unsigned(day)) ||
        FindHolidayReward(unsigned(day))) {
      g_progress.frame = static_cast<ProgressionFrame>(day);
    }
    return;
  }
  // The journal retains the local calendar day as it was when play happened.
  if (EarnsFounder(event, day)) g_progress.founder = true;
  switch (event) {
    case Event::kVisit:
      g_progress.visited_main = true;
      break;
    case Event::kMatch:
      ++g_progress.completed_matches;
      g_progress.xp = std::min(kMaxXp, g_progress.xp + kMatchXp);
      [[fallthrough]];
    case Event::kPlay: {
      g_progress.holidays |= HolidayMask(day);
      if (g_progress.played_days.insert(day).second) {
        auto first = day;
        auto last = day;
        while (g_progress.played_days.contains(first - 1)) --first;
        while (g_progress.played_days.contains(last + 1)) ++last;
        g_progress.longest_streak = std::max(g_progress.longest_streak, unsigned(last - first + 1));
      }
      break;
    }
    case Event::kChallenge:
      if (g_progress.challenge_days.insert(day).second) {
        g_progress.xp = std::min(kMaxXp, g_progress.xp + kChallengeXp);
        if (reward_id) g_progress.challenge_rewards.insert(reward_id);
        else ++g_progress.legacy_challenges;
      }
      break;
    case Event::kEquipBadge:
    case Event::kEquipFrame:
    case Event::kEquipPrestigeBadge:
    case Event::kFlag:
    case Event::kEquipNameplate:
    case Event::kHemisphere:
    case Event::kSeasonResult:
    case Event::kAchievementCompletion:
    case Event::kFounderManualEquip:
    case Event::kPlayedColor:
    case Event::kMatchOutcome:
    case Event::kPlayedDeck:
      break;
  }
}

// Derive the latest earned badge from the progression journal. Equipping or
// replaying an already-earned badge does not make it the most recent unlock.
void Apply(Event event, int64_t day, unsigned reward_id = 0) {
  if (event == Event::kPlaytime) {
    if (day > 0 && uint64_t(day) <= recomp::playtime::save_period)
      g_progress.playtime_ms = recomp::playtime::Add(g_progress.playtime_ms, uint64_t(day));
    return;
  }
  if (event == Event::kAchievementCompletion) {
    if (!g_progress.all_achievements) g_progress.most_recent_badge = "Full Deck Trophy";
    ApplyJournalEvent(event, day, reward_id);
    return;
  }
  if (event != Event::kVisit && event != Event::kPlay && event != Event::kMatch &&
      event != Event::kChallenge) {
    ApplyJournalEvent(event, day, reward_id);
    return;
  }
  const unsigned old_xp = g_progress.xp;
  const unsigned old_streak = g_progress.longest_streak;
  const auto old_holidays = g_progress.holidays;
  const bool had_legacy_challenge = g_progress.legacy_challenges != 0;
  const bool was_founder = g_progress.founder;
  const auto* challenge = event == Event::kChallenge && reward_id ? FindChallengeReward(reward_id) : nullptr;
  const bool might_earn_challenge = challenge && challenge->badge &&
      !g_progress.challenge_rewards.contains(reward_id);
  ApplyJournalEvent(event, day, reward_id);
  // When a single event earns several badges, follow the notification order.
  if (old_xp != g_progress.xp) {
    const auto rank = RankAt(g_progress.xp);
    if (rank.prestige > RankAt(old_xp).prestige) g_progress.most_recent_badge = PrestigeBadgeName(rank.prestige);
  }
  if (might_earn_challenge && g_progress.challenge_rewards.contains(reward_id))
    g_progress.most_recent_badge = challenge->name;
  if (!had_legacy_challenge && g_progress.legacy_challenges) g_progress.most_recent_badge = "Wild Hand";
  if (old_streak < 5 && g_progress.longest_streak >= 5) g_progress.most_recent_badge = "Reverse Rally";
  if (old_streak < 10 && g_progress.longest_streak >= 10) g_progress.most_recent_badge = "Daily Double";
  if (old_streak < 30 && g_progress.longest_streak >= 30) g_progress.most_recent_badge = "Deck Devotee";
  if (!was_founder && g_progress.founder) g_progress.most_recent_badge = "First Deal";
  const auto new_holidays = g_progress.holidays & ~old_holidays;
  for (unsigned i = 0; i < kHolidayRewards.size(); ++i) {
    if (new_holidays & (1u << i)) g_progress.most_recent_badge = kHolidayRewards[i].badge;
  }
}

// Holiday unlocks in this player's other histories on this install: offline
// play, the pre-device account journal, and the account's synced devices.
unsigned HolidaysElsewhere(uint64_t xuid) {
  const auto scan=[](const std::filesystem::path& file){
    unsigned mask=0;
    std::ifstream input(file);
    for (std::string line; std::getline(input, line);) {
      std::istringstream row(line);
      char event=0; int64_t utc=0, day=0;
      if ((row >> event >> utc >> day) && utc > 0 && day > 0 &&
          (event == char(Event::kPlay) || event == char(Event::kMatch))) mask |= HolidayMask(day);
    }
    return mask;
  };
  unsigned mask=scan(g_root / "offline.log");
  if (!xuid) return mask;
  mask |= scan(g_root / (std::to_string(xuid) + ".log"));
  std::error_code error;
  for (std::filesystem::directory_iterator it(g_root / "Devices" / std::to_string(xuid), error), end;
       !error && it != end; it.increment(error)) {
    std::error_code file_error;
    if (it->path().extension() == ".log" && it->is_regular_file(file_error)) mask |= scan(it->path());
  }
  return mask;
}

void SelectJournal(uint64_t xuid) {
  if (g_xp_owner==xuid && !g_journal.empty()){RefreshSharedXp();return;}
  auto path = g_root / (xuid ? std::to_string(xuid) + ".log" : "offline.log");
  g_xp_owner=xuid;g_xp_active=false;g_xp_shared=g_xp_sources=0;ResetSharedPlaytime();g_xp_next_scan={};++g_xp_scan_generation;
  if(xuid && g_xp_device){
    if(auto device=xp_sync::Prepare(g_root,xuid,*g_xp_device,kSyncRules);device){
      path=*device;g_xp_active=true;
    } else {
      // A damaged/oversized device journal remains the local history; never
      // replace it with an older legacy copy or rewrite the user's 1.x files.
      const auto own=g_root/"Devices"/std::to_string(xuid)/(*g_xp_device+".log");
      std::error_code error;const auto status=std::filesystem::symlink_status(own,error);
      if(!error && std::filesystem::is_regular_file(status)&&!std::filesystem::is_symlink(status))path=own;
    }
  }
  g_journal = path;
  g_progress = {};
  ++g_appearance_revision;g_appearance_cache.valid=false;
  g_notices.clear();
  g_notice_started = {};
  g_progress.holidays = HolidaysElsewhere(xuid);  // before replay, so equips of them apply
  std::ifstream input(g_journal);
  for (std::string line; std::getline(input, line);) {
    if(input.eof())break; // no terminating newline: interrupted record
    std::istringstream row(line);
    char event = 0;
    int64_t utc = 0, day = 0;
    if (!(row >> event >> utc >> day) || utc <= 0 || day < 0) continue;
    unsigned reward = 0;
    row >> std::ws;
    if (!row.eof()) {
      std::string extra;
      if (!(row >> reward) || row >> extra) continue;
      if (event == char(Event::kChallenge)) {
        if (reward < kFirstChallengeCosmetic || reward > kLastChallengeCosmetic) continue;
      } else if (event != char(Event::kSeasonResult) || reward < 1 || reward > 2) {
        continue;
      }
    }
    switch (static_cast<Event>(event)) {
      case Event::kVisit:
      case Event::kPlay:
      case Event::kMatch:
      case Event::kChallenge:
        if (day == 0) break;
        [[fallthrough]];
      case Event::kEquipBadge:
      case Event::kEquipFrame:
      case Event::kEquipPrestigeBadge:
      case Event::kFlag:
      case Event::kEquipNameplate:
      case Event::kHemisphere:
      case Event::kSeasonResult:
      case Event::kAchievementCompletion:
      case Event::kFounderManualEquip:
      case Event::kPlayedColor:
      case Event::kMatchOutcome:
      case Event::kPlayedDeck:
      case Event::kPlaytime:
        Apply(static_cast<Event>(event), day, reward);
        break;
      default:
        break;
    }
  }
  RefreshSharedXp(true);
}

bool Append(Event event, int64_t utc, int64_t value, unsigned reward = 0,
            bool founder_manual_equip = false, std::optional<bool> match_outcome = {},
            std::optional<unsigned> match_deck = {}) {
  std::error_code error;
  std::filesystem::create_directories(g_journal.parent_path(), error);
  if (error) return false;
  const auto line = "\n" + std::string(1, char(event)) + ' ' + std::to_string(utc) + ' ' +
                    std::to_string(value) + (reward ? " " + std::to_string(reward) : "") + '\n';
  std::ostringstream output;
  if (founder_manual_equip) {
    // Older versions still replay the ordinary gameplay record.
    output << '\n' << char(Event::kFounderManualEquip) << ' ' << utc << " 0";
  }
  output << line;
  if (event == Event::kMatch && match_outcome.has_value())
    output << char(Event::kMatchOutcome) << ' ' << utc << ' ' << (*match_outcome ? 1 : 0) << '\n';
  if (event == Event::kMatch && match_deck)
    output << char(Event::kPlayedDeck) << ' ' << utc << ' ' << *match_deck << '\n';
  return xp_sync::AppendRecords(g_journal,output.str());
}

// Append playback samples to the existing per-profile progression journal.
// Older builds safely ignore L records. No backfill from launches or play days.
void FlushPlaytimeLocked(uint64_t current_owner, bool force) {
  if (g_root.empty()) return;
  const auto now = std::time(nullptr);
  if (now <= 0) return;
  for (auto it = g_playtime_pending.begin(); it != g_playtime_pending.end();) {
    const auto owner = it->first == kOfflinePlaytimeOwner ? 0 : it->first;
    if (!force && it->second < recomp::playtime::save_period) { ++it; continue; }
    SelectJournal(owner);
    while (it->second) {
      const auto chunk = std::min(it->second, recomp::playtime::save_period);
      if (!Append(Event::kPlaytime, now, int64_t(chunk))) break;
      Apply(Event::kPlaytime, int64_t(chunk));
      it->second -= chunk;
      if (!force && it->second < recomp::playtime::save_period) break;
    }
    if (it->second == 0) it = g_playtime_pending.erase(it); else ++it;
  }
  SelectJournal(current_owner);
}

void Record(Event event, int64_t challenge_day = 0, unsigned reward_id = 0,
            std::optional<unsigned> card_color = {}, std::optional<bool> match_outcome = {},
            std::optional<unsigned> match_deck = {},
            std::optional<ProgressionOwner> expected_owner = {}) {
  const auto now = std::time(nullptr);
  const auto day = event == Event::kChallenge ? challenge_day : LocalDay(now);
  if (now <= 0 || day <= 0) return;
  std::lock_guard lock(g_mutex);
  if (g_root.empty()) return;
  const auto profile = rexglue_guide::live::Identity();
  if (expected_owner && ProgressionOwner::From(profile) != *expected_owner) return;
  SelectJournal(profile.signed_in ? profile.xuid : 0);
  // This record is independent of the once-a-day play credit and is ignored
  // by older builds. Keep the two writes tied to the same selected profile.
  if (event == Event::kPlay && card_color && *card_color < g_progress.color_plays.size() &&
      Append(Event::kPlayedColor, now, *card_color)) Apply(Event::kPlayedColor, *card_color);
  if ((event == Event::kVisit && g_progress.visited_main) ||
      (event == Event::kPlay && g_progress.played_days.contains(day)) ||
      (event == Event::kChallenge && g_progress.challenge_days.contains(day))) return;

  // Preserve existing implicit equipment; newly earned Founder items are opt-in.
  const bool founder_manual_equip = !g_progress.founder && !g_progress.founder_manual_equip &&
                                    EarnsFounder(event, day);
  if (match_deck && *match_deck >= g_progress.deck_plays.size()) match_deck.reset();
  if (!Append(event, now, day, reward_id, founder_manual_equip, match_outcome, match_deck)) return;
  if (event == Event::kMatch && match_outcome.has_value())
    Apply(Event::kMatchOutcome, *match_outcome ? 1 : 0);
  if (event == Event::kMatch && match_deck) Apply(Event::kPlayedDeck, *match_deck);
  if (founder_manual_equip) Apply(Event::kFounderManualEquip, 0);

  const auto previous_rank = RankAt(EffectiveXp());
  const auto old_streak = g_progress.longest_streak;
  const auto old_holidays = g_progress.holidays;
  const auto previous_challenges = g_progress.legacy_challenges;
  const bool new_reward = reward_id && !g_progress.challenge_rewards.contains(reward_id);
  const bool was_founder = g_progress.founder;
  Apply(event, day, reward_id);
  if(event==Event::kMatch||event==Event::kChallenge)RefreshSharedXp(true);
  const auto rank = RankAt(EffectiveXp());
  const auto add = [](std::string cosmetic) { g_notices.push_back({{}, std::move(cosmetic)}); };
  if (rank.prestige > previous_rank.prestige) {
    g_progress.most_recent_badge=PrestigeBadgeName(rank.prestige);
    const auto title = rank.prestige == kMasterPrestige ? std::string("Master Prestige")
                                                        : "Prestige " + std::to_string(rank.prestige);
    g_notices.push_back({"Congratulations, you've reached " + title + "!",
                         "\n\nNew badge unlocked!\n" + std::string(PrestigeBadgeName(rank.prestige))});
    add("New frame unlocked!\n" + std::string(PrestigeBadgeName(rank.prestige)));
  } else if (rank.level > previous_rank.level) {
    g_notices.push_back({"Level up! Level " + std::to_string(rank.level), {}});
  }
  if (new_reward) {
    if (const auto* reward = FindChallengeReward(reward_id)) {
      add(std::string(reward->badge ? "New badge unlocked!\n" : "New frame unlocked!\n") + std::string(reward->name));
    }
  }
  const auto challenges = g_progress.legacy_challenges;
  if (!previous_challenges && challenges > 0) add("New badge unlocked!\nWild Hand");
  if (previous_challenges < kNightShiftChallenges && challenges >= kNightShiftChallenges) {
    add("New frame unlocked!\nNight Shift");
  }
  if (old_streak < 5 && g_progress.longest_streak >= 5) add("New badge unlocked!\nReverse Rally");
  if (old_streak < 10 && g_progress.longest_streak >= 10) add("New badge unlocked!\nDaily Double");
  if (old_streak < 30 && g_progress.longest_streak >= 30) add("New badge unlocked!\nDeck Devotee");
  if (old_streak < 7 && g_progress.longest_streak >= 7) add("New frame unlocked!\nSeven-Card Streak");
  if (previous_rank.HighestLevel() < 10 && rank.HighestLevel() >= 10) add("New frame unlocked!\nGolden Draw");
  if (previous_rank.HighestLevel() < 25 && rank.HighestLevel() >= 25) add("New frame unlocked!\nRuby Reverse");
  if (previous_rank.HighestLevel() < 50 && rank.HighestLevel() >= 50) add("New frame unlocked!\nDiamond Wild");
  if (previous_rank.HighestLevel() < 100 && rank.HighestLevel() == 100) add("New frame unlocked!\nLast Card Legend");
  if (!was_founder && g_progress.founder) add("New cosmetic unlocked!\nFirst Deal Founder set");
  const auto new_holidays = g_progress.holidays & ~old_holidays;
  for (unsigned i = 0; i < kHolidayRewards.size(); ++i) {
    if (!(new_holidays & (1u << i))) continue;
    add("New badge unlocked!\n" + std::string(kHolidayRewards[i].badge));
    add("New frame unlocked!\n" + std::string(kHolidayRewards[i].frame));
  }
}

bool Unlocked(ProgressionBadge badge) {
  switch (badge) {
    case ProgressionBadge::kNone: return true;
    case ProgressionBadge::kWildHand: return g_progress.legacy_challenges > 0;
    case ProgressionBadge::kReverseRally: return g_progress.longest_streak >= 5;
    case ProgressionBadge::kFounder: return g_progress.founder;
    case ProgressionBadge::kDailyDouble: return g_progress.longest_streak >= 10;
    case ProgressionBadge::kDeckDevotee: return g_progress.longest_streak >= 30;
    case ProgressionBadge::kFullDeckTrophy: return g_progress.all_achievements;
  }
  const auto* reward = FindChallengeReward(unsigned(badge));
  return (reward && reward->badge && g_progress.challenge_rewards.contains(reward->id)) ||
         HasHoliday(unsigned(badge));
}

bool Unlocked(ProgressionFrame frame, const Rank& rank) {
  const auto frame_id = unsigned(frame);
  if (frame >= ProgressionFrame::kPrestige1 && frame <= ProgressionFrame::kMasterPrestige) {
    return rank.prestige >= frame_id - unsigned(ProgressionFrame::kPrestige1) + 1;
  }
  switch (frame) {
    case ProgressionFrame::kNone: return true;
    case ProgressionFrame::kHotStreak: return g_progress.longest_streak >= 7;
    case ProgressionFrame::kGold: return rank.HighestLevel() >= 10;
    case ProgressionFrame::kRuby: return rank.HighestLevel() >= 25;
    case ProgressionFrame::kDiamond: return rank.HighestLevel() >= 50;
    case ProgressionFrame::kChampion: return rank.HighestLevel() >= 100;
    case ProgressionFrame::kFounder: return g_progress.founder;
    case ProgressionFrame::kNightShift: return g_progress.legacy_challenges >= kNightShiftChallenges;
    default: {
      const auto* reward = FindChallengeReward(frame_id);
      return (reward && !reward->badge && g_progress.challenge_rewards.contains(reward->id)) ||
             HasHoliday(frame_id);
    }
  }
}

ProgressionAppearance Appearance() {
  const auto rank = RankAt(EffectiveXp());
  auto badge = ProgressionBadge::kNone;
  if (g_progress.founder && !g_progress.founder_manual_equip) badge = ProgressionBadge::kFounder;
  else if (g_progress.longest_streak >= 30) badge = ProgressionBadge::kDeckDevotee;
  else if (g_progress.longest_streak >= 10) badge = ProgressionBadge::kDailyDouble;
  else if (g_progress.longest_streak >= 5) badge = ProgressionBadge::kReverseRally;
  else if (g_progress.legacy_challenges) badge = ProgressionBadge::kWildHand;
  auto frame = Unlocked(ProgressionFrame::kNightShift, rank)
                   ? ProgressionFrame::kNightShift : ProgressionFrame::kNone;
  for (unsigned i = 1; i <= unsigned(ProgressionFrame::kMasterPrestige); ++i) {
    if (i == unsigned(ProgressionFrame::kFounder) && g_progress.founder_manual_equip) continue;
    if (Unlocked(static_cast<ProgressionFrame>(i), rank)) {
      frame = static_cast<ProgressionFrame>(i);
    }
  }
  if (g_progress.badge && Unlocked(*g_progress.badge)) badge = *g_progress.badge;
  if (g_progress.frame && Unlocked(*g_progress.frame, rank)) frame = *g_progress.frame;
  const auto saved_prestige = g_progress.prestige_badge;
  const auto prestige_badge = saved_prestige && *saved_prestige <= rank.prestige
                                  ? *saved_prestige : rank.prestige;
  const auto nameplate = UnlockedNameplate(g_progress.nameplate, rank) ? g_progress.nameplate : uint8_t{0};
  return {rank.level, badge, frame, rank.prestige, prestige_badge,
          g_progress.country_flag, nameplate};
}

void PublishAppearance(ProgressionAppearance a, const rexglue_guide::AccountIdentity& owner) {
  rexglue_guide::net::SetUnoCosmetics(
      {uint8_t(a.level), uint8_t(a.badge), uint8_t(a.frame), uint8_t(a.prestige),
       uint8_t(a.prestige_badge), a.country_flag, a.nameplate}, owner);
}

}  // namespace

const HolidayReward* FindHolidayReward(unsigned id) {
  if (id < kFirstHolidayCosmetic || id - kFirstHolidayCosmetic >= kHolidayRewards.size()) return nullptr;
  return &kHolidayRewards[id - kFirstHolidayCosmetic];
}

SeasonalChallenge CurrentSeasonalChallenge() {
  const auto profile = rexglue_guide::live::Identity();
  const auto day = LocalDay(std::time(nullptr));
  if (day <= 0) return {};
  std::lock_guard lock(g_mutex);
  if (!g_root.empty()) SelectJournal(profile.signed_in ? profile.xuid : 0);
  const auto period = SelectedSeason(day);
  const auto& rule = kSeasonRules[period.index];
  const auto saved = g_progress.seasonal_progress.find(period.key());
  return {rule.name, rule.objective, rule.reward, SeasonDates(period), int(period.year),
          saved == g_progress.seasonal_progress.end() ? 0 : saved->second, rule.target};
}

bool RecordSeasonResult(uint64_t xuid, std::optional<bool> won) {
  const auto profile = rexglue_guide::live::Identity();
  if (!xuid || !profile.signed_in || profile.xuid != xuid) return false;
  const auto now = std::time(nullptr);
  const auto day = LocalDay(now);
  if (day <= 0) return false;
  std::lock_guard lock(g_mutex);
  if (g_root.empty()) return false;
  SelectJournal(xuid);
  const auto period = SelectedSeason(day);
  const auto key = period.key();
  const auto& rule = kSeasonRules[period.index];
  if (g_progress.seasonal_progress[key] >= rule.target) return true;
  if (rule.goal != SeasonGoal::Matches && !won.has_value()) return false;
  const unsigned result = won.value_or(false) ? 2 : 1;
  if (!Append(Event::kSeasonResult, now, key, result)) return false;
  Apply(Event::kSeasonResult, key, result);
  if (g_progress.seasonal_progress[key] == rule.target) {
    g_notices.push_back({{}, "New nameplate unlocked!\n" + std::string(rule.reward)});
  }
  return true;
}

void SampleProgressionPlaytime(bool active, uint64_t runtime) {
  using namespace std::chrono;
  const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  if (now <= 0) return;
  const auto stamp=uint64_t(now);
  if (active && runtime && !recomp::playtime::SampleDue(stamp,g_playtime_last_sample.load(std::memory_order_acquire))) return;
  std::unique_lock lock(g_mutex,std::defer_lock);
  // Do not queue the render thread behind unrelated progression or save I/O.
  // A delayed active sample still counts elapsed time with the same lease.
  if (active && runtime) {
    if (!lock.try_lock()) return;
  } else {
    lock.lock(); // Explicit focus/close flushes retain their durability.
  }
  if (!active || !runtime) {
    g_playtime_counter.Sample({}, uint64_t(now), false);
    if (!g_playtime_pending.empty() && g_playtime_previous_owner)
      FlushPlaytimeLocked(g_playtime_previous_owner == kOfflinePlaytimeOwner ? 0 : g_playtime_previous_owner, true);
    g_playtime_previous_owner = g_playtime_previous_runtime = g_playtime_last_sample = 0;
    return;
  }
  if (g_root.empty() || !recomp::playtime::SampleDue(stamp,g_playtime_last_sample.load(std::memory_order_relaxed))) return;
  g_playtime_last_sample.store(stamp,std::memory_order_release);
  // Snapshot must not be taken while the progression mutex is held: the
  // existing Guide/backend paths take the snapshot first, then this lock.
  lock.unlock();
  const auto profile = rexglue_guide::live::Identity();
  if (!lock.try_lock()) return;
  if (g_root.empty() || g_playtime_last_sample.load(std::memory_order_relaxed) != stamp) return;
  // A signed-in identity with no valid XUID is not an offline player.
  const uint64_t owner = profile.signed_in ? profile.xuid : kOfflinePlaytimeOwner;
  const bool switched = owner != g_playtime_previous_owner || runtime != g_playtime_previous_runtime;
  if (switched) {
    ++g_playtime_generation;
    if (!g_playtime_pending.empty())
      FlushPlaytimeLocked(owner == kOfflinePlaytimeOwner ? 0 : owner, true);
  }
  g_playtime_previous_owner = owner;
  g_playtime_previous_runtime = runtime;
  if (const auto inc = g_playtime_counter.Sample({owner,g_playtime_generation,runtime}, uint64_t(now), owner != 0)) {
    if (g_playtime_pending.size() < 32 || g_playtime_pending.contains(inc->owner)) {
      auto& pending = g_playtime_pending[inc->owner];
      pending = recomp::playtime::Add(pending, inc->elapsed);
      if (pending >= recomp::playtime::save_period) FlushPlaytimeLocked(owner == kOfflinePlaytimeOwner ? 0 : owner, false);
    }
  }
}

void FlushProgressionPlaytime() { SampleProgressionPlaytime(false,0); }

void SetProgressionRoot(const std::filesystem::path& user_data_root,const std::filesystem::path& device_id_file) {
  std::lock_guard lock(g_mutex);
  if (!g_root.empty() && !g_playtime_pending.empty())
    FlushPlaytimeLocked(g_playtime_previous_owner == kOfflinePlaytimeOwner ? 0 : g_playtime_previous_owner, true);
  g_playtime_pending.clear();
  g_playtime_counter = {};
  g_playtime_previous_owner = g_playtime_previous_runtime = g_playtime_last_sample = 0;
  g_root = user_data_root.empty() ? std::filesystem::path{} : user_data_root / "Progression";
  g_journal.clear();
  g_xp_device=xp_sync::LoadDevice(device_id_file);
  g_xp_owner=0;g_xp_active=false;g_xp_shared=g_xp_sources=0;ResetSharedPlaytime();g_xp_next_scan={};++g_xp_scan_generation;
  g_progress = {};
  ++g_appearance_revision;g_appearance_cache.valid=false;
  g_notices.clear();
  g_notice_started = {};
}

void InstallProgressionMenu() {
  using Menu = rexglue_guide::Menu;
  rexglue_guide::AddMenu({
      .id = "uno.cosmetics",
      .title = "Cosmetics",
      .place = rexglue_guide::MenuPlace::kRightBlade,
      .build = [](Menu& menu) {
        const auto profile = rexglue_guide::live::Identity();
        std::lock_guard lock(g_mutex);
        if (g_root.empty()) return;
        SelectJournal(profile.signed_in ? profile.xuid : 0);
        const auto equipped = Appearance();
        const auto rank = RankAt(EffectiveXp());

        static const std::vector<std::string> categories{"Badges", "Frames", "Nameplates", "Flags"};
        static int category = 0;
        menu.Tabs("Category", &category, categories);
        auto status = "Level " + std::to_string(equipped.level);
        if (rank.prestige == kMasterPrestige) status += " \u00b7 Master Prestige";
        else if (rank.prestige) status += " \u00b7 Prestige " + std::to_string(rank.prestige);
        if (category == 0) menu.Text(status);

        const auto preview = [equipped](CosmeticPreview kind, unsigned id) -> Menu::PreviewPainter {
          return [equipped, kind, id](rexglue_guide::ui::Textures& textures, ImDrawList& draw,
                                      float x, float y, float size, bool expanded) {
            DrawCosmeticPreview(textures, draw, x, y, size, expanded, kind, id, equipped);
          };
        };
        const auto equip = [&](std::string_view label, Event event, CosmeticPreview kind, unsigned id,
                               bool unlocked, bool active, std::string_view requirement,
                               bool hide_preview = false) {
          if (menu.Button(label, Menu::Look{
                  .detail = unlocked ? (active ? "Equipped" : "") : "Locked",
                  .sub = unlocked ? "" : std::string(requirement),
                  .disabled = !unlocked,
                  .hint = std::string(requirement),
                  .preview = hide_preview ? Menu::PreviewPainter{} : preview(kind, id)})) {
            const auto now = std::time(nullptr);
            if (ProgressionOwner::From(profile) == ProgressionOwner::From(rexglue_guide::live::Identity()) &&
                Append(event, now, id)) {
              Apply(event, id);
              PublishAppearance(Appearance(), profile);
            }
          }
        };
        const auto event_rewards = [&](bool badges) {
          const auto kind = badges ? CosmeticPreview::Badge : CosmeticPreview::Frame;
          const auto event = badges ? Event::kEquipBadge : Event::kEquipFrame;
          const auto active = badges ? unsigned(equipped.badge) : unsigned(equipped.frame);
          menu.Header("Challenges");
          for (const auto& reward : ChallengeRewards()) {
            if (reward.badge != badges) continue;
            const auto source = std::string(reward.day) + " challenge. " + std::string(reward.objective);
            equip(reward.name, event, kind, reward.id, g_progress.challenge_rewards.contains(reward.id),
                  reward.id == active, source);
          }
          menu.Header("Holidays");
          for (unsigned i = 0; i < kHolidayRewards.size(); ++i) {
            const auto id = kFirstHolidayCosmetic + i;
            const auto& reward = kHolidayRewards[i];
            equip(badges ? reward.badge : reward.frame, event, kind, id, HasHoliday(id), id == active,
                  reward.earned);
          }
        };

        switch (category) {
          case 0: {
            constexpr std::array names{"No badge", "Wild Hand", "Reverse Rally", "First Deal",
                                       "Daily Double", "Deck Devotee", "Full Deck Trophy"};
            constexpr std::array sources{
                "", "Completed your first challenge in an earlier build.", "Play five days in a row.",
                "Reach the main menu before March 1, 2027, local time.",
                "Play ten days in a row.", "Play 30 days in a row.", "Unlock all 12 UNO achievements.",
            };
            for (unsigned i = 0; i < names.size(); ++i) {
              const auto badge = static_cast<ProgressionBadge>(i);
              const bool unlocked = Unlocked(badge);
              if (badge == ProgressionBadge::kWildHand && !unlocked) continue;
              equip(names[i], Event::kEquipBadge, CosmeticPreview::Badge, i, unlocked,
                    badge == equipped.badge, sources[i]);
            }
            menu.Header("Prestige Badge");
            for (unsigned tier = 0; tier <= kMasterPrestige; ++tier) {
              const auto name = tier ? PrestigeBadgeName(tier) : "No prestige badge";
              const auto source = tier == kMasterPrestige ? "Reach level 100 at Prestige 10."
                  : tier ? "Reach Prestige " + std::to_string(tier) + "." : "";
              equip(name, Event::kEquipPrestigeBadge, CosmeticPreview::Prestige, tier, tier <= rank.prestige,
                    tier == equipped.prestige_badge, source);
            }
            event_rewards(true);
            break;
          }
          case 1: {
            constexpr std::array names{"Default frame", "Seven-Card Streak", "Golden Draw", "Ruby Reverse",
                                       "Diamond Wild", "Last Card Legend", "First Deal Founder"};
            constexpr std::array sources{
                "Use UNO\u2019s original gamerpic border.", "Play seven days in a row.", "Reach level 10.",
                "Reach level 25.", "Reach level 50.", "Reach level 100.",
                "Reach the main menu before March 1, 2027, local time.",
            };
            for (unsigned i = 0; i <= unsigned(ProgressionFrame::kNightShift); ++i) {
              const auto frame = static_cast<ProgressionFrame>(i);
              const bool unlocked = Unlocked(frame, rank);
              if (frame == ProgressionFrame::kNightShift && !unlocked) continue;
              const auto tier = i < names.size() ? 0 : i - unsigned(ProgressionFrame::kPrestige1) + 1;
              const auto name = i < names.size() ? std::string_view(names[i])
                  : frame == ProgressionFrame::kNightShift ? "Night Shift" : PrestigeBadgeName(tier);
              const auto source = i < sources.size() ? std::string(sources[i])
                  : frame == ProgressionFrame::kNightShift ? "Completed five challenges in an earlier build."
                  : frame == ProgressionFrame::kMasterPrestige ? "Reach level 100 at Prestige 10."
                  : "Reach Prestige " + std::to_string(tier) + ".";
              equip(name, Event::kEquipFrame, CosmeticPreview::Frame, i, unlocked, frame == equipped.frame,
                    source);
            }
            event_rewards(false);
            break;
          }
          case 2: {
            constexpr std::array names{"Default Blue", "Coral", "Mint", "Lavender", "Amber", "Ice", "Pearl"};
            constexpr auto unlocks = rexglue_guide::net::kUnoNameplatePrestige;
            static_assert(names.size() == unlocks.size());
            for (unsigned i = 0; i < names.size(); ++i) {
              const auto source = i ? "Reach Prestige " + std::to_string(unlocks[i]) + "." : "";
              equip(names[i], Event::kEquipNameplate, CosmeticPreview::Nameplate, i, UnlockedNameplate(i, rank),
                    i == equipped.nameplate, source);
            }
            menu.Header("Seasonal rewards");
            for (unsigned i = 0; i < kSeasonRules.size(); ++i) {
              const auto id = kSeasonNameplateStart + i;
              const auto& season = kSeasonRules[i];
              const bool unlocked = UnlockedNameplate(id, rank);
              const auto title = unlocked ? std::string(season.reward) : std::string(season.name) + " reward";
              equip(title, Event::kEquipNameplate, CosmeticPreview::Nameplate, id, unlocked,
                    id == equipped.nameplate, "Complete the " + std::string(season.name) + " Challenge.", !unlocked);
            }
            break;
          }
          case 3: {
            static const auto order = [] {
              std::array<unsigned, kCountryFlagNames.size()> ids{};
              for (unsigned i = 0; i < ids.size(); ++i) ids[i] = i + 1;
              // United States, Canada and United Kingdom first, everything else A to Z.
              const auto rank = [](std::string_view name) {
                return name == "United States (US)" ? 0 : name == "Canada (CA)" ? 1 : name == "United Kingdom (GB)" ? 2 : 3;
              };
              std::sort(ids.begin(), ids.end(), [rank](unsigned a, unsigned b) {
                const auto left = kCountryFlagNames[a - 1], right = kCountryFlagNames[b - 1];
                return rank(left) != rank(right) ? rank(left) < rank(right) : left < right;
              });
              return ids;
            }();
            const auto folded = [](std::string_view text) {
              std::string result(text);
              for (auto& ch : result) {
                if (ch >= 'A' && ch <= 'Z') ch = char(ch + 'a' - 'A');
              }
              return result;
            };
            static std::string query;
            // The search lasts while the list is on screen: come back and it's empty.
            static int shown = 0;
            const int frame = ImGui::GetFrameCount();
            if (frame - shown > 2) query.clear();
            shown = frame;
            menu.TextField("Find country", &query, 32);
            equip("Off", Event::kFlag, CosmeticPreview::Flag, 0, true, !equipped.country_flag, "");
            const auto search = folded(query);
            for (const unsigned id : order) {
              const auto name = kCountryFlagNames[id - 1];
              if (!search.empty() && folded(name).find(search) == std::string::npos) continue;
              equip(name, Event::kFlag, CosmeticPreview::Flag, id, true, id == equipped.country_flag, "");
            }
            break;
          }

        }
      },
  });
}

std::string_view PrestigeBadgeName(unsigned tier) {
  constexpr std::array<std::string_view, kMasterPrestige> names{
      "Fresh Shuffle", "Double Draw", "Turnabout", "Skip Circuit", "Color Captain",
      "Wild Ace", "Draw Four Vanguard", "Reverse Royal", "Last Card Ace", "Table Legend",
      "Crowned Wild"};
  return tier && tier <= names.size() ? names[tier - 1] : std::string_view{};
}

void RecordProgressionVisit() { Record(Event::kVisit); }
void RecordProgressionPlay(std::optional<unsigned> card_color) { Record(Event::kPlay, 0, 0, card_color); }
void RecordProgressionMatch(std::optional<bool> won, std::optional<unsigned> deck) {
  Record(Event::kMatch, 0, 0, {}, won, deck);
}
void RecordAchievementCompletion() {
  const auto profile = rexglue_guide::live::Identity();
  const auto now = std::time(nullptr);
  if (now <= 0) return;
  std::lock_guard lock(g_mutex);
  if (g_root.empty()) return;
  SelectJournal(profile.signed_in ? profile.xuid : 0);
  if (!g_progress.all_achievements && Append(Event::kAchievementCompletion, now, 1)) {
    Apply(Event::kAchievementCompletion, 1);
    g_notices.push_back({{}, "New badge unlocked!\nFull Deck Trophy"});
  }
}
void RecordProgressionChallenge(int64_t day, unsigned reward_id, ProgressionOwner owner) {
  Record(Event::kChallenge, day, reward_id, {}, {}, {}, owner);
}

ProgressionNotice CurrentProgressionNotice() {
  const bool cosmetics = CosmeticsVisible();
  std::lock_guard lock(g_mutex);
  if (g_notices.empty()) return {};
  const auto now = Clock::now();
  if (g_notice_started != Clock::time_point{} && now - g_notice_started >= 3s) {
    g_notices.pop_front();
    g_notice_started = {};
  }
  while (!cosmetics && !g_notices.empty() && g_notices.front().text.empty()) {
    g_notices.pop_front();
    g_notice_started = {};
  }
  if (g_notices.empty()) return {};
  if (g_notice_started == Clock::time_point{}) g_notice_started = now;
  const float remaining = std::chrono::duration<float>(3s - (now - g_notice_started)).count();
  const auto& notice = g_notices.front();
  return {cosmetics ? notice.text + notice.cosmetic : notice.text, std::clamp(remaining / 0.7f, 0.0f, 1.0f)};
}

std::string FavoriteRecordedColor(const std::array<uint64_t, 4>& counts) {
  // These are the labels from the TU5 card-to-string table, in native enum order.
  constexpr std::array<std::string_view, 4> names{"Yellow", "Red", "Blue", "Green"};
  const auto high = *std::max_element(counts.begin(), counts.end());
  if (!high) return {};
  std::string result;
  for (size_t i = 0; i < names.size(); ++i) {
    if (counts[i] != high) continue;
    if (!result.empty()) result += " / ";
    result += names[i];
  }
  return result;
}

std::string FavoriteRecordedDeck(const std::array<uint64_t, 5>& counts) {
  constexpr std::array<std::string_view, 5> names{
      "Standard", "35th Anniversary", "Project Gotham Racing 3", "Kameo", "Street Fighter II"};
  const auto high = *std::max_element(counts.begin(), counts.end());
  if (!high) return {};
  std::string result;
  for (size_t i = 0; i < names.size(); ++i) {
    if (counts[i] != high) continue;
    if (!result.empty()) result += " / ";
    result += names[i];
  }
  return result;
}

ProgressionScorecard CurrentProgressionScorecard() {
  const auto profile = rexglue_guide::live::Identity();
  std::lock_guard lock(g_mutex);
  if (!g_root.empty()) SelectJournal(profile.signed_in ? profile.xuid : 0);
  const auto appearance = Appearance();
  unsigned within = EffectiveXp() % kCycleXp;
  for (unsigned level = 1; level < appearance.level && within >= LevelCost(level); ++level) {
    within -= LevelCost(level);
  }
  const float fraction = appearance.level >= kMaxLevel ? 1.0f :
      std::clamp(float(within) / float(LevelCost(appearance.level)), 0.0f, 1.0f);
  auto played = g_progress.playtime_ms;
  if(g_xp_active&&g_shared_time_valid){
    // Add local records written since the last merge only once. Pending
    // samples below are not in any saved journal yet.
    played=xp_sync::CombinedLocalTime(g_shared_time,g_shared_local_anchor,played);
  }
  const uint64_t playtime_owner = profile.signed_in ? profile.xuid : kOfflinePlaytimeOwner;
  if (const auto it=g_playtime_pending.find(playtime_owner); it!=g_playtime_pending.end())
    played = recomp::playtime::Add(played,it->second);
  return {appearance, fraction, g_progress.completed_matches, std::string(g_progress.most_recent_badge),
          FavoriteRecordedColor(g_progress.color_plays), g_progress.recorded_wins, g_progress.recorded_losses,
          FavoriteRecordedDeck(g_progress.deck_plays), recomp::playtime::Format(played),
          g_xp_active ? (g_xp_sources > 1 ? std::to_string(g_xp_sources)+" devices (shared saves)" : "Shared saves ready") : "Local only",
          g_xp_active&&g_shared_time_valid&&g_shared_time_sources>1?"Combined shared saves":"Recorded on this installation"};
}

ProgressionAppearance CurrentProgressionAppearance() {
  const auto now = Clock::now();
  std::lock_guard lock(g_mutex);
  static auto next_profile_read = Clock::time_point{};
  const auto profile = rexglue_guide::live::Identity();
  const auto owner_xuid = profile.signed_in ? profile.xuid : 0;
  if (g_root.empty()) return {};
  if (g_journal.empty() || owner_xuid != g_xp_owner || now >= next_profile_read) {
    SelectJournal(owner_xuid);
    next_profile_read = now + 1s;
  }
  const auto owner=ProgressionOwner::From(profile);
  // Render frames with unchanged progress must not repeat the rank and
  // unlock scan or rewrite the same relay cosmetics under another lock.
  if(owner!=ProgressionOwner::From(rexglue_guide::live::Identity()))return {};
  if(g_appearance_cache.Matches(g_appearance_revision,owner))return g_appearance_cache.value;
  const auto appearance=Appearance();
  if(owner!=ProgressionOwner::From(rexglue_guide::live::Identity()))return {};
  PublishAppearance(appearance,profile);
  g_appearance_cache.Store(g_appearance_revision,owner,appearance);
  return appearance;
}

}  // namespace uno
