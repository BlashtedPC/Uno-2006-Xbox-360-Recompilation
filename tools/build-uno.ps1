param(
  [Parameter(Mandatory)][string]$BuildRoot,
  [switch]$AcceptVsLicense,
  [switch]$PromptForVsLicense
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/uno-build-preflight.ps1"
Assert-UnoSourceInventory (Join-Path "$PSScriptRoot" "host-abi.json")

$env:PSModulePath = "$PSHOME/Modules;$env:PSModulePath"
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$bundle = Split-Path -Parent $PSScriptRoot
$sdk = Join-Path $PSScriptRoot 'sdk'
$source = Join-Path $BuildRoot 'port'
$build = Join-Path $BuildRoot 'build'
$scratch=$null
$scratchParent=$null
# ReXGlue codegen internally narrows Windows paths. The compiler
# and source may be installed under a perfectly valid Unicode user name.
# Use an ASCII-only, per-attempt workspace when needed; keep settings,
# diagnostics, player inputs and final installed files in their real paths.
function Test-UnoAsciiPath([string]$Path) {
  return $Path -cmatch '^[\x20-\x7E]+$'
}
function Test-UnoCompilerRoot([string]$Path) {
  return (Test-UnoAsciiPath $Path) -and $Path.Length -le 100
}
function Test-UnoScratchBase([string]$Path) {
  return (Test-UnoAsciiPath $Path) -and $Path.Length -le 56 -and $Path -ne [IO.Path]::GetPathRoot($Path)
}
function New-UnoAsciiScratch([string]$InstallRoot) {
  $bases=@()
  $parent=Split-Path -Parent $InstallRoot
  while ($parent) {
    if ((Test-UnoScratchBase $parent) -and (Test-Path -LiteralPath $parent -PathType Container)) {
      $bases+=@($parent);break
    }
    $next=Split-Path -Parent $parent
    if (!$next -or $next -eq $parent) { break }
    $parent=$next
  }
  $bases+=@([IO.Path]::GetTempPath())
  if ($env:PUBLIC) {$bases+=@(Join-Path $env:PUBLIC 'Documents')}
  foreach($base in $bases | Select-Object -Unique) {
    if (!$base -or !(Test-Path -LiteralPath $base -PathType Container)) {continue}
    $base=[IO.Path]::GetFullPath($base)
    if (!(Test-UnoScratchBase $base)) {continue}
    $path=Join-Path $base ('uno-compiler-'+[guid]::NewGuid().ToString('N'))
    if (Test-Path -LiteralPath $path) {continue}
    try {
      $created=[IO.Directory]::CreateDirectory($path)
      if ($created.Attributes -band [IO.FileAttributes]::ReparsePoint) {throw 'Unexpected scratch reparse point'}
      return $created.FullName
    } catch {continue}
  }
  throw 'ReXGlue needs a short ASCII compiler workspace; no suitable writable folder was found. Move the extracted UNO tools or installation folder to a shorter path using basic Latin characters, then retry. Your game files and saves are unchanged.'
}
function Remove-UnoAsciiScratch([string]$Path,[string]$ExpectedParent) {
  if (!$Path -or !(Test-Path -LiteralPath $Path -PathType Container)) {return}
  $resolved=(Resolve-Path -LiteralPath $Path).Path
  if ([IO.Path]::GetDirectoryName($resolved) -ine $ExpectedParent -or
      [IO.Path]::GetFileName($resolved) -cnotmatch '^uno-compiler-[0-9a-f]{32}$' -or
      ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint)) {return}
  if (Get-ChildItem -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue |
      Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint} | Select-Object -First 1) {return}
  Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue
}


function Verify-File($Path, $Expected, $Label) {
  $stream = [IO.File]::OpenRead($Path)
  $sha = [Security.Cryptography.SHA256]::Create()
  try { $actual = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '') }
  finally { $sha.Dispose(); $stream.Dispose() }
  if ($actual -ne $Expected) {
    throw "Unsupported or damaged $Label. Select your original UNO game and the matching Title Update 5."
  }
}

# The native preview uses XArialUni. Center its lowercase j without changing
# the glyph's advance, the localized string, or the original player files.
# Touch only the verified font in the setup staging folder.
function Repair-UnoPreviewSpacing([string]$Path) {
  if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { return }
  $font = [IO.File]::ReadAllBytes($Path)
  $sha = [Security.Cryptography.SHA256]::Create()
  try {
    $actual = [BitConverter]::ToString($sha.ComputeHash($font)).Replace('-', '')
    if ($actual -ne '4887C317C61D88F9F7115B01248B00AEA41A69FAEEEA7E840099DC5EE271F401') { return }

    # +157 font units for j's left bearing, outline bounds, and first x delta.
    # Advance, contour shape, other glyphs, and table offsets stay the same.
    # The leading entries repair the corresponding TrueType checksums.
    $patches = @{
      32   = [byte[]]@(0x1e,0x49,0x66,0xba)
      80   = [byte[]]@(0x7e,0xcc,0xb3,0xb0)
      132  = [byte[]]@(0xc4,0x97,0x46,0x75)
      1722 = [byte[]]@(0x00,0x41)
      9100 = [byte[]]@(0x00,0x41)
      9104 = [byte[]]@(0x01,0xda)
      9133 = [byte[]]@(0x01,0xda)
    }
    foreach ($patch in $patches.GetEnumerator()) {
      [Array]::Copy($patch.Value, 0, $font, [int]$patch.Key, $patch.Value.Length)
    }
    $result = [BitConverter]::ToString($sha.ComputeHash($font)).Replace('-', '')
    if ($result -ne '25CD7907A4517C3294DA3DABA9E47E101209A6327D8B510539D3C16C16019E8D') {
      throw 'Could not verify the local UNO font spacing adjustment.'
    }
    [IO.File]::WriteAllBytes($Path, $font)
  } finally { $sha.Dispose() }
}

try {
  Verify-File "$BuildRoot/game/default.xex" '59B20F599AD6ADEEC432DB533F05F752DC92C4C01E2F6D6C6B382DCF962221A7' 'UNO executable'
  Verify-File "$BuildRoot/game/Uno.xzp" '1F5AF8FF9731B943C75F9AC0D9B204737A039CD97F29127B809332F42091F5AE' 'UNO base game archive'
  Verify-File "$BuildRoot/update/default.xexp" '88A18CFC681D0D0C8DE48378F244FE5CF4CABFAD8FE467A6A65D3EAE6032F645' 'Title Update 5 executable patch'
  Verify-File "$BuildRoot/update/Uno.xzp" '5485B240B1B9128F769217EFF4A166EA0BEAB54365F7010BE71D66071E54DA54' 'Title Update 5 archive'

  . "$PSScriptRoot/windows-build-tools.ps1"
  $script:UnoAbiProbeRoot = Join-Path $BuildRoot 'setup-diagnostics'
  Write-Output 'progress 0.25 Checking Windows build tools and C++ runtime compatibility'
  $toolchain = Get-RecompBuildTools -AcceptVsLicense:$AcceptVsLicense -PromptForVsLicense:$PromptForVsLicense

  $fingerprint = Get-UnoToolchainFingerprint $toolchain (Join-Path $PSScriptRoot 'host-abi.json')
  if (!(Test-UnoCompilerRoot $BuildRoot) -or !(Test-UnoCompilerRoot $bundle)) {
    $scratch=New-UnoAsciiScratch $BuildRoot
    $scratchParent=[IO.Path]::GetDirectoryName($scratch)
    $source=Join-Path $scratch 'port'
    $build=Join-Path $scratch 'build'
    if (!(Test-UnoCompilerRoot $sdk)) {
      $originalSdk=$sdk
      $sdk=Join-Path $scratch 'sdk'
      Copy-Item -LiteralPath $originalSdk -Destination $sdk -Recurse
    }
    Write-Output 'Using a short isolated ASCII compiler workspace for this installation path; your installation and saves stay in their original folders.'
  }
  if (Test-Path -LiteralPath $source) {
    # Keep interrupted attempts untouched and isolate new generated sources.
    $source = Join-Path $BuildRoot ('port-retry-' + [guid]::NewGuid().ToString('N'))
  }
  if (Test-Path -LiteralPath $build) {
    $build = Join-Path $BuildRoot ('build-' + $fingerprint.Substring(0,16) + '-' + [guid]::NewGuid().ToString('N'))
  }
  Copy-Item -LiteralPath "$bundle/port" -Destination $source -Recurse
  Set-Content -LiteralPath (Join-Path $script:UnoAbiProbeRoot 'toolchain-fingerprint.txt') -Value $fingerprint -Encoding ASCII
  Write-Output 'progress 0.35 Applying Title Update 5 and translating the verified UNO executable'
    $assets=Join-Path $source 'assets'
  New-Item -ItemType Directory -Force $assets | Out-Null
  Copy-Item -LiteralPath "$BuildRoot/game/default.xex","$BuildRoot/update/default.xexp" -Destination $assets
  Invoke-UnoBuildStep "$sdk/bin/rexglue.exe" @('codegen',"$source/uno_2006_tu5_manifest.toml") (Join-Path $script:UnoAbiProbeRoot 'codegen.log') 'Translating verified UNO/TU5'
  if (!(Test-Path -LiteralPath "$source/generated/default/sources.cmake")) {
    throw 'ReXGlue could not translate the updated game.'
  }

  Write-Output 'progress 0.50 Compiling UNO locally (may take a few minutes to complete)'
  $configure = @('-S', $source, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
      "-DCMAKE_MAKE_PROGRAM=$($toolchain.Ninja.Replace('\','/'))",
      "-DCMAKE_RC_COMPILER=$($toolchain.Rc.Replace('\','/'))",
      "-DCMAKE_C_COMPILER=$($toolchain.Clang.Replace('\','/'))",
      "-DCMAKE_CXX_COMPILER=$($toolchain.ClangXX.Replace('\','/'))",
      "-DCMAKE_PREFIX_PATH=$($sdk.Replace('\','/'))", "-DUNO_LOCAL_BUILD_TOOLS=$($PSScriptRoot.Replace('\','/'))")
  Invoke-UnoBuildStep $toolchain.CMake $configure (Join-Path $script:UnoAbiProbeRoot 'cmake-configure.log') 'CMake configuration'
  $freeMiB=-1.0
  try { $available=(Get-CimInstance Win32_OperatingSystem -ErrorAction Stop).FreePhysicalMemory; if($null -ne $available){$freeMiB=[double]$available / 1024} } catch {}
  $jobs=Get-UnoBuildJobs ([Environment]::ProcessorCount) $freeMiB
  Write-Output "Setup using $jobs compiler workers based on CPU and available memory."
  Invoke-UnoNinjaBuild $toolchain.CMake @('--build',$build,'--target','uno_2006_tu5') $jobs (Join-Path $script:UnoAbiProbeRoot 'ninja-build.log')

  Repair-UnoPreviewSpacing "$BuildRoot/game/XArialUni.ttf"

  $bin = Join-Path $BuildRoot 'bin'
  New-Item -ItemType Directory -Path $bin | Out-Null
  Copy-Item -LiteralPath "$build/uno_2006_tu5.exe" -Destination $bin
  $dlls=@(Get-ChildItem -LiteralPath $build -File -Filter '*.dll')
  if(!$dlls.Count){throw 'SDK 0.16 runtime staging produced no DLLs.'}
  $dlls | Copy-Item -Destination $bin
  # These verified title runtime replacements must survive CMake deployment.
  # Pin the final installed binaries, not just the copy in the SDK folder.
  foreach($pinned in @('rexhid-sdl3.dll','rexui.dll','SDL3.dll','rexapu-sdl3.dll','rexgpu-xenos-d3d12.dll','rexgpu-xenos-vulkan.dll','rexgpu-xenos-null.dll')){
      $source=Join-Path $PSScriptRoot "sdk/bin/$pinned"
      if(!(Test-Path -LiteralPath $source -PathType Leaf)){throw "Pinned runtime is missing: $pinned"}
      Copy-Item -LiteralPath $source -Destination (Join-Path $bin $pinned) -Force
      if((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath (Join-Path $bin $pinned)).Hash){throw "Runtime copy verification failed: $pinned"}
  }
  foreach($module in @('rexbase.dll','rexkernel.dll','rexxam.dll','rexfilesystem.dll','rexgpu.dll','rexgpu-xenos-d3d12.dll','rexgpu-xenos-vulkan.dll','rexhid-sdl3.dll','rexapu-sdl3.dll','rexui.dll','rexui-sdl3.dll','SDL3.dll')){
      if(!(Test-Path -LiteralPath (Join-Path $bin $module) -PathType Leaf)){throw "Setup is missing required runtime module: $module"}
  }
  # When publisher preconfigures UNO Rich Presence, verify the exact installed provider.
  $discordRuntime=Join-Path $bundle 'port/discord-runtime'
  if(Test-Path -LiteralPath (Join-Path $discordRuntime 'application-id.txt') -PathType Leaf){
    foreach($module in @('uno_discord_provider.dll','discord_partner_sdk.dll')){
      $original=Join-Path $discordRuntime $module
      $installed=Join-Path $bin $module
      if(!(Test-Path -LiteralPath $installed -PathType Leaf) -or
         (Get-FileHash -LiteralPath $original).Hash -ne (Get-FileHash -LiteralPath $installed).Hash){
        throw "UNO Rich Presence runtime copy verification failed: $module"
      }
    }
  }
  foreach ($resource in @('CommunityEvents.txt','UNO-Country-Flags.png','UNO-Country-Flags.txt','UNO-Daily-Notes.txt')) {
    Copy-Item -LiteralPath (Join-Path $bundle $resource) -Destination $bin
  }
  # Exact installed binary and verified local game copies. This receipt is
  # checked in full on explicit Easy Setup/repair and by --verify-install;
  # regular play checks size and file type without rehashing every DLL.
  $entries=@(
    'bin/uno_2006_tu5.exe','bin/rexapp.dll','bin/rexapu-sdl3.dll','bin/rexapu.dll','bin/rexbase.dll','bin/rexfilesystem.dll','bin/rexgpu-xenos-d3d12.dll','bin/rexgpu-xenos-null.dll','bin/rexgpu-xenos-vulkan.dll','bin/rexgpu.dll','bin/rexhid-sdl3.dll','bin/rexhid-xinput.dll','bin/rexhid.dll','bin/rexkernel.dll','bin/rexppc.dll','bin/rexui-sdl3.dll','bin/rexui.dll','bin/rexxam.dll','bin/rexxbdm.dll','bin/SDL3.dll','game/default.xex','game/default.xexp','game/Uno.xzp','update/default.xexp','update/Uno.xzp'
  )
  if(Test-Path -LiteralPath (Join-Path $discordRuntime 'application-id.txt') -PathType Leaf){
    $entries+=@('bin/uno_discord_provider.dll','bin/discord_partner_sdk.dll')
  }
  $lines=@(foreach($entry in $entries){
    $file=Get-Item -LiteralPath (Join-Path $BuildRoot $entry) -ErrorAction Stop
    if($file.Length -le 0 -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Invalid installed file: $entry"}
    $hash=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash $($file.Length) $entry"
  })
  Set-Content -LiteralPath (Join-Path $BuildRoot 'install-integrity.sha256') -Value $lines -Encoding ASCII
  Write-Output 'progress 0.95 Local UNO build is ready'
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
} finally {
  if ($scratch) {Remove-UnoAsciiScratch $scratch $scratchParent}
}


