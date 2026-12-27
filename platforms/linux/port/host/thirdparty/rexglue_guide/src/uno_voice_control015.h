#pragma once
#include <atomic>
#include <chrono>
#include <rex/settings_registry.h>
namespace rexglue_guide::voice015 {
class Settings final: public rex::SettingOwner {
 public:
  Settings():SettingOwner("uno"){}
  REX_SETTING(bool, voice_chat, false, "Enable online voice chat");
  REX_SETTING(bool, voice_open_mic, false, "Transmit without holding talk key");
  REX_SETTING(bool, voice_friends_only, false, "Limit voice chat to RexLiveless friends");
  REX_SETTING(rex::i32, voice_chat_volume, 100, "Incoming voice volume", rex::Range{0,100});
  REX_SETTING(std::string, push_to_talk_key, "T", "Hold this key to transmit voice");
};
inline Settings settings;
inline std::atomic<int64_t> ptt_lease{0};
inline int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline void SamplePtt(bool held) { ptt_lease.store(held?NowMs():0,std::memory_order_release); }
inline bool PttHeld() { const auto t=ptt_lease.load(std::memory_order_acquire),now=NowMs();return t>0&&now>=t&&now-t<=200; }
}
