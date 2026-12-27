#include <jni.h>
#include <filesystem>
#include <utility>
#include <mutex>
#include <rex/memory/utils.h>
#include <rex/thread.h>
#include <rex/codegen/manifest.h>
#include <rex/codegen/project_recompiler.h>
#include <rex/logging.h>

namespace {
jstring errorText(JNIEnv* env,std::string message) {
    if(message.size()>360) message.resize(360);
    for(auto& c:message) if(static_cast<unsigned char>(c)<32 || static_cast<unsigned char>(c)>=127) c='?';
    return env->NewStringUTF(message.c_str());
}
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_blashted_unorecomp_setup_LocalUnoCodegen_generateNative(JNIEnv* env,jclass,jstring value) {
    if (!value) return errorText(env,"Missing verified private inputs.");
    const char* path=env->GetStringUTFChars(value,nullptr);
    if (!path) return nullptr;
    struct Release { JNIEnv* env; jstring value; const char* path;
        ~Release() { env->ReleaseStringUTFChars(value,path); }
    } release{env,value,path};
    try {
        namespace fs=std::filesystem;
        const fs::path given(path);
        if(!given.is_absolute()) return errorText(env,"Setup input path is not absolute.");
        // Resolve the Android sandbox alias within the same native filesystem.
        const auto owned=fs::canonical(given);
        const auto manifest_path=owned/"port"/"uno_2006_tu5_manifest.toml";
        const auto generated=owned/"port"/"generated"/"default";
        if(!fs::is_regular_file(fs::symlink_status(manifest_path)) || fs::canonical(manifest_path)!=manifest_path)
            return errorText(env,"Missing pinned UNO translation manifest.");
        if(fs::exists(fs::symlink_status(generated))) return errorText(env,"Translated output already exists.");
        auto manifest=rex::codegen::ManifestConfig::Load(manifest_path);
        if(!manifest) return errorText(env,"The pinned UNO translation manifest could not be loaded.");
        if(manifest->projectName!="uno_2006_tu5" || !manifest->modules.empty())
            return errorText(env,"Unexpected project in the UNO translation manifest.");
        static std::once_flag androidRuntime;
        std::call_once(androidRuntime, [] {
            rex::memory::AndroidInitialize();
            rex::thread::AndroidInitialize();
        });
        rex::InitLogging(nullptr,spdlog::level::warn);
        rex::codegen::ProjectRecompiler recompile(std::move(*manifest));
        rex::codegen::ProjectRecompilerOptions options;
        options.sdkVersion="0.10.0";
        auto outcome=recompile.Run(options);
        return errorText(env,outcome ? "" : outcome.error().what());
    } catch (const std::exception& ex) {
        return errorText(env,ex.what());
    } catch (...) {
        return errorText(env,"Unexpected native translation error.");
    }
}
