#include "uno_android_xr.h"
#include "pointer_model.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <utility>

namespace uno::xr_android {
namespace {
bool Finite(XrPosef pose) {
    const auto p=pose.position;
    const auto q=pose.orientation;
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
           std::isfinite(q.x)&&std::isfinite(q.y)&&std::isfinite(q.z)&&std::isfinite(q.w);
}
XrPosef Identity(float z=0) { return {{0,0,0,1},{0,0,z}}; }
constexpr float kDepth=-2.5f,kPanelWidth=1.75f;
template<class T> T Empty(XrStructureType type) { T result{};result.type=type;return result; }
}

struct Runtime::Impl {
    void* loader{};
    PFN_xrGetInstanceProcAddr proc{};
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    XrSession session{XR_NULL_HANDLE};
    XrSpace local{}, controller_space{}, eye_space{};
    XrActionSet set{};
    XrAction aim{}, click{}, gaze{};
    std::array<XrHandTrackerEXT,2> trackers{};
    XrSwapchain chain{};
    std::vector<XrSwapchainImageVulkan2KHR> images;
    VkInstance vk_instance{};
    VkPhysicalDevice vk_physical{};
    VkDevice vk_device{};
    XrSessionState state{XR_SESSION_STATE_UNKNOWN};
    XrEnvironmentBlendMode blend{XR_ENVIRONMENT_BLEND_MODE_OPAQUE};
    PanelImage panel{};
    bool running{},dead{},pinched{};
    Capabilities caps{};
    pointer::Click button;
    pointer::Dwell dwell{1250};
    std::optional<pointer::UV> last;
    std::string why;
    template<class T> T Get(const char* name,XrInstance on=XR_NULL_HANDLE) const {
        PFN_xrVoidFunction out{};
        if(proc) (void)proc(on?on:instance,name,&out);
        return reinterpret_cast<T>(out);
    }
    template<class T,class... A> XrResult Call(const char* name,A... args) const {
        if(auto fn=Get<T>(name)) return fn(args...);
        return XR_ERROR_FUNCTION_UNSUPPORTED;
    }
    bool Ext(const std::vector<XrExtensionProperties>& exts,const char* name) const {
        return std::any_of(exts.begin(),exts.end(),[&](auto& e){return std::strcmp(e.extensionName,name)==0;});
    }
    void Fail(const char* explanation) {why=explanation;}
};
#define CALL(name,...) p_->Call<PFN_##name>(#name,__VA_ARGS__)
Runtime::Runtime():p_(std::make_unique<Impl>()){}
Runtime::~Runtime(){Close();}
const Capabilities& Runtime::Caps() const{return p_->caps;}
std::string_view Runtime::Reason() const{return p_->why;}
bool Runtime::Active()const{return p_->running&&!p_->dead;}

void Runtime::Close(){
    if(p_->session && p_->running) (void)CALL(xrRequestExitSession,p_->session);
    if(p_->chain) (void)CALL(xrDestroySwapchain,p_->chain);
    for(auto hand:p_->trackers) if(hand) (void)CALL(xrDestroyHandTrackerEXT,hand);
    for(auto space:{p_->eye_space,p_->controller_space,p_->local}) if(space) (void)CALL(xrDestroySpace,space);
    if(p_->session) (void)CALL(xrDestroySession,p_->session);
    for(auto action:{p_->gaze,p_->click,p_->aim}) if(action) (void)CALL(xrDestroyAction,action);
    if(p_->set) (void)CALL(xrDestroyActionSet,p_->set);
    if(p_->instance) (void)CALL(xrDestroyInstance,p_->instance);
    if(p_->loader) dlclose(p_->loader);
    auto reason=std::move(p_->why);
    *p_=Impl{};
    p_->why=std::move(reason);
}
XrResult Runtime::Open(JavaVM* vm,jobject activity,Request request){
    Close();
    const auto reject=[&](XrResult err,const char* reason){p_->Fail(reason);Close();return err;};
    if(!vm || !activity) return reject(XR_ERROR_VALIDATION_FAILURE,"Missing Android Activity");
    p_->loader=dlopen("libopenxr_loader.so",RTLD_NOW|RTLD_LOCAL);
    if(!p_->loader) return reject(XR_ERROR_RUNTIME_UNAVAILABLE,"OpenXR loader not installed in this build");
    p_->proc=reinterpret_cast<PFN_xrGetInstanceProcAddr>(dlsym(p_->loader,"xrGetInstanceProcAddr"));
    auto init=p_->Get<PFN_xrInitializeLoaderKHR>("xrInitializeLoaderKHR");
    if(!init) return reject(XR_ERROR_RUNTIME_UNAVAILABLE,"Android loader initialization unavailable");
    auto info=Empty<XrLoaderInitInfoAndroidKHR>(XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR);
    info.applicationVM=vm;info.applicationContext=activity;
    XrResult result=init(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&info));
    if(XR_FAILED(result)) return reject(result,"Android handset does not expose an OpenXR runtime");
    uint32_t count{};
    result=CALL(xrEnumerateInstanceExtensionProperties,nullptr,0,&count,nullptr);
    if(XR_FAILED(result)||count>4096) return reject(XR_ERROR_RUNTIME_UNAVAILABLE,"Unable to query OpenXR capability");
    std::vector ext(count,Empty<XrExtensionProperties>(XR_TYPE_EXTENSION_PROPERTIES));
    result=CALL(xrEnumerateInstanceExtensionProperties,nullptr,count,&count,ext.data());
    if(XR_FAILED(result)) return reject(result,"Unable to query OpenXR extensions");
    if(!p_->Ext(ext,XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME) ||
       !p_->Ext(ext,XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME))
        return reject(XR_ERROR_EXTENSION_NOT_PRESENT,"Runtime lacks Android/Vulkan OpenXR support");
    std::vector<const char*> use{XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    const bool hands=request.input==InputMode::kHands && request.hands_consent &&
                     p_->Ext(ext,XR_EXT_HAND_TRACKING_EXTENSION_NAME);
    const bool gaze=request.input==InputMode::kGaze && request.gaze_consent &&
                    p_->Ext(ext,XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
    if(hands) use.push_back(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
    if(gaze) use.push_back(XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
    auto android=Empty<XrInstanceCreateInfoAndroidKHR>(XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR);
    android.applicationVM=vm;android.applicationActivity=activity;
    auto create=Empty<XrInstanceCreateInfo>(XR_TYPE_INSTANCE_CREATE_INFO);
    create.next=&android;
    create.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    std::strcpy(create.applicationInfo.applicationName,"UNO (2006)");
    std::strcpy(create.applicationInfo.engineName,"ReXGlue");
    create.enabledExtensionCount=static_cast<uint32_t>(use.size());create.enabledExtensionNames=use.data();
    result=CALL(xrCreateInstance,&create,&p_->instance);
    if(XR_FAILED(result))return reject(result,"OpenXR runtime rejected the Android instance");
    auto system=Empty<XrSystemGetInfo>(XR_TYPE_SYSTEM_GET_INFO);system.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    result=CALL(xrGetSystem,p_->instance,&system,&p_->system);
    if(XR_FAILED(result))return reject(result,"No immersive headset is available");
    auto props=Empty<XrSystemProperties>(XR_TYPE_SYSTEM_PROPERTIES);
    auto hand_props=Empty<XrSystemHandTrackingPropertiesEXT>(XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT);
    auto eye_props=Empty<XrSystemEyeGazeInteractionPropertiesEXT>(XR_TYPE_SYSTEM_EYE_GAZE_INTERACTION_PROPERTIES_EXT);
    if(hands) props.next=&hand_props;
    if(gaze) props.next=&eye_props;
    result=CALL(xrGetSystemProperties,p_->instance,p_->system,&props);
    if(XR_FAILED(result))return reject(result,"OpenXR system properties unavailable");
    auto requirements=Empty<XrGraphicsRequirementsVulkan2KHR>(XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR);
    result=CALL(xrGetVulkanGraphicsRequirements2KHR,p_->instance,p_->system,&requirements);
    if(XR_FAILED(result))return reject(result,"OpenXR Vulkan requirements unavailable");
    p_->caps={true,hands && hand_props.supportsHandTracking,gaze && eye_props.supportsEyeGazeInteraction,
              InputMode::kController};
    if(p_->caps.hands) p_->caps.mode=InputMode::kHands;
    if(p_->caps.gaze) p_->caps.mode=InputMode::kGaze;
    p_->why=p_->caps.mode==request.input?"OpenXR headset available":
               "Requested tracking is unavailable or not approved; using controller mode";
    return XR_SUCCESS;
}
XrResult Runtime::CreateInstance(const VkInstanceCreateInfo& source,VkInstance& vk,VkResult& VulkanError){
    if(!p_->caps.available || p_->vk_instance) return XR_ERROR_CALL_ORDER_INVALID;
    auto info=Empty<XrVulkanInstanceCreateInfoKHR>(XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR);
    info.systemId=p_->system;info.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;
    info.vulkanCreateInfo=&source;
    const auto result=CALL(xrCreateVulkanInstanceKHR,p_->instance,&info,&vk,&VulkanError);
    if(XR_SUCCEEDED(result)&&VulkanError==VK_SUCCESS) p_->vk_instance=vk;
    return result;
}
XrResult Runtime::RequiredPhysicalDevice(VkInstance vk,VkPhysicalDevice& selected){
    if(!p_->vk_instance||p_->vk_instance!=vk) return XR_ERROR_CALL_ORDER_INVALID;
    auto info=Empty<XrVulkanGraphicsDeviceGetInfoKHR>(XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR);
    info.systemId=p_->system;info.vulkanInstance=vk;
    const auto result=CALL(xrGetVulkanGraphicsDevice2KHR,p_->instance,&info,&selected);
    if(XR_SUCCEEDED(result))p_->vk_physical=selected;
    return result;
}
XrResult Runtime::CreateDevice(VkPhysicalDevice physical,const VkDeviceCreateInfo& source,VkDevice& vk,VkResult& VulkanError){
    if(!p_->vk_physical||p_->vk_physical!=physical||p_->vk_device) return XR_ERROR_CALL_ORDER_INVALID;
    auto info=Empty<XrVulkanDeviceCreateInfoKHR>(XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR);
    info.systemId=p_->system;info.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;
    info.vulkanPhysicalDevice=physical;info.vulkanCreateInfo=&source;
    const auto result=CALL(xrCreateVulkanDeviceKHR,p_->instance,&info,&vk,&VulkanError);
    if(XR_SUCCEEDED(result)&&VulkanError==VK_SUCCESS) p_->vk_device=vk;
    return result;
}
XrResult Runtime::StartPanel(VkInstance instance,VkPhysicalDevice physical,VkDevice vk,
                            uint32_t family,uint32_t queue,uint32_t width,uint32_t height){
    if(p_->session || !instance || !physical || !vk || p_->vk_device!=vk ||
       p_->vk_instance!=instance || p_->vk_physical!=physical || width<128 || height<128 ||
       width>4096||height>4096) return XR_ERROR_VALIDATION_FAILURE;
    auto graphics=Empty<XrGraphicsBindingVulkan2KHR>(XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR);
    graphics.instance=instance;graphics.physicalDevice=physical;graphics.device=vk;
    graphics.queueFamilyIndex=family;graphics.queueIndex=queue;
    auto setup=Empty<XrSessionCreateInfo>(XR_TYPE_SESSION_CREATE_INFO);
    setup.systemId=p_->system;setup.next=&graphics;
    XrResult r=CALL(xrCreateSession,p_->instance,&setup,&p_->session);
    if(XR_FAILED(r))return r;
    auto ref=Empty<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
    ref.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;ref.poseInReferenceSpace=Identity();
    r=CALL(xrCreateReferenceSpace,p_->session,&ref,&p_->local);
    if(XR_FAILED(r))return r;
    uint32_t count=0;
    r=CALL(xrEnumerateEnvironmentBlendModes,p_->instance,p_->system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,0,&count,nullptr);
    if(XR_FAILED(r)||!count||count>64)return XR_ERROR_RUNTIME_FAILURE;
    std::vector<XrEnvironmentBlendMode> choices(count);
    r=CALL(xrEnumerateEnvironmentBlendModes,p_->instance,p_->system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,count,&count,choices.data());
    if(XR_FAILED(r))return r;
    p_->blend=choices[0];
    for(auto choice:choices)if(choice==XR_ENVIRONMENT_BLEND_MODE_OPAQUE)p_->blend=choice;
    r=CALL(xrEnumerateSwapchainFormats,p_->session,0,&count,nullptr);
    if(XR_FAILED(r)||!count||count>4096)return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    std::vector<int64_t> formats(count);
    r=CALL(xrEnumerateSwapchainFormats,p_->session,count,&count,formats.data());
    if(XR_FAILED(r))return r;
    for(auto pref:{VK_FORMAT_R8G8B8A8_SRGB,VK_FORMAT_B8G8R8A8_SRGB,VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_B8G8R8A8_UNORM}){
        if(std::find(formats.begin(),formats.end(),int64_t(pref))!=formats.end()){p_->panel.format=pref;break;}
    }
    if(p_->panel.format==VK_FORMAT_UNDEFINED)return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    auto swap=Empty<XrSwapchainCreateInfo>(XR_TYPE_SWAPCHAIN_CREATE_INFO);
    swap.usageFlags=XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT|XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    swap.format=p_->panel.format;swap.width=width;swap.height=height;
    swap.arraySize=1;swap.faceCount=1;swap.mipCount=1;swap.sampleCount=1;
    r=CALL(xrCreateSwapchain,p_->session,&swap,&p_->chain);
    if(XR_FAILED(r))return r;
    r=CALL(xrEnumerateSwapchainImages,p_->chain,0,&count,nullptr);
    if(XR_FAILED(r)||!count||count>16)return XR_ERROR_RUNTIME_FAILURE;
    p_->images.assign(count,Empty<XrSwapchainImageVulkan2KHR>(XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR));
    r=CALL(xrEnumerateSwapchainImages,p_->chain,count,&count,
             reinterpret_cast<XrSwapchainImageBaseHeader*>(p_->images.data()));
    if(XR_FAILED(r))return r;
    p_->panel.width=width;p_->panel.height=height;
    auto aset=Empty<XrActionSetCreateInfo>(XR_TYPE_ACTION_SET_CREATE_INFO);
    std::strcpy(aset.actionSetName,"uno_pointer");std::strcpy(aset.localizedActionSetName,"UNO pointer");
    r=CALL(xrCreateActionSet,p_->instance,&aset,&p_->set);
    if(XR_FAILED(r))return r;
    const auto action=[&](const char* name,XrActionType t,XrAction& id){
        auto a=Empty<XrActionCreateInfo>(XR_TYPE_ACTION_CREATE_INFO);
        a.actionType=t;std::strcpy(a.actionName,name);std::strcpy(a.localizedActionName,name);
        return CALL(xrCreateAction,p_->set,&a,&id);
    };
    if(XR_FAILED(action("aim",XR_ACTION_TYPE_POSE_INPUT,p_->aim))||
       XR_FAILED(action("click",XR_ACTION_TYPE_BOOLEAN_INPUT,p_->click)))return XR_ERROR_RUNTIME_FAILURE;
    const auto path=[&](const char* str){XrPath p{};(void)CALL(xrStringToPath,p_->instance,str,&p);return p;};
    auto suggest=[&](const char* profile,const std::vector<XrActionSuggestedBinding>& bindings){
        auto s=Empty<XrInteractionProfileSuggestedBinding>(XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING);
        s.interactionProfile=path(profile);s.countSuggestedBindings=static_cast<uint32_t>(bindings.size());
        s.suggestedBindings=bindings.data();return CALL(xrSuggestInteractionProfileBindings,p_->instance,&s);
    };
    const XrPath controller=path("/user/hand/right/input/aim/pose");
    (void)suggest("/interaction_profiles/oculus/touch_controller",
          {{p_->aim,controller},{p_->click,path("/user/hand/right/input/trigger/value")}});
    (void)suggest("/interaction_profiles/khr/simple_controller",
          {{p_->aim,controller},{p_->click,path("/user/hand/right/input/select/click")}});
    if(p_->caps.mode==InputMode::kGaze) {
        if(XR_FAILED(action("gaze",XR_ACTION_TYPE_POSE_INPUT,p_->gaze)) ||
           XR_FAILED(suggest("/interaction_profiles/ext/eye_gaze_interaction",
                             {{p_->gaze,path("/user/eyes_ext/input/gaze_ext/pose")}})))
            p_->caps.mode=InputMode::kController;
    }
    const auto space=[&](XrAction id,XrSpace& result) {
        auto a=Empty<XrActionSpaceCreateInfo>(XR_TYPE_ACTION_SPACE_CREATE_INFO);
        a.action=id;a.poseInActionSpace=Identity();
        return CALL(xrCreateActionSpace,p_->session,&a,&result);
    };
    if(XR_FAILED(space(p_->aim,p_->controller_space)))return XR_ERROR_RUNTIME_FAILURE;
    if(p_->caps.mode==InputMode::kGaze && XR_FAILED(space(p_->gaze,p_->eye_space)))
        p_->caps.mode=InputMode::kController;
    if(p_->caps.mode==InputMode::kHands){
        auto hand=Empty<XrHandTrackerCreateInfoEXT>(XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT);
        hand.handJointSet=XR_HAND_JOINT_SET_DEFAULT_EXT;
        for(size_t i=0;i<p_->trackers.size();++i){
            hand.hand=i?XR_HAND_RIGHT_EXT:XR_HAND_LEFT_EXT;
            if(XR_FAILED(CALL(xrCreateHandTrackerEXT,p_->session,&hand,&p_->trackers[i])))
                p_->caps.mode=InputMode::kController;
        }
    }
    auto attach=Empty<XrSessionActionSetsAttachInfo>(XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO);
    attach.countActionSets=1;attach.actionSets=&p_->set;
    return CALL(xrAttachSessionActionSets,p_->session,&attach);
}
void Runtime::CancelInput(const Dispatch& send){
    if(p_->button.clear()==pointer::Click::release && send)
        send({false,false,true,p_->last?p_->last->u:0.0f,p_->last?p_->last->v:0.0f});
    p_->last.reset();
    p_->dwell.reset();
    p_->pinched=false;
}
XrResult Runtime::Frame(const CopyFrame& copy,const Dispatch& send){
    if(!p_->session||!p_->chain||p_->dead) {CancelInput(send);return XR_ERROR_SESSION_NOT_READY;}
    auto event=Empty<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
    XrResult event_result{};
    while((event_result=CALL(xrPollEvent,p_->instance,&event))==XR_SUCCESS){
        if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){
            auto& e=reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
            if(e.session==p_->session){
                p_->state=e.state;
                if(e.state==XR_SESSION_STATE_READY && !p_->running){
                    auto b=Empty<XrSessionBeginInfo>(XR_TYPE_SESSION_BEGIN_INFO);
                    b.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    const auto r=CALL(xrBeginSession,p_->session,&b);
                    if(XR_FAILED(r)){CancelInput(send);return r;}
                    p_->running=true;
                }
                if(e.state!=XR_SESSION_STATE_FOCUSED)CancelInput(send);
                if(e.state==XR_SESSION_STATE_STOPPING&&p_->running){
                    (void)CALL(xrEndSession,p_->session);
                    p_->running=false;
                }
                if(e.state==XR_SESSION_STATE_LOSS_PENDING||e.state==XR_SESSION_STATE_EXITING){
                    p_->dead=true;CancelInput(send);return XR_ERROR_SESSION_LOST;
                }
            }
        } else if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            p_->dead=true;CancelInput(send);return XR_ERROR_INSTANCE_LOST;
        }
        event=Empty<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
    }
    if(XR_FAILED(event_result)){CancelInput(send);return event_result;}
    if(!p_->running)return XR_SUCCESS;
    auto wait=Empty<XrFrameWaitInfo>(XR_TYPE_FRAME_WAIT_INFO);
    auto f=Empty<XrFrameState>(XR_TYPE_FRAME_STATE);
    XrResult r=CALL(xrWaitFrame,p_->session,&wait,&f);
    if(XR_FAILED(r)){CancelInput(send);return r;}
    auto begin=Empty<XrFrameBeginInfo>(XR_TYPE_FRAME_BEGIN_INFO);
    r=CALL(xrBeginFrame,p_->session,&begin);
    if(XR_FAILED(r)){CancelInput(send);return r;}
    auto quad=Empty<XrCompositionLayerQuad>(XR_TYPE_COMPOSITION_LAYER_QUAD);
    const float h=kPanelWidth*float(p_->panel.height)/float(p_->panel.width);
    quad.space=p_->local;quad.eyeVisibility=XR_EYE_VISIBILITY_BOTH;quad.pose=Identity(kDepth);
    quad.size={kPanelWidth,h};
    quad.subImage.swapchain=p_->chain;quad.subImage.imageRect.extent={int32_t(p_->panel.width),int32_t(p_->panel.height)};
    auto end=Empty<XrFrameEndInfo>(XR_TYPE_FRAME_END_INFO);
    end.displayTime=f.predictedDisplayTime;end.environmentBlendMode=p_->blend;
    const auto* layer=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
    bool copied=false;
    if(f.shouldRender&&copy){
        auto acquire=Empty<XrSwapchainImageAcquireInfo>(XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO);
        uint32_t index=0;
        if(XR_SUCCEEDED(CALL(xrAcquireSwapchainImage,p_->chain,&acquire,&index))){
            auto ready=Empty<XrSwapchainImageWaitInfo>(XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO);
            ready.timeout=XR_INFINITE_DURATION;
            if(CALL(xrWaitSwapchainImage,p_->chain,&ready)==XR_SUCCESS){
                if(index<p_->images.size()){
                    PanelImage image=p_->panel;image.swapchain_image=p_->images[index].image;
                    // If Vulkan copy does not complete, do not show a previous image
                    // nor route input behind an unseen panel.
                    try{copied=copy(image);}catch(...){copied=false;}
                }
                auto release=Empty<XrSwapchainImageReleaseInfo>(XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO);
                if(XR_FAILED(CALL(xrReleaseSwapchainImage,p_->chain,&release)))copied=false;
            } else {
                p_->dead=true;
            }
        }
    }
    if(copied){end.layerCount=1;end.layers=&layer;}
    std::optional<pointer::UV> uv;
    bool held=false;
    if(copied&&p_->state==XR_SESSION_STATE_FOCUSED){
        const XrActiveActionSet active{p_->set,XR_NULL_PATH};
        auto sync=Empty<XrActionsSyncInfo>(XR_TYPE_ACTIONS_SYNC_INFO);
        sync.countActiveActionSets=1;sync.activeActionSets=&active;
        if(CALL(xrSyncActions,p_->session,&sync)==XR_SUCCESS){
            const auto ray=[&](XrAction action,XrSpace space){
                auto get=Empty<XrActionStateGetInfo>(XR_TYPE_ACTION_STATE_GET_INFO);
                get.action=action;
                auto state=Empty<XrActionStatePose>(XR_TYPE_ACTION_STATE_POSE);
                if(!space || XR_FAILED(CALL(xrGetActionStatePose,p_->session,&get,&state)) || !state.isActive)return;
                auto position=Empty<XrSpaceLocation>(XR_TYPE_SPACE_LOCATION);
                constexpr XrSpaceLocationFlags valid=XR_SPACE_LOCATION_POSITION_VALID_BIT|
                                                     XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
                if(XR_FAILED(CALL(xrLocateSpace,space,p_->local,f.predictedDisplayTime,&position)) ||
                   (position.locationFlags&valid)!=valid || !Finite(position.pose))return;
                auto o=position.pose.position;
                auto q=position.pose.orientation;
                uv=pointer::project({o.x,o.y,o.z},{q.x,q.y,q.z,q.w},kDepth,kPanelWidth,h);
            };
            if(p_->caps.mode==InputMode::kController) {
                ray(p_->aim,p_->controller_space);
                auto get=Empty<XrActionStateGetInfo>(XR_TYPE_ACTION_STATE_GET_INFO);
                get.action=p_->click;
                auto button=Empty<XrActionStateBoolean>(XR_TYPE_ACTION_STATE_BOOLEAN);
                held=XR_SUCCEEDED(CALL(xrGetActionStateBoolean,p_->session,&get,&button)) &&
                      button.isActive && button.currentState;
            } else if(p_->caps.mode==InputMode::kGaze) {
                ray(p_->gaze,p_->eye_space);
            } else if(p_->caps.mode==InputMode::kHands) {
                for(auto i:{1u,0u}) {
                    auto locate=Empty<XrHandJointsLocateInfoEXT>(XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT);
                    locate.baseSpace=p_->local;locate.time=f.predictedDisplayTime;
                    std::array<XrHandJointLocationEXT,XR_HAND_JOINT_COUNT_EXT> joints{};
                    auto output=Empty<XrHandJointLocationsEXT>(XR_TYPE_HAND_JOINT_LOCATIONS_EXT);
                    output.jointCount=static_cast<uint32_t>(joints.size());output.jointLocations=joints.data();
                    if(!p_->trackers[i]||
                        XR_FAILED(CALL(xrLocateHandJointsEXT,p_->trackers[i],&locate,&output))||!output.isActive)
                        continue;
                    const auto a=joints[XR_HAND_JOINT_INDEX_PROXIMAL_EXT], b=joints[XR_HAND_JOINT_INDEX_TIP_EXT],
                               thumb=joints[XR_HAND_JOINT_THUMB_TIP_EXT];
                    if(!(a.locationFlags&b.locationFlags&thumb.locationFlags&XR_SPACE_LOCATION_POSITION_VALID_BIT)||
                        !Finite(a.pose)||!Finite(b.pose)||!Finite(thumb.pose))continue;
                    const auto o=b.pose.position, q=a.pose.position, t=thumb.pose.position;
                    const auto distance=std::sqrt((o.x-t.x)*(o.x-t.x)+(o.y-t.y)*(o.y-t.y)+(o.z-t.z)*(o.z-t.z));
                    uv=pointer::project_ray({o.x,o.y,o.z},{o.x-q.x,o.y-q.y,o.z-q.z},kDepth,kPanelWidth,h);
                    held=distance<(p_->pinched?.032f:.022f);
                    p_->pinched=held;
                    break;
                }
            }
        }
    }
    if(send){
        if(uv) p_->last=uv;
        if(p_->caps.mode==InputMode::kGaze){
            const auto ms=f.predictedDisplayTime/1000000;
            const bool pulse=p_->dwell.step(uv,ms,int(p_->panel.width),int(p_->panel.height));
            send({bool(uv),pulse,false,p_->last?p_->last->u:0.0f,p_->last?p_->last->v:0.0f});
            if(pulse)send({true,false,true,uv->u,uv->v});
        }else{
            // Do not rearm on an untracked hand/pose: unknown button != released.
            const auto click=uv?p_->button.step(true,held):p_->button.clear();
            send({bool(uv),click==pointer::Click::press,click==pointer::Click::release,
                  p_->last?p_->last->u:0.0f,p_->last?p_->last->v:0.0f});
        }
    }
    r=CALL(xrEndFrame,p_->session,&end);
    if(XR_FAILED(r))CancelInput(send);
    return r;
}
#undef CALL
}


