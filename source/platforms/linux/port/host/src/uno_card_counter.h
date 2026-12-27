#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
namespace uno {
struct CardCounterSample {
  uint64_t scene{}; unsigned count{};
  float left{},right{};
  std::chrono::steady_clock::time_point at{};
  static std::optional<CardCounterSample> Make(uint64_t scene,float count,float deck_x,float first_x,float last_x,std::chrono::steady_clock::time_point at) {
    if(!scene||!std::isfinite(count)||count<1||count>108||std::floor(count)!=count||
       !std::isfinite(deck_x)||!std::isfinite(first_x)||!std::isfinite(last_x))return {};
    // Native deck fans to the left; leave a generous guard for the card's
    // rotation and animated edges. Hide when the gap is not actually clear.
    auto left=std::max(12.f,deck_x+10.f);
    auto right=std::min(635.f,std::min(first_x,last_x)-5.f);
    if(right-left<20.f){if(deck_x<160.f||std::min(first_x,last_x)<125.f)return {};left=12.f;right=100.f;}
    return CardCounterSample{scene,static_cast<unsigned>(count),left,right,at};
  }
  bool Fresh(uint64_t active,std::chrono::steady_clock::time_point now) const {
    return active==scene&&active&&now>=at&&now-at<std::chrono::milliseconds(250);
  }
};
}

