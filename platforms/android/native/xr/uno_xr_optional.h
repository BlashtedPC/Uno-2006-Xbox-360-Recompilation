#pragma once
// Only the explicitly armed immersive Activity loads the optional bridge.
// Non-XR UNO never probes a runtime or dlopens a headset library.
#include <cstdlib>
#include <dlfcn.h>
namespace uno::xr_optional {
inline bool Armed(){const char* value=std::getenv("UNO_ANDROID_XR_ARMED");return value&&value[0]=='1'&&!value[1];}
template<class Fn> Fn Find(const char* name) {
  if(!Armed())return nullptr;
  static void* const bridge=dlopen("libuno_android_xr.so",RTLD_NOW|RTLD_LOCAL);
  return bridge?reinterpret_cast<Fn>(dlsym(bridge,name)):nullptr;
}
inline bool Enabled(){
  if(!Armed())return false;
  static auto fn=Find<int(*)()>("UnoXR_Enabled");return fn&&fn();
}
inline void Stop(){
  if(!Armed())return;
  static auto fn=Find<void(*)()>("UnoXR_Stop");if(fn)fn();
}
struct Pointer {float u,v;int visible,down,changed;};
inline bool Next(Pointer& p){
  if(!Armed())return false;
  static auto fn=Find<int(*)(Pointer*)>("UnoXR_Pointer");return fn&&fn(&p);
}
}
