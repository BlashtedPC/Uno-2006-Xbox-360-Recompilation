#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace uno::android_hud {
// Android UI thread publishes one normalized snapshot, so a render thread
// never queries the View hierarchy or SDL's main-thread-only window API.
// All zero is a valid published no-inset rectangle. An explicit sentinel
// distinguishes it from a fresh process or invalid JNI geometry.
inline constexpr uint64_t kUnknownInsets=~uint64_t{0};
inline std::atomic<uint64_t> insets{kUnknownInsets};
constexpr bool Known(uint64_t value) { return value!=kUnknownInsets; }
constexpr uint64_t Pack(int w,int h,int left,int top,int right,int bottom) {
  if(w<=0||h<=0||left<0||top<0||right<0||bottom<0||
     int64_t(left)+right>int64_t(w)/2||int64_t(top)+bottom>int64_t(h)/2)return kUnknownInsets;
  const auto fraction=[](int value,int size) -> uint64_t {
    return (uint64_t(value)*65535u+uint64_t(size)/2)/uint64_t(size);
  };
  return fraction(left,w)|(fraction(top,h)<<16)|(fraction(right,w)<<32)|(fraction(bottom,h)<<48);
}
// Insets in full viewport coordinates. Intersect the original 960x540
// guest image with the OS/corner-safe rectangle, never stretch the game.
constexpr std::array<float,4> ContentInsets(float width,float height,std::array<float,4> safe) {
  const float scale=std::min(width/960.f,height/540.f);
  const float pillar=std::max(0.f,(width-960.f*scale)*.5f);
  const float letter=std::max(0.f,(height-540.f*scale)*.5f);
  safe[0]=std::max(safe[0],pillar);safe[2]=std::max(safe[2],pillar);
  safe[1]=std::max(safe[1],letter);safe[3]=std::max(safe[3],letter);
  return safe;
}
constexpr std::array<float,4> Resolve(uint64_t value,float width,float height,float guard) {
  if(!Known(value))return {guard,guard,guard,guard};
  const auto edge=[&](int bit,float size){return std::max(guard,float((value>>bit)&0xffffu)*size/65535.f);};
  return {edge(0,width),edge(16,height),edge(32,width),edge(48,height)};
}
}
