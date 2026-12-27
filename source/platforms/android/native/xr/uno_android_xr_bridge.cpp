#include "uno_android_xr_bridge.h"
#include <atomic>
#include <algorithm>
#include <mutex>
#include <cstdlib>
namespace uno::xr_android::bridge {
namespace {
std::mutex mutex;
Runtime runtime;
CursorMailbox cursor;
std::atomic_bool enabled{},foreground{};
JavaVM* vm{};
jobject activity{};
VkDevice game_device{};
VkCommandPool pool{};
VkCommandBuffer commands{};
VkFence fence{};
bool panel{};
unsigned failed_copies{};
void DropLocked(){
    enabled.store(false,std::memory_order_release);
    cursor.Cancel();
    // All transfers wait their own fence before returning from Paint.
    runtime.Close();
    if(fence)vkDestroyFence(game_device,fence,nullptr);
    if(pool)vkDestroyCommandPool(game_device,pool,nullptr);
    game_device=nullptr;pool=nullptr;commands=nullptr;fence=nullptr;panel=false;failed_copies=0;
    if(vm&&activity){
        JNIEnv* env=nullptr;
        const auto state=vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6);
        const bool attached=state==JNI_EDETACHED && vm->AttachCurrentThread(&env,nullptr)==JNI_OK;
        if(env)env->DeleteGlobalRef(activity);
        if(attached)vm->DetachCurrentThread();
    }
    activity=nullptr;vm=nullptr;
}
}
bool Arm(JNIEnv* env,jobject ctx,Request request) {
    std::lock_guard lock(mutex);
    if(Enabled())return false; // cannot replace a live session
    DropLocked();
    if(!env||!ctx||env->GetJavaVM(&vm)!=JNI_OK)return false;
    activity=env->NewGlobalRef(ctx);
    if(!activity||XR_FAILED(runtime.Open(vm,activity,request))){DropLocked();return false;}
    foreground.store(true,std::memory_order_release);
    enabled.store(true,std::memory_order_release);
    return true;
}
bool Enabled(){return enabled.load(std::memory_order_acquire);}
void Foreground(bool active){
    foreground.store(active,std::memory_order_release);
    if(!active&&Enabled())cursor.Cancel();
}
void Stop(){
    if(!Enabled())return;
    std::lock_guard lock(mutex);
    DropLocked();
}
std::optional<VkResult> CreateInstance(const VkInstanceCreateInfo& info,VkInstance* instance) {
    if(!Enabled()||!instance)return {};
    std::lock_guard lock(mutex);
    if(!Enabled())return {};
    VkResult v=VK_ERROR_INITIALIZATION_FAILED;
    XrResult xr=runtime.CreateInstance(info,*instance,v);
    // Preflight miss must preserve ordinary flat Vulkan fallback.
    if(XR_FAILED(xr)||v!=VK_SUCCESS){*instance=VK_NULL_HANDLE;DropLocked();return {};}
    return v;
}
VkPhysicalDevice RequiredPhysical(VkInstance instance){
    if(!Enabled())return VK_NULL_HANDLE;
    std::lock_guard lock(mutex);
    VkPhysicalDevice device{};
    if(!Enabled())return device;
    if(XR_FAILED(runtime.RequiredPhysicalDevice(instance,device))||!device){DropLocked();return VK_NULL_HANDLE;}
    return device;
}
std::optional<VkResult> CreateDevice(VkPhysicalDevice physical,const VkDeviceCreateInfo& info,VkDevice* device){
    if(!Enabled()||!device)return {};
    std::lock_guard lock(mutex);
    if(!Enabled())return {};
    VkResult v=VK_ERROR_INITIALIZATION_FAILED;
    const auto result=runtime.CreateDevice(physical,info,*device,v);
    if(XR_FAILED(result)||v!=VK_SUCCESS){*device=VK_NULL_HANDLE;DropLocked();return {};}
    game_device=*device;
    return v;
}
void DropForDestroyedDevice(VkDevice device){
    if(!Enabled())return;
    std::lock_guard lock(mutex);
    if(Enabled()&&device==game_device)DropLocked();
}
void Paint(VkInstance instance,VkPhysicalDevice physical,VkDevice device,uint32_t family,
           VkQueue queue,const SourceImage& source) {
    if(!Enabled()||!foreground.load(std::memory_order_acquire)) return;
    std::lock_guard lock(mutex);
    if(!Enabled()||device!=game_device)return;
    if(!panel){
        if(!source.width || !source.height){DropLocked();return;}
        const uint32_t width=std::clamp(source.width,128u,1280u);
        const uint32_t height=static_cast<uint32_t>(std::clamp(
            uint64_t(source.height)*width/source.width,uint64_t(128),uint64_t(1280)));
        if(XR_FAILED(runtime.StartPanel(instance,physical,device,family,0,width,height))){DropLocked();return;}
        VkCommandPoolCreateInfo cp{};cp.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cp.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        cp.queueFamilyIndex=family;
        VkCommandBufferAllocateInfo cb{};cb.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cb.commandBufferCount=1;cb.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        VkFenceCreateInfo f{};f.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if(vkCreateCommandPool(device,&cp,nullptr,&pool)!=VK_SUCCESS){DropLocked();return;}
        cb.commandPool=pool;
        if(vkAllocateCommandBuffers(device,&cb,&commands)!=VK_SUCCESS || vkCreateFence(device,&f,nullptr,&fence)!=VK_SUCCESS){
            DropLocked();return;
        }
        panel=true;
    }
    const auto copy=[&](PanelImage dest){
        ++failed_copies;
        if(vkResetCommandPool(device,pool,0)!=VK_SUCCESS || vkResetFences(device,1,&fence)!=VK_SUCCESS)return false;
        VkCommandBufferBeginInfo b{};b.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        b.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if(vkBeginCommandBuffer(commands,&b)!=VK_SUCCESS)return false;
        const bool recorded=RecordPanelCopy(physical,commands,source,dest);
        if(vkEndCommandBuffer(commands)!=VK_SUCCESS || !recorded)return false;
        VkSubmitInfo s{};s.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO;
        s.commandBufferCount=1;s.pCommandBuffers=&commands;
        if(vkQueueSubmit(queue,1,&s,fence)!=VK_SUCCESS)return false;
        // Prototype safety: serialized on the existing renderer queue,
        // acquire/copy/release with an explicit fence. Not a perf claim.
        const bool ready=vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX)==VK_SUCCESS;
        if(ready)failed_copies=0;
        return ready;
    };
    const auto input=[](PointerEvent e){
        if(!foreground.load(std::memory_order_acquire)){cursor.Cancel();return;}
        cursor.Publish({e.u,e.v,e.tracking,e.pressed,e.pressed||e.released});
    };
    if(XR_FAILED(runtime.Frame(copy,input))||failed_copies>=3)DropLocked();
}
std::optional<Cursor> Pointer() {return cursor.Next();}
}
extern "C" JNIEXPORT jboolean JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeArmXr(JNIEnv* env,jobject activity,
                                              jint mode,jboolean hands,jboolean gaze) {
    using namespace uno::xr_android;
    if(!bridge::Arm(env,activity,{mode==1?InputMode::kHands:mode==2?InputMode::kGaze:InputMode::kController,
                                   hands==JNI_TRUE,gaze==JNI_TRUE}))return JNI_FALSE;
    // Explicit immersive Activity only. Ordinary phone/TV never sets this.
    if(setenv("UNO_ANDROID_XR_ARMED","1",1)!=0){bridge::Stop();return JNI_FALSE;}
    return JNI_TRUE;
}
extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeXrForeground(JNIEnv*,jobject,jboolean active) {
    uno::xr_android::bridge::Foreground(active==JNI_TRUE);
}

extern "C" {
struct UnoXRPointer {float u,v;int visible,down,changed;};
__attribute__((visibility("default"))) int UnoXR_Enabled(){return uno::xr_android::bridge::Enabled();}
__attribute__((visibility("default"))) void UnoXR_Stop(){uno::xr_android::bridge::Stop();}
__attribute__((visibility("default"))) int UnoXR_Instance(const VkInstanceCreateInfo* info,VkInstance* out,VkResult* result){
  if(!info||!out||!result)return 0;auto r=uno::xr_android::bridge::CreateInstance(*info,out);
  if(!r)return 0;*result=*r;return 1;
}
__attribute__((visibility("default"))) VkPhysicalDevice UnoXR_Physical(VkInstance instance){
  return uno::xr_android::bridge::RequiredPhysical(instance);
}
__attribute__((visibility("default"))) int UnoXR_Device(VkPhysicalDevice phys,const VkDeviceCreateInfo* info,VkDevice* out,VkResult* result){
  if(!info||!out||!result)return 0;auto r=uno::xr_android::bridge::CreateDevice(phys,*info,out);
  if(!r)return 0;*result=*r;return 1;
}
__attribute__((visibility("default"))) void UnoXR_DropDevice(VkDevice device){uno::xr_android::bridge::DropForDestroyedDevice(device);}
__attribute__((visibility("default"))) void UnoXR_Paint(VkInstance inst,VkPhysicalDevice phys,VkDevice dev,uint32_t family,VkQueue q,VkImage img,uint32_t width,uint32_t height,VkFormat format,VkImageLayout layout){
  uno::xr_android::bridge::Paint(inst,phys,dev,family,q,{img,width,height,format,layout});
}
__attribute__((visibility("default"))) int UnoXR_Pointer(UnoXRPointer* out){
  if(!out)return 0;auto p=uno::xr_android::bridge::Pointer();if(!p)return 0;
  *out={p->u,p->v,int(p->visible),int(p->down),int(p->changed)};return 1;
}
}extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeXrStop(JNIEnv*,jobject) {
    uno::xr_android::bridge::Stop();
}
