# Use the running PowerShell's own built-in modules before the first hash/ABI check.
$unoSystemModules=Join-Path $PSHOME 'Modules'
$unoOtherModules=@($env:PSModulePath -split [IO.Path]::PathSeparator |
    Where-Object { $_ -and $_ -ne $unoSystemModules })
$env:PSModulePath=(@($unoSystemModules)+$unoOtherModules) -join [IO.Path]::PathSeparator
# An inherited PowerShell 7 module directory may shadow the Windows PowerShell
# Utility module even when the native path is present. Load the native module by
# absolute path, before evaluating any release pin.
Import-Module (Join-Path $unoSystemModules 'Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1') -ErrorAction Stop

# Windows setup preflight checks the real import-library ABI required by the
# locally rebuilt title source and pinned SDK runtime. It does not run the generated game or change the system.
function Assert-UnoSourceInventory([string]$ManifestPath) {
    if (!(Test-Path -LiteralPath $ManifestPath -PathType Leaf)) {
        throw 'UNO host ABI manifest is missing. Extract the complete tools ZIP and retry.'
    }
    $abi = Get-Content -LiteralPath $ManifestPath -Raw | ConvertFrom-Json
    if ($abi.schema -ne 2 -or $abi.architecture -ne 'x64' -or $abi.crt -ne 'MD' -or $abi.sdk -ne '0.16.0') {
        throw 'UNO 2.0 source/SDK ABI manifest is invalid.'
    }
    $bundleRoot = Split-Path -Parent (Split-Path -Parent $ManifestPath)
    if ($abi.qualification.kind -cne 'actual-sdk016-native-build-runtime-setup' -or
        $abi.qualification.sha256 -cnotmatch '^[a-f0-9]{64}$') {
        throw 'UNO SDK 0.16 installer is not qualified; no build or game operation was started.'
    }
    $qualificationPath = Join-Path $bundleRoot 'tools/sdk016-runtime-qualification.json'
    if (!(Test-Path -LiteralPath $qualificationPath -PathType Leaf) -or
        (Get-FileHash -LiteralPath $qualificationPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $abi.qualification.sha256) {
        throw 'UNO SDK 0.16 runtime qualification receipt is missing or has changed.'
    }

    if (!$abi.files -or @($abi.files).Count -lt 1) { throw 'UNO source/SDK inventory is empty.' }
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($row in $abi.files) {
        if (!$seen.Add([string]$row.path)) { throw "Duplicate UNO source/SDK inventory entry: $($row.path)" }
        $allowedPath = ($row.path -cmatch '^(port|tools/sdk|tools/prepare-src)/[A-Za-z0-9_./+-]+$') -or
                       ($row.path -cin @('Start UNO VR.cmd','Start UNO VR.ps1','vr/UnoVrScreen.exe','uno_2006_prepare.exe','standalone-build.ps1','tools/uno-build-preflight.ps1','tools/build-uno.ps1','tools/windows-build-tools.ps1','tools/sdk016-runtime-qualification.json'))
        if (!$allowedPath -or $row.path -match '(^|/)\.\.(/|$)' -or $row.sha256 -cnotmatch '^[a-f0-9]{64}$') { throw "Invalid UNO source/SDK inventory entry: $($row.path)" }
        $obj=Join-Path $bundleRoot $row.path
        if (!(Test-Path -LiteralPath $obj -PathType Leaf) -or (Get-FileHash -LiteralPath $obj -Algorithm SHA256).Hash.ToLowerInvariant() -ne $row.sha256) { throw "UNO source/SDK file is missing or has changed: $($row.path). Extract a fresh ZIP." }
    }
    Assert-UnoLinkInventory $bundleRoot $seen
}

function Assert-UnoLinkInventory([string]$BundleRoot, $Seen) {
    # Do not admit stale title objects or SDK linker/runtime files absent from
    # the exact .16 release inventory.
    foreach ($dir in @((Join-Path $BundleRoot 'port'),(Join-Path $BundleRoot 'tools/sdk'))) {
        if (!(Test-Path -LiteralPath $dir -PathType Container)) { throw "UNO source/SDK directory missing: $dir" }
        foreach ($file in Get-ChildItem -LiteralPath $dir -Recurse -File) {
            $rel = $file.FullName.Substring($BundleRoot.Length + 1).Replace('\','/')
            if ($file.Extension -ieq '.obj' -or ($file.Extension -ieq '.lib' -and $rel.StartsWith('port/', [StringComparison]::OrdinalIgnoreCase))) {
                throw "Unexpected prebuilt UNO object or static library: $rel. Extract a fresh source release."
            }
            if ($rel.StartsWith('tools/sdk/', [StringComparison]::OrdinalIgnoreCase) -and $file.Extension -iin @('.lib','.dll','.cmake') -and
                !$rel.StartsWith('tools/sdk/licenses/', [StringComparison]::OrdinalIgnoreCase) -and !$Seen.Contains($rel)) {
                throw "Unpinned UNO SDK linker/runtime input: $rel"
            }
        }
    }
}

function Test-UnoHostAbi([string]$ClangXX, [string]$ProbeRoot, [string]$ManifestPath) {
    Assert-UnoSourceInventory $ManifestPath
    # No precompiled guest or host objects: compile the STL probe with the
    # exact discovered headers/libraries used by the complete source build.
    $trial = Join-Path $ProbeRoot ('abi-' + [guid]::NewGuid().ToString('N'))
    New-Item -Path $trial -ItemType Directory -Force | Out-Null
    $cpp = Join-Path $trial 'probe.cpp'
    $exe = Join-Path $trial 'probe.exe'
    $log = Join-Path $trial 'probe.log'
    @(
        '#include <algorithm>'
        '#include <cstdint>'
        '#include <memory>', '#include <vector>', '#include <filesystem>',
        'int main(int argc,char**) { std::uint64_t x[] = {1,1,static_cast<std::uint64_t>(argc+1)}; std::vector<std::shared_ptr<int>> p{std::make_shared<int>(2),std::make_shared<int>(1)}; std::stable_sort(p.begin(),p.end(),[](const auto& a,const auto& b){return *a<*b;}); return (std::unique(x,x+3)-x)==2 && *p.front()==1 ? 0 : 1; }'
    ) | Set-Content -LiteralPath $cpp -Encoding ASCII
    $argv = @('--target=x86_64-pc-windows-msvc','-std=c++23','-O2','-DNDEBUG',
        '-fms-runtime-lib=dll','-fuse-ld=lld-link',$cpp,'-o',$exe)
    $priorPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $output = @(& $ClangXX @argv 2>&1 | ForEach-Object { $_.ToString() })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $priorPreference }
    @("Compiler: $ClangXX","MSVC toolset: $env:VCToolsInstallDir",
      "Windows SDK: $env:WindowsSDKVersion","LIB: $env:LIB","INCLUDE: $env:INCLUDE",
      "Compiler exit: $code") + $output | Set-Content -LiteralPath $log -Encoding UTF8
    if ($code -ne 0 -or !(Test-Path -LiteralPath $exe -PathType Leaf)) {
        $detail = @($output | Where-Object { $_ -match '(?i)undefined symbol|error:|fatal error' } | Select-Object -First 4)
        if (!$detail) { $detail = @($output | Select-Object -Last 4) }
        [Console]::Error.WriteLine("UNO cannot link the required MSVC C++ runtime with this toolset ($env:VCToolsInstallDir). $($detail -join '; ')")
        [Console]::Error.WriteLine("Toolchain compatibility log: $log")
        return $false
    }
    # Run only the tiny synthetic probe, never the title. This also validates
    # that the installed VC Redistributable can load the required symbols.
    try {
        $probeProcess = Start-Process -FilePath $exe -WorkingDirectory $trial -WindowStyle Hidden -PassThru -Wait
        $runtimeCode = $probeProcess.ExitCode
    } catch { $runtimeCode = -1 }
    Add-Content -LiteralPath $log -Value "Runtime probe exit: $runtimeCode"
    if ($runtimeCode -ne 0) {
        [Console]::Error.WriteLine("UNO's C++ runtime linked but the local runtime probe did not run (exit $runtimeCode). Update the Microsoft Visual C++ x64 Redistributable and Build Tools. Details: $log")
        return $false
    }
    [Console]::WriteLine("UNO 2.0 C++ compile/link/runtime compatibility passed.")
    return $true
}

function Get-UnoToolchainFingerprint($Tools, [string]$ManifestPath) {
    $parts = @($Tools.ClangXX,$Tools.Clang,$Tools.CMake,$Tools.Ninja,$Tools.Rc,
        $env:VCToolsInstallDir,$env:WindowsSDKVersion,$env:LIB,$env:INCLUDE,
        (Get-FileHash -LiteralPath $ManifestPath -Algorithm SHA256).Hash)
    foreach ($file in @($Tools.ClangXX,$Tools.Clang,$Tools.CMake,$Tools.Ninja)) {
        $parts += (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    }
    foreach ($relative in @('include/yvals_core.h','include/algorithm','include/regex','include/vector','include/memory','include/xutility','lib/x64/msvcprt.lib','lib/x64/msvcrt.lib','lib/x64/vcruntime.lib')) {
        $component = Join-Path $env:VCToolsInstallDir $relative
        if (!(Test-Path -LiteralPath $component -PathType Leaf)) { throw "UNO selected MSVC toolset is incomplete: $relative" }
        $parts += "$relative=$((Get-FileHash -LiteralPath $component -Algorithm SHA256).Hash)"
    }
    $sha = [Security.Cryptography.SHA256]::Create()
    try { ([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($parts -join "`n")))).Replace('-','').ToLowerInvariant() }
    finally { $sha.Dispose() }
}

# Recognize the actual linker failure, not the launcher wrapper's exit code.
function Get-UnoMsvcLinkFailureSymbols([string[]]$Lines) {
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($line in $Lines) {
        if ($line -match '(?i)(?:undefined symbol:|unresolved external symbol)\s+(?:__imp_)?(?<helper>__std_[A-Za-z0-9_]+)') {
            $symbol = $Matches.helper
            if ($seen.Add($symbol)) { $symbol }
        }
    }
}

# Stream native tool output through to RecompLauncher and retain the underlying
# command failure (including the initial compiler/linker diagnostic).
function Invoke-UnoBuildStep([string]$Tool, [string[]]$Arguments, [string]$Log, [string]$Label) {
    $priorPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        & $Tool @Arguments 2>&1 | ForEach-Object { $_.ToString() } |
            Tee-Object -FilePath $Log | ForEach-Object { [Console]::WriteLine($_) }
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $priorPreference }
    if ($code -ne 0) {
        $abiSymbols = @(Get-UnoMsvcLinkFailureSymbols @(Get-Content -LiteralPath $Log))
        if ($abiSymbols.Count -gt 0) {
            throw "$Label failed (exit $code): incompatible MSVC STL link ABI. Missing helpers: $($abiSymbols -join ', '). Update the official Visual Studio C++ Build Tools, then retry UNO setup with a fresh source staging directory. Log: $Log"
        }
        $detail = @(Get-Content -LiteralPath $Log | Where-Object { $_ -match '(?i)fatal error|undefined symbol|error:|CMake Error' } | Select-Object -First 4)
        if (!$detail) { $detail = @(Get-Content -LiteralPath $Log -Tail 5) }
        throw "$Label failed (exit $code). $($detail -join '; ') Log: $Log"
    }
}




# Retry a real explicit compiler/linker OOM once, reusing the same Ninja build
# directory and valid completed objects. Never retry a linker symbol mismatch
# or a user cancellation. Keep both logs for a useful support report.
# Let high-core PCs use more workers only when the current free-RAM budget
# supports them. Keep the established explicit-OOM retry and unknown-RAM fallback.
function Get-UnoBuildJobs([int]$CpuCount,[double]$FreeMiB=-1.0) {
    $cpu=[Math]::Max(1,[Math]::Min(32,$CpuCount))
    # Optional lower ceiling for memory-constrained systems and controlled builds.
    # Invalid overrides never raise the default limit.
    $maxJobs=0
    if([int]::TryParse($env:UNO_MAX_BUILD_JOBS,[ref]$maxJobs) -and $maxJobs -gt 0) {
        $cpu=[Math]::Min($cpu,$maxJobs)
    }
    if($FreeMiB -lt 0 -or [double]::IsNaN($FreeMiB) -or [double]::IsInfinity($FreeMiB)) {
        return [int][Math]::Max(1,[Math]::Min(2,$cpu))
    }
    # Account for large translation units and preserve RAM for Windows and concurrent apps.
    $reserve=[Math]::Max(4096,$FreeMiB*0.20)
    $budget=[Math]::Max(0,$FreeMiB-$reserve)
    return [int][Math]::Max(1,[Math]::Min($cpu,[Math]::Floor($budget/2048)))
}

function Invoke-UnoNinjaBuild([string]$Tool,[string[]]$Arguments,[int]$Jobs,[string]$Log) {
    $jobs = [Math]::Max(1,$Jobs)
    try {
        Invoke-UnoBuildStep $Tool ($Arguments + @('--parallel',[string]$jobs)) $Log 'UNO compilation'
    } catch {
        $failure=$_
        if ($jobs -le 1 -or !(Test-Path -LiteralPath $Log -PathType Leaf)) { throw }
        $cancelled=($failure.Exception.Message -match '(?i)exit (-1073741510|130|-2)\b') -or
            (Select-String -LiteralPath $Log -Pattern '(?i)interrupted by user|KeyboardInterrupt|received SIGINT|control-c' -Quiet)
        $memory=Select-String -LiteralPath $Log -Pattern '(?i)LLVM ERROR: out of memory|fatal error\s*(C1060|C1076|C3859)|LNK1102|fatal error:.*(?:out of memory|cannot allocate memory)|(?:clang(?:\+\+)?|lld-link|link):.*(?:out of memory|cannot allocate memory)|virtual memory exhausted|std::bad_alloc|the paging file is too small|not enough memory resources are available' -Quiet
        $abiSymbols = @(Get-UnoMsvcLinkFailureSymbols @(Get-Content -LiteralPath $Log))
        if ($cancelled -or $abiSymbols.Count -gt 0 -or !$memory) { throw }
        $reduced=[Math]::Max(1,[int][Math]::Floor($jobs/2.0))
        [Console]::WriteLine("Build ran out of memory; retrying unfinished Ninja work with $reduced workers.")
        $retryLog=Join-Path (Split-Path -Parent $Log) 'ninja-build-retry.log'
        Invoke-UnoBuildStep $Tool ($Arguments + @('--parallel',[string]$reduced)) $retryLog 'UNO compilation (reduced-memory retry)'
    }
}
