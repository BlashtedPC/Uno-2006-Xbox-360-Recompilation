#pragma once
#include <cstdint>
#include <chrono>
#include <string>
namespace rexglue_guide::session_scope {
template<class Clock,class Duration>
constexpr bool ShouldStartListingProbe(bool signed_in,bool inflight,typename Clock::time_point now,
    typename Clock::time_point last,Duration refresh,typename Clock::time_point retry_at) {
  return signed_in && !inflight && now>=retry_at && now-last>=refresh;
}
// Keep only account identity and issuing endpoint, not roster or relay state.
// A token is already held in the in-memory network snapshot; never persist/log it.
struct Owner {
 uint64_t xuid=0;
 std::string host, token;
 uint16_t port=0;
 bool tls=false;
 template<class Snapshot> static Owner Capture(const Snapshot& s){
  if(!s.signed_in || !s.me.xuid || s.token.empty() || s.server_host.empty())return {};
  return {s.me.xuid,s.server_host,s.token,s.server_port,s.server_tls};
 }
 template<class Snapshot> bool Matches(const Snapshot& s)const{
  return xuid && s.signed_in && s.me.xuid==xuid && !token.empty() && s.token==token &&
         s.server_host==host && s.server_port==port && s.server_tls==tls;
 }
};
}
