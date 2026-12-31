#pragma once
// Reuse the title's original six-category Guide settings presentation, using
// actual SDK 0.15 names rather than editing an incompatible legacy TOML file.
#include "../thirdparty/rexglue_guide/lang/guide_fonts.h"
#include <rex/settings_registry.h>
#include "uno_key_layout.h"
#include "uno_wii_runtime.h"
#include <rexglue_guide/guide.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
namespace uno {
class GuideSettings015 {
 using Menu=rexglue_guide::Menu;
 struct Row {const char* group;const char* label;const char* key;};
 static constexpr Row rows_[]{
 {"Display","Language","uno.language"},
 {"Display","Window Mode","ui.fullscreen"},{"Display","Monitor","ui.monitor"},
 {"Display","Card Counter","uno.card_counter"},{"Display","Show Cosmetics","uno.show_cosmetics"},{"Display","Show FPS","uno.show_fps"},
 {"Display","Show Clock","uno.show_clock"},
 {"Display","Show Daily Ticker","uno.show_ticker"},
 {"Display","Show Active Matches","uno.show_active_matches"},
 {"Display","Show Welcome Message","uno.show_welcome"},
 {"Display","Show Credits","uno.show_credits"},
 {"Display","Show Weekend Challenge","uno.show_weekend_challenge"},
 {"Display","Show Seasonal Challenge","uno.show_seasonal_challenge"},
 {"Display","Show Unlock Notifications","uno.show_unlock_notices"},
 {"Display","Skip Intro Videos","uno.skip_intro"},
 {"Display","Display resolution (restart recommended)","ui.resolution"},
 {"Display","Render resolution","uno.render_resolution"},

  
 
 
 {"Display","Color-Vision Support","gpu.d3d12.color_vision"},
 {"Display","High-Contrast Mode","gpu.d3d12.high_contrast"},
 {"Display","Color-Vision Support","gpu.vulkan.color_vision"},
 {"Display","High-Contrast Mode","gpu.vulkan.high_contrast"},
 {"Display","Card Shapes","uno.card_shapes"},
 {"Online","Show Other Players' Avatars","uno.show_other_avatars"},
 {"Audio","Mono Audio","apu.sdl.mono"},{"Audio","Mute audio","apu.mute"},{"Audio","Voice Chat","uno.voice_chat"},
 {"Audio","Voice Chat Volume (%)","uno.voice_chat_volume"},{"Audio","Open Microphone (optional)","uno.voice_open_mic"},
 {"Controls","Controller vibration","hid.vibration"},{"Controls","PS4/PS5 card-color light bar","uno.card_lightbar"},
 
 {"Controls","VR Virtual Screen","uno.vr_enabled"},{"Controls","VR Input Mode","uno.vr_input_mode"},{"Controls","VR Gaze Dwell (ms)","uno.vr_gaze_dwell_ms"},
 {"Controls","Steam trackpad mouse","uno.steam_trackpad"},{"Controls","GameCube / WaveBird Support","uno.gamecube_enabled"},{"Controls","Wii Remote Support","uno.wii_enabled"},{"Controls","Guide button","hid.guide_button"},
 {"Controls","Keyboard and mouse","hid.mnk_mode"},
 {"Keyboard & Mouse","RexLiveless Guide","uno.guide_key"},{"Keyboard & Mouse","Confirm / A","hid.keybind_a"},
 {"Keyboard & Mouse","Back / B","hid.keybind_b"},{"Keyboard & Mouse","X","hid.keybind_x"},
 {"Keyboard & Mouse","Y","hid.keybind_y"},{"Keyboard & Mouse","Left shoulder","hid.keybind_left_shoulder"},
 {"Keyboard & Mouse","Right shoulder","hid.keybind_right_shoulder"},{"Keyboard & Mouse","Left trigger","hid.keybind_left_trigger"},
 {"Keyboard & Mouse","Right trigger","hid.keybind_right_trigger"},{"Keyboard & Mouse","Left stick up","hid.keybind_lstick_up"},
 {"Keyboard & Mouse","Left stick down","hid.keybind_lstick_down"},{"Keyboard & Mouse","Left stick left","hid.keybind_lstick_left"},
 {"Keyboard & Mouse","Left stick right","hid.keybind_lstick_right"},{"Keyboard & Mouse","Left stick press","hid.keybind_lstick_press"},
 {"Keyboard & Mouse","Right stick up","hid.keybind_rstick_up"},{"Keyboard & Mouse","Right stick down","hid.keybind_rstick_down"},
 {"Keyboard & Mouse","Right stick left","hid.keybind_rstick_left"},{"Keyboard & Mouse","Right stick right","hid.keybind_rstick_right"},
 {"Keyboard & Mouse","Right stick press","hid.keybind_rstick_press"},{"Keyboard & Mouse","D-pad up","hid.keybind_dpad_up"},
 {"Keyboard & Mouse","D-pad down","hid.keybind_dpad_down"},{"Keyboard & Mouse","D-pad left","hid.keybind_dpad_left"},
 {"Keyboard & Mouse","D-pad right","hid.keybind_dpad_right"},{"Keyboard & Mouse","Pause","hid.keybind_start"},
 {"Keyboard & Mouse","Back / Select","hid.keybind_back"},{"Keyboard & Mouse","Lobby Start","uno.lobby_start_key"},
 {"Keyboard & Mouse","Push to talk","uno.push_to_talk_key"},
 {"Privacy","Streamer Mode","uno.streamer_mode"},{"Privacy","Local OBS Overlay","uno.obs_overlay"},
 {"Privacy","Discord Rich Presence","uno.discord_presence"}};
 static bool Editable(const rex::SettingBase& f){ return !f.IsFrozen() && f.GetLayer()!=rex::SettingLayer::kEnvironment && f.GetLayer()!=rex::SettingLayer::kCommandLine; }
 public:
 explicit GuideSettings015(std::filesystem::path cfg):cfg_(std::move(cfg)){}
 void Draw(Menu& menu){
   static const std::vector<std::string> groups{"Display","Online","Audio","Controls","Keyboard & Mouse","Privacy"};
   menu.Tabs("Settings Categories",&group_,groups);
   if(group_>=0&&size_t(group_)<groups.size())for(const auto& r:rows_)if(groups[group_]==r.group)DrawRow(menu,r);
   if(group_==3&&uno::wii::runtime::Enabled()&&menu.Button("Calibrate Wii Pointer"))uno::wii::runtime::RequestCalibration(nullptr);
   menu.Text("Changes marked restart required take effect after reopening UNO.",Menu::Tone::kDim);
   if(!status_.empty())menu.Text(status_,failed_?Menu::Tone::kError:Menu::Tone::kDim);
   if(menu.Button("Save Settings",{.disabled=draft_.empty()}))Save();
   if(menu.Button("Discard Changes and Reload")){draft_.clear();status_.clear();failed_=false;}
   if(menu.Button("Restore Defaults")){for(const auto& r:rows_)if(const auto f=REX_SETTINGS().Find(r.key);f&&Editable(*f.value())){
       if(std::string_view(r.key)=="gpu.resolution_scale_x"){
         const auto y=REX_SETTINGS().Find("gpu.resolution_scale_y");
         if(!y||!Editable(*y.value()))continue;
         draft_["gpu.resolution_scale_y"]="1";
       }
       draft_[r.key]=f.value()->GetDefaultText();
     } status_="Defaults selected. Save Settings to keep them.";failed_=false;}
 }
 private:
 void DrawRow(Menu& menu,const Row& r){
   const auto found=REX_SETTINGS().Find(r.key);if(!found)return;const auto& f=*found.value();
   const std::string_view key(r.key);
   if(key=="uno.voice_chat"){
     menu.Button("Voice Chat",{.detail="Disabled",.disabled=true});
     menu.Text("RexLiveless does not currently support voice chat capabilities at this time.",Menu::Tone::kDim);
     return;
   }
   if(key=="uno.voice_chat_volume"||key=="uno.voice_open_mic"||key=="uno.push_to_talk_key")return;
   if(key=="gpu.vulkan.color_vision"||key=="gpu.vulkan.high_contrast"||
      key=="gpu.d3d12.color_vision"||key=="gpu.d3d12.high_contrast"){
     const bool vulkan_key=key.starts_with("gpu.vulkan.");
     const char* opposite=key.ends_with("color_vision")?
       (vulkan_key?"gpu.d3d12.color_vision":"gpu.vulkan.color_vision"):
       (vulkan_key?"gpu.d3d12.high_contrast":"gpu.vulkan.high_contrast");
     if(REX_SETTINGS().Find(opposite)){
       if(auto driver=REX_SETTINGS().Find("gpu.driver");driver){
         const bool vulkan=driver.value()->GetText()=="vulkan";
         if(vulkan!=vulkan_key)return;
       }else if(vulkan_key)return;
     }
   }
   const auto& c=f.GetConstraints();const auto type=f.GetType();
   std::string name=r.label;if(c.mode==rex::SettingMode::kRequiresRestart)name+=" (restart required)";
   auto value=f.GetText();if(auto it=draft_.find(r.key);it!=draft_.end())value=it->second;
   if(!Editable(f)){
     auto shown=uno::keys::IsKeySetting(r.key)?uno::keys::ToLayout(value):value;
     if(key=="uno.language"){
       shown="System language";
       for(auto code:guide_lang::kCodes)if(value==code)shown=guide_lang::LanguageName(code);
     }else if(key=="ui.fullscreen"){
       const auto exclusive=REX_SETTINGS().Find("ui.fullscreen_exclusive");
       shown=value!="true"?"Windowed":exclusive&&exclusive.value()->GetText()=="true"?"Fullscreen":"Borderless";
     }else if(key=="ui.monitor"){
       if(value=="0")shown="Default";
     }else if(type==rex::SettingType::kBool){
       shown=value=="true"||value=="1"?"On":"Off";
     }
     menu.Button(name,{.detail=shown,.disabled=true,.hint="Set at startup"});return;}
   auto set=[&](std::string v){if(v==f.GetText())draft_.erase(r.key);else draft_[r.key]=std::move(v);};
   if(key=="uno.language"){
     static const std::vector<std::string> codes=[]{std::vector<std::string> v{"system"};for(auto c:guide_lang::kCodes)v.emplace_back(c);return v;}();
     static const std::vector<std::string> labels=[]{std::vector<std::string> v{"System language"};for(auto c:guide_lang::kCodes)v.emplace_back(guide_lang::LanguageName(c));return v;}();
     int i=int(std::find(codes.begin(),codes.end(),value)-codes.begin());
     if(i>=int(codes.size()))i=0;
     if(menu.Choice("Language (restart required)",&i,labels)&&i>=0&&size_t(i)<codes.size())set(codes[i]);
     menu.Text("Sets the Guide's language, and UNO's own text where UNO has that language.",Menu::Tone::kDim);
     return;
   }
   if(key=="ui.fullscreen"){
     // Borderless covers the screen without changing its video mode.
     const auto exclusive=REX_SETTINGS().Find("ui.fullscreen_exclusive");if(!exclusive)return;
     auto x=exclusive.value()->GetText();if(auto it=draft_.find("ui.fullscreen_exclusive");it!=draft_.end())x=it->second;
     static const std::vector<std::string> modes{"Fullscreen","Borderless","Windowed"};
     int i=value!="true"?2:x=="true"?0:1;
     if(menu.Choice(name,&i,modes)&&i>=0&&i<3){
       set(i==2?"false":"true");
       const std::string wanted=i==0?"true":"false";
       if(wanted==exclusive.value()->GetText())draft_.erase("ui.fullscreen_exclusive");else draft_["ui.fullscreen_exclusive"]=wanted;
     }
     return;
   }
   if(key=="ui.monitor"){
     int count=0;SDL_free(SDL_GetDisplays(&count));
     std::vector<std::string> labels{"Default"};for(int n=1;n<=count;++n)labels.push_back(std::to_string(n));
     int i=int(std::strtol(value.c_str(),nullptr,10));if(i<0||i>=int(labels.size()))i=0;
     if(menu.Choice(name,&i,labels)&&i>=0&&size_t(i)<labels.size())set(std::to_string(i));
     return;
   }
   if(type==rex::SettingType::kBool){bool b=value=="true"||value=="1";if(menu.Toggle(name,&b))set(b?"true":"false");return;}
   if(std::string_view(r.key)=="uno.render_resolution"){
     static const std::vector<std::string> modes{"720p","1080p","1440p","4K","5K","8K"};
     int i=int(std::find(modes.begin(),modes.end(),value)-modes.begin());
     if(i>=int(modes.size()))i=0;
     if(menu.Choice(name,&i,modes)&&i>=0&&size_t(i)<modes.size())set(modes[i]);
     return;
   }
   if(std::string_view(r.key)=="ui.resolution"){
     std::vector<std::string> modes{"720p","1080p","1440p","4k"};
     auto it=std::find(modes.begin(),modes.end(),value);
     if(it==modes.end()){modes.push_back(value.empty()?"":value);it=modes.end()-1;}
     int i=int(it-modes.begin());
     auto labels=modes;for(auto& label:labels)if(label.empty())label="Existing native mode";
     if(menu.Choice(name,&i,labels)&&i>=0&&size_t(i)<modes.size())set(modes[i]);
     return;
   }
   if(std::string_view(r.key)=="gpu.resolution_scale_x"){
     const auto y=REX_SETTINGS().Find("gpu.resolution_scale_y");
     if(!y)return;
     const auto& yf=*y.value();
     auto y_value=yf.GetText();if(auto it=draft_.find("gpu.resolution_scale_y");it!=draft_.end())y_value=it->second;
     const int x=int(std::strtol(value.c_str(),nullptr,10)), yy=int(std::strtol(y_value.c_str(),nullptr,10));
     const bool mixed=x!=yy || x<1 || x>8;
     const auto detail=mixed?("Mixed ("+value+"x / "+y_value+"x)"):(value+"x");
     if(!Editable(yf)){menu.Button(name,{.detail=detail,.disabled=true,.hint="Set at startup"});return;}
     std::vector<std::string> labels;
     if(mixed)labels.push_back(detail);
     for(int scale=1;scale<=8;++scale)labels.push_back(std::to_string(scale)+"x");
     int i=mixed?0:x-1;
     if(menu.Choice(name,&i,labels)&&i>=0&&size_t(i)<labels.size()&&(!mixed||i>0)){
       const auto selected=std::to_string(i+(mixed?0:1));
       set(selected);
       if(selected==yf.GetText())draft_.erase("gpu.resolution_scale_y");
       else draft_["gpu.resolution_scale_y"]=selected;
     }
     return;
   }
   if(std::string_view(r.key)=="gpu.xenos.swap_post_effect"){
     // Only Off and standard FXAA are offered. Existing Extreme preferences are
     // staged as FXAA, not persisted until the player explicitly saves.
     if(value=="fxaa_extreme"){
       set("fxaa");value="fxaa";
       menu.Text("Legacy anti-aliasing will use standard FXAA after saving and restarting.",Menu::Tone::kDim);
     }
     const std::vector<std::string> labels{"Off","FXAA"};
     int i=value=="none"?0:1;
     if(menu.Choice(name,&i,labels)&&i>=0&&i<2)set(i==0?"none":"fxaa");
     return;
   }
   auto allowed=c.allowed;
   if(std::string_view(r.key)=="uno.steam_trackpad")allowed={"auto","steam-input","native-left","native-right"};
   if(std::string_view(r.key)=="uno.vr_input_mode")allowed={"controller","hands","gaze"};
   if(!allowed.empty()){const auto it=std::find(allowed.begin(),allowed.end(),value);int i=it==allowed.end()?0:int(it-allowed.begin());if(menu.Choice(name,&i,allowed)&&i>=0&&size_t(i)<allowed.size())set(allowed[i]);return;}
   if(std::string_view(r.key)=="gpu.d3d12.color_vision"||std::string_view(r.key)=="gpu.vulkan.color_vision"){
     const std::vector<std::string> modes{"Off","Deuteranopia","Protanopia","Tritanopia"};int i=std::clamp(int(std::strtol(value.c_str(),nullptr,10)),0,3);
     if(menu.Choice(name,&i,modes))set(std::to_string(i));return;
   }
   if(std::string_view(r.key)=="gpu.d3d12.hdr_brightness"||std::string_view(r.key)=="gpu.d3d12.hdr_black_millinits"){
     if(const auto hdr=REX_SETTINGS().Find("gpu.d3d12.hdr");!hdr||hdr.value()->GetText()!="true"){
       if(!draft_.contains("gpu.d3d12.hdr")||draft_.at("gpu.d3d12.hdr")!="true"){menu.Button(name,{.detail=value,.disabled=true,.hint="Enable HDR output first"});return;}
     }
     float v=float(std::strtol(value.c_str(),nullptr,10));
     if(c.min&&c.max&&menu.Slider(name,&v,float(*c.min),float(*c.max),5.f,"%.0f"))set(std::to_string(int(std::lround(v))));return;
   }
   if(std::string_view(r.key)=="uno.voice_chat_volume"){
     float v=std::clamp(float(std::strtol(value.c_str(),nullptr,10)),0.f,100.f);
     if(menu.Slider(name,&v,0.f,100.f,1.f,"%.0f%%"))set(std::to_string(std::clamp(int(std::lround(v)),0,100)));
     return;
   }
   if(std::string_view(r.key)=="uno.controller_deadzone_percent"){float v=float(std::strtol(value.c_str(),nullptr,10));if(menu.Slider(name,&v,0.f,99.f,1.f,"%.0f%%"))set(std::to_string(int(std::lround(v))));return;}
   if(c.min&&c.max&&*c.max>*c.min){
     const bool percent=std::string_view(r.key)=="hid.left_stick_deadzone";
     if(type==rex::SettingType::kF64){float v=float(std::strtod(value.c_str(),nullptr))*(percent?100.f:1.f);if(menu.Slider(name,&v,float(*c.min)*(percent?100.f:1.f),float(*c.max)*(percent?100.f:1.f),percent?1.f:0.f,percent?"%.0f%%":"%.2f"))set(std::to_string(v/(percent?100.f:1.f)));}
     else {int v=int(std::strtol(value.c_str(),nullptr,10));if(menu.Number(name,&v,int(*c.min),int(*c.max)))set(std::to_string(v));}return;
   }
   // Key names are shown and typed as the player's keyboard has them; the setting keeps the position.
   const bool keys=uno::keys::IsKeySetting(r.key);
   if(keys)value=uno::keys::ToLayout(value);
   if(type==rex::SettingType::kString&&menu.TextField(name,&value,96))set(keys?uno::keys::FromLayout(value):std::move(value));
 }
 void Save(){
   // No arbitrary keys, credentials or paths are writable here. Avoid writing
   // an existing 1.x file; this cfg is the title's validated private/2.x root.
   if(!cfg_.is_absolute()){status_="Settings path is unavailable.";failed_=true;return;}
   bool restart=false;std::vector<std::pair<std::string,std::string>> changed;
   for(const auto& [key,value]:draft_){const auto f=REX_SETTINGS().Find(key);const auto old=f?f.value()->GetText():std::string{};if(!f||!Editable(*f.value())||!REX_SETTINGS().SetText(key,value)){
       for(auto it=changed.rbegin();it!=changed.rend();++it)(void)REX_SETTINGS().SetText(it->first,it->second);
       status_="Could not apply "+key+". Review your settings.";failed_=true;return;}
     changed.emplace_back(key,old);restart|=(key=="ui.resolution"||key=="uno.language"||f.value()->GetConstraints().mode==rex::SettingMode::kRequiresRestart);
   }
   if(!REX_SETTINGS().Save(cfg_)){for(auto it=changed.rbegin();it!=changed.rend();++it)(void)REX_SETTINGS().SetText(it->first,it->second);status_="Could not save settings. Try again.";failed_=true;return;}
   draft_.clear();status_=restart?"Saved. Restart UNO to apply the marked settings.":"Settings saved.";failed_=false;
 }
 std::filesystem::path cfg_;int group_{};std::map<std::string,std::string> draft_;std::string status_;bool failed_{};
};
}







