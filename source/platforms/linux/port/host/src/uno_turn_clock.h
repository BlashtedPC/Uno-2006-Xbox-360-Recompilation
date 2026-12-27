#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
namespace uno::turn_clock {
// Uses the original TU5 board deadline and game clock, in milliseconds.
// Mirrors stock unsigned deadline comparison and never advances a turn.
constexpr std::optional<unsigned> Seconds(uint32_t state,uint32_t now,uint32_t deadline,
                                         uint32_t seats,uint32_t local,uint32_t active,bool ordinary,bool online) {
  if(state!=1 || !ordinary || !online || seats<2 || seats>4 || local>=seats ||
     active!=local || deadline<=now)return {};
  const uint32_t delta=deadline-now;
  if(delta>600000)return {}; // reject stale/malformed board data
  return (delta+999u)/1000u;
}
struct Sample {
  uint64_t scene=0;
  unsigned seconds=0;
  std::chrono::steady_clock::time_point captured{};
  bool Fresh(uint64_t current,std::chrono::steady_clock::time_point now)const{
    return current && current==scene && seconds && now>=captured &&
           now-captured<std::chrono::milliseconds(250);
  }
};
}
