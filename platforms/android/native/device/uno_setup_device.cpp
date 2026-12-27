#include <jni.h>
#include <dlfcn.h>
#include "uno_vulkan_device_probe.h"
namespace {
struct Library {
  void* value=dlopen("libvulkan.so",RTLD_NOW|RTLD_LOCAL);
  ~Library(){if(value)dlclose(value);}
};
}
extern "C" JNIEXPORT jint JNICALL
Java_com_blashted_unorecomp_setup_UnoDeviceProbe_queryNative(JNIEnv*,jclass){
  Library lib;if(!lib.value)return -1;
  auto get=reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib.value,"vkGetInstanceProcAddr"));
  return uno::setup::ProbePhysicalDevice(get);
}
