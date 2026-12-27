from pathlib import Path

root=Path('private-deps/rexglue-src')
def edit(name,old,new):
    f=root/name
    s=f.read_text(encoding='utf8')
    if s.count(old)!=1: raise RuntimeError('Unexpected SDK baseline: '+name)
    f.write_text(s.replace(old,new),encoding='utf8',newline='\n')
(root/'include/rex/main_android.h').write_text('''#pragma once
#include <android/api-level.h>

namespace rex {
inline int GetAndroidApiLevel() noexcept {
  return android_get_device_api_level();
}
}
''',encoding='utf-8',newline='\n')

edit("src/system/gpu_plugin_loader.cpp",
'''  auto path = rex::filesystem::GetExecutableFolder() / PluginFileName(name);''',
'''#if REX_PLATFORM_ANDROID
  // Android's app linker namespace can load the signed app library even
  // when native libraries are mapped directly from the aligned APK.
  // /proc/self/exe points to Android's host process, not this package.
  if (name != "xenos") {
    REXSYS_ERROR("Android UNO packages only the Xenos graphics backend.");
    return nullptr;
  }
  const std::filesystem::path path=PluginFileName(name);
#else
  auto path = rex::filesystem::GetExecutableFolder() / PluginFileName(name);''')
edit("src/system/gpu_plugin_loader.cpp",
'''    return nullptr;
  }

  platform::DynamicLibrary library;''',
'''    return nullptr;
  }
#endif

  platform::DynamicLibrary library;''')
edit("src/core/filesystem_posix.cpp","#include <iostream>","#include <cerrno>\n#include <iostream>")
a="namespace filesystem {\n\nstd::filesystem::path GetExecutablePath()"
edit("src/core/filesystem_posix.cpp",a,'''namespace filesystem {

#if defined(__ANDROID__)
// The initial app only opens regular files materialized in private storage.
// Direct content-provider access is not implemented in this bootstrap.
bool IsAndroidContentUri(const std::string_view source) {
  return source.starts_with("content://");
}
int OpenAndroidContentFileDescriptor(const std::string_view, const char*) {
  errno=ENOTSUP;
  return -1;
}
#endif

std::filesystem::path GetExecutablePath()''')
edit("src/ui/windowed_app_main_sdl.cpp",'''#else

int main(int argc, char* argv[]) {
  return RunWindowedApp(argc, argv);
}

#endif''',
'''#elif REX_PLATFORM_ANDROID

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_system.h>
#include <filesystem>
#include <string_view>
#include <rex/memory/utils.h>
#include <rex/thread.h>

int main(int argc,char* argv[]) {
  const char* files=SDL_GetAndroidInternalStoragePath();
  if (!files || *files!='/') return EXIT_FAILURE;
  const std::filesystem::path data=std::filesystem::path(files)/"uno";
  constexpr std::string_view id_prefix="--uno-owned-id=";
  std::string id;
  for (int a=1;a<argc;++a) {
    const std::string_view argument=argv[a];
    if (argument.starts_with(id_prefix)) id=argument.substr(id_prefix.size());
  }
  if (id.size()!=64 || id.find_first_not_of("0123456789abcdef")!=std::string::npos) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"The private UNO content index was not prepared.");
    return EXIT_FAILURE;
  }
  const auto owned=data/"installs"/id;
  const auto game=owned/"game";
  const auto update=owned/"update";
  const auto expected=std::filesystem::is_regular_file(game/"default.xex") &&
      std::filesystem::is_regular_file(game/"default.xexp") &&
      std::filesystem::is_regular_file(update/"default.xexp");
  if (!expected) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"UNO or Title Update 5 is not prepared in private app storage.");
    return EXIT_FAILURE;
  }
  std::error_code ec;
  std::filesystem::create_directories(data/"logs",ec);
  if (ec || setenv("HOME",files,1)!=0 || setenv("UNO_ANDROID_DATA",data.c_str(),1)!=0 ||
      setenv("UNO_SETTINGS_TOOL_ROOT",data.c_str(),1)!=0)
    return EXIT_FAILURE;
  rex::memory::AndroidInitialize();
  rex::thread::AndroidInitialize();
  std::vector<std::string> args;
  for (int a=0;a<argc;++a) {
    if (!std::string_view(argv[a]).starts_with(id_prefix)) args.emplace_back(argv[a]);
  }
  args.push_back("--game_data_root="+game.string());
  args.push_back("--update_data_root="+update.string());
  args.push_back("--log_file="+(data/"logs/uno_2006.log").string());
  std::vector<char*> native;
  native.reserve(args.size()+1);
  for (auto& arg:args) native.push_back(arg.data());
  native.push_back(nullptr);
  const int rc=RunWindowedApp(static_cast<int>(args.size()),native.data());
  rex::thread::AndroidShutdown();
  rex::memory::AndroidShutdown();
  return rc;
}

#else

int main(int argc, char* argv[]) {
  return RunWindowedApp(argc, argv);
}

#endif''')


edit("thirdparty/CMakeLists.txt",'''set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)''',
'''if(ANDROID)
    # The Android activity loads matching SDL JNI code from libSDL3.so.
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()''')
