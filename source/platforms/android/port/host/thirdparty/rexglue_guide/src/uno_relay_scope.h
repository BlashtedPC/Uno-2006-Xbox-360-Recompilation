#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include "backend.h"
namespace rexglue_guide::relay_scope {
struct Owner {
  uint64_t xuid=0;
  uint64_t generation=0;
  explicit operator bool() const {return xuid!=0 && generation!=0;}
  friend bool operator==(const Owner&,const Owner&)=default;
  static Owner Capture(AccountIdentity i) {
    return i.signed_in && i.xuid && i.generation ? Owner{i.xuid,i.generation} : Owner{};
  }
  bool Matches(AccountIdentity i) const {return static_cast<bool>(*this) && *this==Capture(i);}
};
inline constexpr int PeerPollMilliseconds(bool has_peers) {return has_peers?10:50;}
inline std::optional<std::array<uint8_t,16>> DecodeKey(std::string_view text){
  if(text.size()!=32)return {};
  auto digit=[](char c)->int {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
  };
  std::array<uint8_t,16> result{};
  for(size_t i=0;i<result.size();++i){const int a=digit(text[2*i]),b=digit(text[2*i+1]);if(a<0||b<0)return {};result[i]=uint8_t((a<<4)|b);}
  return result;
}
}
