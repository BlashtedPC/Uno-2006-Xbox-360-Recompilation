cmake_minimum_required(VERSION 3.20)
# Built as an LLVM_EXTERNAL_PROJECT, never included in the existing QA APK.
if(NOT TARGET clangFrontendTool OR NOT TARGET lldELF)
  message(FATAL_ERROR "Configure the pinned LLVM tree with clang and lld enabled.")
endif()
add_library(uno_setup_compiler SHARED uno_setup_compiler.cpp)
set_property(TARGET uno_setup_compiler PROPERTY CXX_STANDARD 17)
target_include_directories(uno_setup_compiler PRIVATE
  "${LLVM_MAIN_SRC_DIR}/../clang/include" "${LLVM_BINARY_DIR}/tools/clang/include"
  "${LLVM_MAIN_SRC_DIR}/../lld/include")
target_compile_options(uno_setup_compiler PRIVATE -fvisibility=hidden -fexceptions)
target_link_libraries(uno_setup_compiler PRIVATE clangFrontendTool clangDriver lldELF lldCommon
  LLVMAArch64CodeGen LLVMAArch64AsmParser LLVMAArch64Desc LLVMAArch64Info LLVMAsmPrinter)
target_link_options(uno_setup_compiler PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384"
  "-Wl,--gc-sections" "-Wl,--exclude-libs,ALL")
