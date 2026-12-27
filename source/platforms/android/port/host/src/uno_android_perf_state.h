#pragma once
#if defined(UNO_ANDROID_PORT)
#include <cstdint>
#include <dlfcn.h>
#include <fstream>
#include <unistd.h>
namespace uno::perf {
struct DeviceState {int thermal=-1;uint64_t resident_mib=0;};
inline DeviceState ReadDeviceState(){
 DeviceState out;
 // One read of process-owned memory accounting per 30s, no user data.
 std::ifstream stat("/proc/self/statm");
 uint64_t virtual_pages=0,resident_pages=0;
 if(stat>>virtual_pages>>resident_pages){
   const long page=sysconf(_SC_PAGESIZE);
   if(page>0&&resident_pages<=UINT64_MAX/uint64_t(page))out.resident_mib=resident_pages*uint64_t(page)/(1024u*1024u);
 }
 // Android 10 (API 29) lacks the native thermal API. Resolve lazily so it
 // remains compatible; -1 means unsupported, not a safe temperature.
 if(auto lib=dlopen("libandroid.so",RTLD_NOW|RTLD_LOCAL)){
   using Acquire=void*(*)();using Read=int(*)(void*);using Release=void(*)(void*);
   auto acquire=reinterpret_cast<Acquire>(dlsym(lib,"AThermal_acquireManager"));
   auto read=reinterpret_cast<Read>(dlsym(lib,"AThermal_getCurrentThermalStatus"));
   auto release=reinterpret_cast<Release>(dlsym(lib,"AThermal_releaseManager"));
   if(acquire&&read&&release)if(auto manager=acquire()){out.thermal=read(manager);release(manager);}
   dlclose(lib);
 }
 return out;
}
}
#endif
