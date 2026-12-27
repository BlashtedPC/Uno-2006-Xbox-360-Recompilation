#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace uno::avatars {
enum class Reaction : uint8_t { kPlayCard, kWildColor, kDrawTwo, kDrawFour, kSkip, kReverse, kCallUno, kChallenge, kWin, kDrawCard };
namespace motion {
constexpr size_t kActions=10;
constexpr float Pi=3.14159265358979323846f;
struct Pose {float x{}, y{}, angle{}, scale{1.f}, mark{};};
struct Timing {float duration{}; int clip=-1; float sample{}; bool active{};};

constexpr bool Alnum(char c) {return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');}
constexpr char Lower(char c) {return c>='A'&&c<='Z'?char(c-'A'+'a'):c;}
inline bool Name(std::string_view value,std::string_view root) {
  // Match canonical aliases and bounded suffixes used by common Avatar exports,
  // never fuzzy-substring a clip (e.g. "notIdle" or "skipBreakfast").
  if(value.empty()||value.size()>160||root.empty())return false;
  size_t p=0;
  for(char c:value) {
    if(!Alnum(c))continue;
    if(p==root.size())break;
    if(Lower(c)!=root[p++])return false;
  }
  if(p!=root.size())return false;
  std::array<char,10> suffix{}; size_t seen=0,remain=0;
  for(char c:value) if(Alnum(c)){
    if(seen++<root.size())continue;
    if(remain==suffix.size())return false;
    suffix[remain++]=Lower(c);
  }
  if(remain==0)return true;
  std::string_view tail(suffix.data(),remain);
  if(tail.starts_with('u')&&tail.size()>1)tail.remove_prefix(1);
  if(!tail.empty()&&(tail[0]=='f'||tail[0]=='m'||tail[0]=='n'))tail.remove_prefix(1);
  return !tail.empty()&&tail.size()<=3&&std::all_of(tail.begin(),tail.end(),[](char c){return c>='0'&&c<='9';});
}

inline int Score(Reaction action,std::string_view value) {
  using namespace std::literals;
  constexpr std::array<std::array<std::string_view,5>,kActions> names{{
    {"playcard"sv,"cardplay"sv,"placecard"sv,"putcard"sv,""sv},
    {"wildcolor"sv,"wildcolorchange"sv,"colorchange"sv,"anticipatecolorchangeendhappy"sv,"anticipatecolorchange"sv},
    {"drawtwo"sv,"draw2"sv,"taketwocards"sv,"receivedrawtwo"sv,""sv},
    {"drawfour"sv,"draw4"sv,"takefourcards"sv,"receivedrawfour"sv,""sv},
    {"skip"sv,"skipturn"sv,"turnskipped"sv,""sv,""sv},
    {"reverse"sv,"reverseturn"sv,"switchdirection"sv,""sv,""sv},
    {"calluno"sv,"sayuno"sv,"unocall"sv,""sv,""sv},
    {"challenge"sv,"unochallenge"sv,""sv,""sv,""sv},
    {"wingame"sv,"victory"sv,"celebrate"sv,"cheer"sv,"win"sv},
    {"drawcard"sv,"takedraw"sv,"takecard"sv,"receivedraw"sv,"drawone"sv}
  }};
  const size_t i=size_t(action);if(i>=kActions)return 0;
  for(size_t j=0;j<names[i].size();++j)if(Name(value,names[i][j]))return int(10-j);
  return 0;
}
inline int IdleScore(std::string_view n) {
  return Name(n,"idle")?4:Name(n,"standingidle")?3:Name(n,"neutralidle")?2:Name(n,"idleoffscreen")?1:0;
}
inline bool Fidget(std::string_view n) {
  return Name(n,"fidgetcrosslegs")||Name(n,"fidgetjog")||Name(n,"fidgetturnlook")||Name(n,"fidget")||Name(n,"lookaround");
}
inline float Duration(Reaction a) {
  constexpr std::array<float,kActions> lengths{.65f,.94f,1.05f,1.15f,.77f,.90f,1.0f,1.15f,1.55f,.72f};
  return size_t(a)<kActions?lengths[size_t(a)]:0;
}
inline float Loop(float elapsed,float duration) {
  return std::isfinite(elapsed)&&elapsed>=0&&std::isfinite(duration)&&duration>0?std::fmod(elapsed,duration):0;
}
inline Timing OneShot(Reaction a,float elapsed,int clip,float clip_duration) {
  const bool use=clip>=0&&std::isfinite(clip_duration)&&clip_duration>0;
  const float duration=use?std::clamp(clip_duration,.30f,3.5f):Duration(a);
  if(!std::isfinite(elapsed)||elapsed<0||elapsed>=duration||duration<=0)return {duration,-1,0,false};
  // Long exports are played faster, short ones slower, rather than truncated or repeated.
  return {duration,use?clip:-1,use?clip_duration*(elapsed/duration):0,true};
}
inline Pose EventPose(Reaction a,float progress) {
  if(!std::isfinite(progress)||progress<=0||progress>=1)return {};
  float e=std::sin(Pi*progress);
  float wave=std::sin(2*Pi*progress),twice=std::sin(4*Pi*progress),thrice=std::sin(6*Pi*progress);
  switch(a) {
    case Reaction::kPlayCard:return {.06f*wave*e,-.09f*e,-.08f*e,1+.03f*e,.45f*e};
    case Reaction::kWildColor:return {.02f*twice*e,-.055f*e,.18f*wave*e,1+.15f*e,e};
    case Reaction::kDrawTwo:return {-.035f*e,.10f*std::abs(twice)*e,-.12f*e,1-.065f*e,.78f*e};
    case Reaction::kDrawFour:return {.05f*thrice*e,.115f*std::abs(thrice)*e,.20f*twice*e,1-.12f*e,.95f*e};
    case Reaction::kSkip:return {-.11f*e,.025f*e,-.20f*e,1-.09f*e,.75f*e};
    case Reaction::kReverse:return {.12f*wave*e,-.03f*e,.26f*wave*e,1+.04f*e,.90f*e};
    case Reaction::kCallUno:return {0,-.13f*e,.11f*e,1+.18f*e,e};
    case Reaction::kChallenge:return {.10f*e,-.055f*e,.23f*e,1+.085f*e,.84f*e};
    case Reaction::kWin:return {.04f*twice*e,-.17f*e,.12f*twice*e,1+.19f*e,e};
    case Reaction::kDrawCard:return {.03f*e,.075f*e,.09f*wave*e,1-.045f*e,.63f*e};
  }
  return {};
}
inline Pose IdlePose(float elapsed) {
  const float phase=Loop(elapsed,4.f)*Pi*.5f;
  return {.009f*std::sin(phase),-.012f*(.5f-.5f*std::cos(phase)),.009f*std::sin(phase),1,.0f};
}
inline Pose FidgetPose(float progress) {
  if(!std::isfinite(progress)||progress<=0||progress>=1)return {};
  const float e=std::sin(Pi*progress);
  return {.027f*e,-.013f*e,.075f*std::sin(2*Pi*progress)*e,1,0};
}
}
}
