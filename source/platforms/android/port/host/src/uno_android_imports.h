#pragma once
#if defined(UNO_ANDROID_PORT)
#include <jni.h>
#include <SDL3/SDL_system.h>

namespace uno::android_ui {
inline bool OpenImportPicker(int kind) {
  auto* env=static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (!env) return false;
  auto activity=static_cast<jobject>(SDL_GetAndroidActivity());
  if (!activity) return false;
  auto clazz=env->GetObjectClass(activity);
  auto method=clazz ? env->GetMethodID(clazz,"pickUnoImport","(I)V") : nullptr;
  if (method && !env->ExceptionCheck()) env->CallVoidMethod(activity,method,kind);
  const bool success=method && !env->ExceptionCheck();
  if (env->ExceptionCheck()) env->ExceptionClear();
  if (clazz) env->DeleteLocalRef(clazz);
  env->DeleteLocalRef(activity);
  return success;
}
inline float TopCutoutFraction() {
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (!env) return -1.0f;
  const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!activity) return -1.0f;
  const auto clazz = env->GetObjectClass(activity);
  const auto method = clazz ? env->GetMethodID(clazz, "unoTopCutoutFraction", "()F") : nullptr;
  float result = -1.0f;
  if (method && !env->ExceptionCheck()) result = env->CallFloatMethod(activity, method);
  if (env->ExceptionCheck()) { env->ExceptionClear(); result = -1.0f; }
  if (clazz) env->DeleteLocalRef(clazz);
  env->DeleteLocalRef(activity);
  return result;
}
inline bool Clock24Hour(bool fallback) {
  auto* env=static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (!env) return fallback;
  auto activity=static_cast<jobject>(SDL_GetAndroidActivity());
  if (!activity) return fallback;
  auto clazz=env->GetObjectClass(activity);
  auto method=clazz ? env->GetMethodID(clazz,"unoClock24Hour","()Z") : nullptr;
  bool result=fallback;
  if (method && !env->ExceptionCheck()) result=env->CallBooleanMethod(activity,method)==JNI_TRUE;
  if (env->ExceptionCheck()) { env->ExceptionClear(); result=fallback; }
  if (clazz) env->DeleteLocalRef(clazz);
  env->DeleteLocalRef(activity);
  return result;
}
}
#endif

