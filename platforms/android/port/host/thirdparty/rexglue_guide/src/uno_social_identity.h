#pragma once
#include <cstdint>
#include <optional>
#include <string_view>
namespace rexglue_guide::social {
enum class NameEvidence { Unknown, Match, Conflict };
inline bool CanMessage(uint64_t viewer, uint64_t current, uint64_t owner,
                       std::string_view tag, bool name_verified,
                       std::optional<uint64_t> friend_owner,
                       std::string_view peer_tag, std::optional<uint64_t> peer_owner,
                       NameEvidence host, NameEvidence board) {
  if (!viewer || current != viewer || !owner || owner == viewer || tag.empty() || !name_verified)
    return false;
  if (host == NameEvidence::Conflict || board == NameEvidence::Conflict) return false;
  if (friend_owner && *friend_owner != owner) return false;
  if (!peer_tag.empty() && peer_tag != tag) return false;
  if (peer_owner && *peer_owner != owner) return false;
  // Peer cosmetics supply a display-name hint, not server name authority.
  // Only friend records or fresh server listing/leaderboard evidence grant a send.
  return friend_owner == owner || host == NameEvidence::Match || board == NameEvidence::Match;
}
} // namespace rexglue_guide::social
