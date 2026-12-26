param(
  [Parameter(Mandatory)][string]$BuildRoot,
  [switch]$AcceptVsLicense,
  [switch]$PromptForVsLicense
)
$ErrorActionPreference = 'Stop'
$env:PSModulePath = "$PSHOME/Modules;$env:PSModulePath"
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$bundle = Split-Path -Parent $PSScriptRoot
$sdk = Join-Path $PSScriptRoot 'sdk'
$source = Join-Path $BuildRoot 'port'
$build = Join-Path $BuildRoot 'build'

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
  Write-Output 'progress 0.25 Checking Windows build tools'
  $toolchain = Get-RecompBuildTools -AcceptVsLicense:$AcceptVsLicense -PromptForVsLicense:$PromptForVsLicense

  Copy-Item -LiteralPath "$bundle/port" -Destination $source -Recurse
  Write-Output 'progress 0.35 Applying Title Update 5 and translating the verified UNO executable'
  & "$PSScriptRoot/codegen/rexglue.exe" codegen "$source/uno_2006_tu5_manifest.toml"
  if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath "$source/generated/default/sources.cmake")) {
    throw 'ReXGlue could not translate the updated game.'
  }

  Write-Output 'progress 0.50 Compiling UNO locally (may take a few minutes to complete)'
  $configure = @('-S', $source, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
      "-DCMAKE_MAKE_PROGRAM=$($toolchain.Ninja.Replace('\','/'))",
      "-DCMAKE_RC_COMPILER=$($toolchain.Rc.Replace('\','/'))",
      "-DCMAKE_C_COMPILER=$($toolchain.Clang.Replace('\','/'))",
      "-DCMAKE_CXX_COMPILER=$($toolchain.ClangXX.Replace('\','/'))",
      "-DCMAKE_PREFIX_PATH=$($sdk.Replace('\','/'))", "-DUNO_LOCAL_BUILD_TOOLS=$($PSScriptRoot.Replace('\','/'))")
  & $toolchain.CMake @configure
  if ($LASTEXITCODE -ne 0) { throw 'CMake could not configure the local UNO build.' }
  $jobs = [Math]::Min(8, [Environment]::ProcessorCount)
  & $toolchain.CMake --build $build --target uno_2006_tu5 --parallel $jobs
  if ($LASTEXITCODE -ne 0) { throw 'The local UNO compile failed.' }

  Repair-UnoPreviewSpacing "$BuildRoot/game/XArialUni.ttf"

  $bin = Join-Path $BuildRoot 'bin'
  New-Item -ItemType Directory -Path $bin | Out-Null
  Copy-Item -LiteralPath "$build/uno_2006.exe","$sdk/bin/rexruntime.dll","$sdk/bin/rexgpu-xenos.dll" -Destination $bin
  foreach ($resource in @('CommunityEvents.txt','UNO-Country-Flags.png','UNO-Country-Flags.txt','UNO-Daily-Notes.txt')) {
    Copy-Item -LiteralPath (Join-Path $bundle $resource) -Destination $bin
  }
  Write-Output 'progress 0.95 Local UNO build is ready'
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
}
