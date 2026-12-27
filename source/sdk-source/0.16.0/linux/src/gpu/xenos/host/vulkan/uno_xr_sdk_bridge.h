#pragma once
#if defined(__linux__) && !defined(__ANDROID__)
#include "uno_xr_module_abi.h"
#include <dlfcn.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdlib>
#include <cfloat>
#include <cstring>
#include <string>
#include <string_view>
namespace uno::xrhost {

inline bool Enabled() {
  const char* value=std::getenv("UNO_VR_ENABLED");
  return value && (std::string_view(value)=="1" || std::string_view(value)=="true" || std::string_view(value)=="on");
}
class Module {
public:
  Module() {
    if(!Enabled()) return;
    std::array<char,4096> self{};
    auto n=readlink("/proc/self/exe",self.data(),self.size()-1);
    if(n<=0 || size_t(n)>=self.size()-1) return;
    std::string path(self.data(),size_t(n));
    const auto split=path.find_last_of('/');
    if(split==std::string::npos) return;
    path.resize(split+1);path+="libuno-vr.so";
    auto* h=dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL);
    if(!h) return;
    start=reinterpret_cast<decltype(start)>(dlsym(h,"UnoXrStartV1"));
    active=reinterpret_cast<decltype(active)>(dlsym(h,"UnoXrActiveV1"));
    stop=reinterpret_cast<decltype(stop)>(dlsym(h,"UnoXrStopV1"));
    frame=reinterpret_cast<decltype(frame)>(dlsym(h,"UnoXrFrameV1"));
    input=reinterpret_cast<decltype(input)>(dlsym(h,"UnoXrInputV1"));
    // Keep an optional loaded worker resident for process lifetime; unloading
    // any graphics runtime while a frame is in flight is unsupported.
  }
  bool ready() const {return start&&active&&stop&&frame&&input;}
  void StartOnce() {
    if(!ready() || started.exchange(true))return;
    int mode=0,dwell=1250;
    if(const char* v=std::getenv("UNO_VR_INPUT_MODE")){
      if(!std::strcmp(v,"hands"))mode=1;
      else if(!std::strcmp(v,"gaze"))mode=2;
    }
    if(const char* v=std::getenv("UNO_VR_GAZE_DWELL_MS")){
      int value=0;size_t n=std::strlen(v);
      const auto [last,ec]=std::from_chars(v,v+n,value);
      if(ec==std::errc{} && last==v+n && value>=750 && value<=5000)dwell=value;
    }
    start(mode,dwell);
  }
  decltype(&UnoXrStartV1) start{};
  decltype(&UnoXrActiveV1) active{};
  decltype(&UnoXrStopV1) stop{};
  decltype(&UnoXrFrameV1) frame{};
  decltype(&UnoXrInputV1) input{};
private:
  std::atomic<bool> started=false;
};
inline Module& Get(){static Module value;return value;}

template<class IO,class Key>
inline bool BeforeFrame(IO& io,bool focused,Key escape) {
  if(!Enabled())return false;
  auto& m=Get();if(!m.ready())return false;
  std::array<UnoXrEventV1,32> events{};
  const auto n=std::min<size_t>(m.input(events.data(),events.size()),events.size());
  // These ownership flags are used only by UNO's single primary ImGui window.
  static bool down=false,back=false,position=false;
  if(back){io.AddKeyEvent(escape,false);back=false;}
  if(!focused || !m.active()) {
    if(down){io.AddMouseButtonEvent(0,false);down=false;}
    if(position){io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);position=false;}
    return false;
  }
  for(size_t i=0;i<n;++i) {
    const auto e=events[i];
    const bool valid_position=e.position && e.u>=0 && e.u<1 && e.v>=0 && e.v<1 &&
       io.DisplaySize.x>0 && io.DisplaySize.y>0;
    if(valid_position) {
      io.AddMousePosEvent(e.u*io.DisplaySize.x,e.v*io.DisplaySize.y);position=true;
    } else if(e.type==0 || e.type==2) {
      if(position){io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);position=false;}
    }
    if(e.type==1 && valid_position && !down){io.AddMouseButtonEvent(0,true);down=true;}
    if(e.type==2 && down){io.AddMouseButtonEvent(0,false);down=false;}
    if(e.type==3 && !back){io.AddKeyEvent(escape,true);back=true;}
  }
  return position;
}

}
#endif
