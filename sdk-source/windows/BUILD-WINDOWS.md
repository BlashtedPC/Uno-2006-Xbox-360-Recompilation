# Rebuild the Windows x64 FFmpeg libraries

This is third-party source for UnoRecomp-v1.5.0-Windows-x64.zip, not the UNO game,
recompilation code, or an installation download.

## What corresponds to the binary

- FFmpeg fork source: https://github.com/wmarti/FFmpeg/tree/0604b464c7cb4ebc94940cf1f324a3b26b87717c
- ReXGlue SDK base whose FFmpeg submodule pins that revision: https://github.com/xdzleo/rexglue-sdk/tree/7236893039fac7e6ce8a21351a430933899f9320
- Git status in the preserved FFmpeg checkout showed no tracked or untracked edits.
  FFmpeg/ contains that checkout's tracked archive; only filenames beginning with
  README were renamed to UPSTREAM-NOTES to distinguish upstream documentation
  from player installation instructions. Their contents are unmodified.
- ffmpeg-overlay/ is the ReXGlue integration overlay as used by its FFmpeg
  targets: codec_list.c, parser_list.c, and bsf_list.c. CMakeLists.txt uses
  the original FFmpeg target recipe with a standalone Windows x64 wrapper.
- config.h dispatches to the included config_windows_x86_64.h.
  No separate FFmpeg configure, MSYS shell, or game files are needed.

## Windows x64 build

Install LLVM Clang (verified with 23.1.7), CMake 3.25 or later, and Ninja.
Use an x64 Visual Studio Developer PowerShell or Native Tools prompt with
the MSVC C/C++ build tools and Windows SDK environment active. Ensure
clang.exe, cmake.exe and ninja.exe are discoverable on PATH. In this
folder run:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang
    cmake --build build --target libavcodec libavutil

The outputs are build/libavcodec.lib and build/libavutil.lib. These are
static COFF libraries. To use modified FFmpeg in a ReXGlue build, edit
the source/overlay, rebuild both libraries, and relink rexruntime with
both replacement .lib files and that runtime build's non-FFmpeg link
inputs. Alternatively, apply the same source/overlay edits in a
compatible complete ReXGlue SDK source tree and rebuild its rexruntime
target. Merely copying a standalone FFmpeg DLL beside rexruntime will
not replace the statically linked code in this release.

This source asset does not include or verify the complete non-FFmpeg
link inputs for both historical DLL versions. A full end-to-end
relink of both exact shipped runtime variants has not been established
by this source asset alone.
