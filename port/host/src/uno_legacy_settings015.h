#pragma once
// Import only explicitly supported preferences from the previous local UNO settings.
// No ownership, license, credentials, file path or account values are imported.
#include <filesystem>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <toml++/toml.hpp>
#include <rex/settings_registry.h>

namespace uno::legacy015 {
inline std::string ScalarText(const toml::node& value) {
  if(const auto v=value.value_exact<std::string>())return *v;
  if(const auto v=value.value_exact<bool>())return *v?"true":"false";
  if(const auto v=value.value_exact<int64_t>())return std::to_string(*v);
  if(const auto v=value.value_exact<double>())return std::isfinite(*v)?std::to_string(*v):std::string{};
  return {};
}
// Old launcher cloud backups can restore the original 1.x TOML on a different PC.
 // Only game/presentation preferences may seed a fresh managed 2.0 config;
 // device render, hardware/input bindings, camera, microphone, and local settings stay local.
 inline constexpr bool PortableLegacyPreference(std::string_view key) {
   return key=="uno.show_cosmetics"||key=="uno.show_other_avatars"||key=="uno.show_fps"||
          key=="uno.card_counter"||key=="uno.streamer_mode"||key=="uno.discord_presence"||
          key=="uno.hide_remote_video"||key=="uno.video_friends_only";
 }
 inline size_t Import(rex::SettingsRegistry& settings,const std::filesystem::path& old_path,const std::filesystem::path& new_path,bool portable_only=false) {
  namespace fs=std::filesystem;
  if(!old_path.is_absolute()||!new_path.is_absolute()||old_path==new_path)return 0;
  std::error_code ec;
  if(fs::exists(new_path,ec)||ec)return 0; // Never replace an existing 2.0 config.
  const auto size=fs::file_size(old_path,ec);
  if(ec||!size||size>1024*1024||!fs::is_regular_file(fs::symlink_status(old_path,ec))||ec)return 0;
  std::string bytes(static_cast<size_t>(size),'\0');
  std::ifstream stream(old_path,std::ios::binary);if(!stream.read(bytes.data(),bytes.size())||stream.peek()!=std::char_traits<char>::eof())return 0;
  size_t applied=0;
  try {
    const auto cfg=toml::parse(bytes);
    auto apply=[&](std::string_view legacy,std::string_view current){
      if(portable_only&&!PortableLegacyPreference(current))return;
      const auto* value=cfg.get(legacy);auto field=settings.Find(current);
      if(!value)return;
      if(field&&(*field)->GetLayer()>rex::SettingLayer::kFile)return;
      const auto text=ScalarText(*value);
      if(text.empty()&&!value->is_string())return;
      if(settings.SetText(rex::SettingLayer::kFile,current,text))++applied;
    };
    constexpr std::pair<std::string_view,std::string_view> keys[]{
      {"bind_guide","uno.guide_key"},{"uno_show_cosmetics","uno.show_cosmetics"},{"uno_show_other_avatars","uno.show_other_avatars"},
      {"uno_card_counter","uno.card_counter"},{"uno_gamecube_enabled","uno.gamecube_enabled"},{"uno_wii_enabled","uno.wii_enabled"},{"uno_show_fps","uno.show_fps"},{"uno_streamer_mode","uno.streamer_mode"},{"uno_obs_overlay","uno.obs_overlay"},
      {"uno_discord_presence","uno.discord_presence"},{"uno_hide_remote_video","uno.hide_remote_video"},{"uno_video_chat","uno.video_chat"},
      {"uno_video_friends_only","uno.video_friends_only"},{"uno_card_lightbar","uno.card_lightbar"},{"uno_lobby_start_key","uno.lobby_start_key"},
      {"uno_push_to_talk_key","uno.push_to_talk_key"},{"uno_voice_chat","uno.voice_chat"},
      {"mnk_mode","hid.mnk_mode"},{"mnk_mouse","hid.mnk_mouse"},{"controller_deadzone","hid.left_stick_deadzone"},
      {"fullscreen","ui.fullscreen"},{"window_width","ui.window_width"},{"window_height","ui.window_height"},
      {"resolution","ui.resolution"},{"resolution_scale","gpu.resolution_scale_x"},{"resolution_scale","gpu.resolution_scale_y"},
      {"video_mode_refresh_rate","ui.video_mode_refresh_rate"},{"gpu","gpu.driver"},{"anisotropic_override","gpu.anisotropic_override"},
      {"d3d12_allow_variable_refresh_rate_and_tearing","gpu.d3d12.allow_tearing"},{"vsync","gpu.vsync"},{"uno_hdr","gpu.d3d12.hdr"},{"uno_hdr_paper_white","gpu.d3d12.hdr_brightness"},{"uno_hdr_black_millinits","gpu.d3d12.hdr_black_millinits"},{"uno_color_vision","gpu.d3d12.color_vision"},{"uno_high_contrast","gpu.d3d12.high_contrast"},{"swap_post_effect","gpu.xenos.swap_post_effect"},{"uno_mono_audio","apu.sdl.mono"},{"audio_mute","apu.mute"}
    };
    for(const auto& [legacy,current]:keys)apply(legacy,current);
    constexpr std::string_view bindings[]{"keybind_a","keybind_b","keybind_x","keybind_y","keybind_left_shoulder","keybind_right_shoulder",
        "keybind_left_trigger","keybind_right_trigger","keybind_lstick_up","keybind_lstick_down","keybind_lstick_left","keybind_lstick_right",
        "keybind_lstick_press","keybind_rstick_up","keybind_rstick_down","keybind_rstick_left","keybind_rstick_right","keybind_rstick_press",
        "keybind_dpad_up","keybind_dpad_down","keybind_dpad_left","keybind_dpad_right","keybind_start","keybind_back"};
    for(auto key:bindings)apply(key,"hid."+std::string(key));
  }catch(const toml::parse_error&){return 0;}
  return applied;
}
}




