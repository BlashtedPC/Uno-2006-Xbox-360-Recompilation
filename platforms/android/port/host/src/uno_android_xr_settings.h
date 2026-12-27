#pragma once
#include <SDL3/SDL_system.h>
#include <jni.h>
namespace uno::xr_android::settings {
inline JNIEnv* Env(){return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());}
inline bool CanOffer() {
    auto* env=Env();
    auto activity=env?static_cast<jobject>(SDL_GetAndroidActivity()):nullptr;
    if(!activity)return false;
    auto type=env->GetObjectClass(activity);
    auto method=type?env->GetMethodID(type,"canOpenUnoXr","()Z"):nullptr;
    const bool available=method && env->CallBooleanMethod(activity,method)==JNI_TRUE;
    if(env->ExceptionCheck())env->ExceptionClear();
    if(type)env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return available;
}
inline void Open() {
    auto* env=Env();
    auto activity=env?static_cast<jobject>(SDL_GetAndroidActivity()):nullptr;
    if(!activity)return;
    auto type=env->GetObjectClass(activity);
    auto method=type?env->GetMethodID(type,"showUnoXrSettings","()V"):nullptr;
    if(method)env->CallVoidMethod(activity,method);
    if(env->ExceptionCheck())env->ExceptionClear();
    if(type)env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}
}
