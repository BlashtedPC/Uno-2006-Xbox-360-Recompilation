$ErrorActionPreference='Stop'
$d=(Resolve-Path private-deps/llvm-android-embed-21).Path
$s=Join-Path $d 'llvm-project-21.1.8.src/llvm'
$p=(Resolve-Path private-setup-app/native-builder-prototype/compiler).Path
$n='C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
$t=(Resolve-Path private-deps/ndk-win-r30/android-ndk-r30/build/cmake/android.toolchain.cmake).Path
$deadline=[DateTime]::UtcNow.AddMinutes(35)
$needed=@('llvm-tblgen.exe','llvm-min-tblgen.exe','clang-tblgen.exe')
while (@($needed|Where-Object{!(Test-Path -LiteralPath "$d/host-rc/bin/$_")}).Count) {
  if ((Test-Path "$d/host-build.log") -and (Select-String "$d/host-build.log" -Pattern '^ninja: build stopped:' -Quiet)){throw "Host tools build stopped. See host-build.log"}
  if ([DateTime]::UtcNow -ge $deadline){throw "Timed out waiting for LLVM host tools"}
  Start-Sleep -Seconds 8
}
Start-Sleep -Seconds 3
& cmake -S $s -B "$d/arm" -G Ninja "-DCMAKE_MAKE_PROGRAM=$n" "-DCMAKE_TOOLCHAIN_FILE=$t" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared '-DCMAKE_BUILD_TYPE=Release' '-DLLVM_ENABLE_PROJECTS=clang;lld' '-DLLVM_EXTERNAL_PROJECTS=uno_setup_adapter' "-DLLVM_EXTERNAL_UNO_SETUP_ADAPTER_SOURCE_DIR=$p" "-DLLVM_NATIVE_TOOL_DIR=$d/host-rc/bin" "-DLLVM_TABLEGEN=$d/host-rc/bin/llvm-tblgen.exe" "-DCLANG_TABLEGEN=$d/host-rc/bin/clang-tblgen.exe" "-DLLVM_HEADERS_TABLEGEN=$d/host-rc/bin/llvm-min-tblgen.exe" '-DLLVM_TARGETS_TO_BUILD=AArch64' '-DLLVM_TARGET_ARCH=AArch64' '-DLLVM_HOST_TRIPLE=aarch64-unknown-linux-android' '-DLLVM_DEFAULT_TARGET_TRIPLE=aarch64-linux-android29' '-DLLVM_INCLUDE_TESTS=OFF' '-DLLVM_INCLUDE_BENCHMARKS=OFF' '-DLLVM_INCLUDE_EXAMPLES=OFF' '-DLLVM_ENABLE_ZLIB=OFF' '-DLLVM_ENABLE_ZSTD=OFF' '-DLLVM_ENABLE_LIBXML2=OFF' '-DLLVM_ENABLE_TERMINFO=OFF' '-DLLVM_ENABLE_ASSERTIONS=OFF' '-DLLVM_ENABLE_CRASH_OVERRIDES=OFF' '-DLLVM_PARALLEL_LINK_JOBS=1' *> "$d/arm-config.log"
if($LASTEXITCODE){Get-Content "$d/arm-config.log" -Tail 55;throw "Android ARM64 config failed"}
$env:CMAKE_BUILD_PARALLEL_LEVEL='8'
& cmake --build "$d/arm" --target uno_setup_compiler --parallel 8 *> "$d/arm-build.log"
if($LASTEXITCODE){throw "Android compiler build failed. See arm-build.log"}
Get-ChildItem "$d/arm" -Recurse -Filter 'libuno_setup_compiler.so' | Select-Object FullName,Length