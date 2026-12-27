from pathlib import Path
import shutil
root=Path('private-deps/rexglue-src')
def replace(name, old, new):
    p=root/name
    data=p.read_text(encoding="utf-8")
    assert data.count(old)==1, name
    p.write_text(data.replace(old,new),encoding="utf-8",newline="\n")
for src,dest in [
    ("uno_android_fiber_context.h","include/rex/thread/uno_android_fiber_context.h"),
    ("uno_android_fiber_switch.S","src/core/uno_android_fiber_switch.S"),
    ("fiber_android.cpp","src/core/fiber_android.cpp"),
]:
    shutil.copyfile(Path("private-runtime")/src,root/dest)
replace("include/rex/thread/fiber.h","#if REX_PLATFORM_LINUX || REX_PLATFORM_MAC\n",
'''#if REX_PLATFORM_ANDROID
#include <rex/thread/uno_android_fiber_context.h>
#elif REX_PLATFORM_LINUX || REX_PLATFORM_MAC
''')
replace("include/rex/thread/fiber.h","#elif REX_PLATFORM_LINUX || REX_PLATFORM_MAC\n  ucontext_t",
'''#elif REX_PLATFORM_ANDROID
  UnoAndroidFiberContext context_{};
  void* stack_mapping_ = nullptr;
  size_t stack_mapping_size_ = 0;
  const void* owner_ = nullptr;
  void (*entry_)(void*) = nullptr;
  void* arg_ = nullptr;
  static void Trampoline();
#elif REX_PLATFORM_LINUX || REX_PLATFORM_MAC
  ucontext_t''')
replace("src/core/fiber_posix.cpp","#if REX_PLATFORM_LINUX || REX_PLATFORM_MAC",
        "#if (REX_PLATFORM_LINUX || REX_PLATFORM_MAC) && !REX_PLATFORM_ANDROID")
replace("src/core/CMakeLists.txt","# Xenos data-format layer",
'''if(ANDROID)
    enable_language(ASM)
    if(CMAKE_CXX_FLAGS MATCHES "shadow-call-stack")
        message(FATAL_ERROR "Android fiber switching requires a separately validated shadow-call-stack backend.")
    endif()
    target_sources(rexcore PRIVATE fiber_android.cpp uno_android_fiber_switch.S)
endif()

# Xenos data-format layer''')
replace("src/core/CMakeLists.txt","elseif(UNIX)\n    target_link_libraries(rexcore PRIVATE pthread rt dl)",
'''elseif(ANDROID)
    target_link_libraries(rexcore PRIVATE android log dl)
elseif(UNIX)
    target_link_libraries(rexcore PRIVATE pthread rt dl)''')
replace("CMakeLists.txt","elseif(UNIX AND NOT APPLE)\n    if(REX_TARGET_PROCESSOR",
'''elseif(ANDROID)
    if(NOT REX_TARGET_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        message(FATAL_ERROR "The UNO Android prototype requires arm64-v8a.")
    endif()
    set(REX_PLATFORM "android-arm64")
elseif(UNIX AND NOT APPLE)
    if(REX_TARGET_PROCESSOR''')

