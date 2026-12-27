#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

struct ImDrawList;
namespace rexglue_guide::ui { class Textures; }

namespace uno {

struct ProgressionNotice {
  std::string text;
  float opacity = 0;
};

enum class ProgressionFrame : uint8_t {
  kNone, kHotStreak, kGold, kRuby, kDiamond, kChampion, kFounder,
  kPrestige1, kPrestige2, kPrestige3, kPrestige4, kPrestige5,
  kPrestige6, kPrestige7, kPrestige8, kPrestige9, kPrestige10, kMasterPrestige, kNightShift,
};
enum class ProgressionBadge : uint8_t {
  kNone, kWildHand, kReverseRally, kFounder, kDailyDouble, kDeckDevotee, kFullDeckTrophy,
};

inline constexpr unsigned kFirstChallengeCosmetic = 32;
inline constexpr unsigned kLastChallengeCosmetic = 87;

struct ChallengeReward {
  unsigned id = 0;
  bool badge = false;
  std::string_view name;
  std::string_view day;
  std::string_view objective;
};

std::span<const ChallengeReward> ChallengeRewards();
const ChallengeReward* FindChallengeReward(unsigned id);

inline constexpr unsigned kFirstHolidayCosmetic = 96;
enum class Holiday : uint8_t { NewYear, Valentines, StPatrick, Easter, Independence,
                               Halloween, Thanksgiving, Christmas, Count };
struct HolidayReward {
  const char* badge;
  const char* frame;
  const char* earned;
};

const HolidayReward* FindHolidayReward(unsigned id);
inline constexpr unsigned kMasterPrestige = 11;
struct ProgressionAppearance {
  unsigned level = 1;
  ProgressionBadge badge = ProgressionBadge::kNone;
  ProgressionFrame frame = ProgressionFrame::kNone;
  unsigned prestige = 0;
  unsigned prestige_badge = 0;
  uint8_t country_flag = 0;
  uint8_t nameplate = 0;
};

struct ProgressionScorecard {
  ProgressionAppearance appearance;
  float level_fraction = 0;
  unsigned completed_matches = 0;
  std::string most_recent_badge;
  std::string most_played_color;
  unsigned recorded_wins = 0, recorded_losses = 0;
  std::string favorite_deck;
  std::string total_time_played;
  std::string xp_source;
  std::string playtime_source;
};
ProgressionScorecard CurrentProgressionScorecard();

enum class CosmeticPreview { Badge, Frame, Prestige, Flag, Nameplate };
void DrawCosmeticPreview(rexglue_guide::ui::Textures&, ImDrawList&, float x, float y, float size,
                         bool expanded, CosmeticPreview, unsigned id, ProgressionAppearance equipped);

struct SeasonalChallenge {
  std::string_view season;
  std::string_view objective;
  std::string_view reward;
  std::string dates;
  int year = 0;
  unsigned progress = 0;
  unsigned target = 0;
};

SeasonalChallenge CurrentSeasonalChallenge();
bool RecordSeasonResult(uint64_t xuid, std::optional<bool> won);

bool CosmeticsVisible();
void SetCosmeticsVisible(bool visible);

void SampleProgressionPlaytime(bool active, uint64_t runtime);
void FlushProgressionPlaytime();
void SetProgressionRoot(const std::filesystem::path& user_data_root,const std::filesystem::path& device_id_file = {});
void InstallProgressionMenu();
void RecordProgressionVisit();
void RecordProgressionPlay(std::optional<unsigned> card_color = std::nullopt);
void RecordProgressionMatch(std::optional<bool> won = std::nullopt,
                            std::optional<unsigned> deck = std::nullopt);
void RecordAchievementCompletion();
// Bind a completed community challenge to the exact account that earned it.
struct ProgressionOwner {
  uint64_t xuid = 0, generation = 0;
  bool signed_in = false;
  bool operator==(const ProgressionOwner&) const = default;
  template<class Identity> static ProgressionOwner From(const Identity& p) {
    return {p.signed_in ? p.xuid : 0, p.generation, p.signed_in};
  }
};
void RecordProgressionChallenge(int64_t day, unsigned reward_id, ProgressionOwner owner);
ProgressionNotice CurrentProgressionNotice();
ProgressionAppearance CurrentProgressionAppearance();
std::string_view PrestigeBadgeName(unsigned tier);

}  // namespace uno
