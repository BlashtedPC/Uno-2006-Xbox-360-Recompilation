[CmdletBinding()]
param(
    [ValidateSet('Choose','Controller','Hands','Gaze')][string]$Mode = 'Choose',
    [ValidateRange(750,5000)][int]$GazeDwellMs = 1250,
    [string]$PreparedRoot,
    [switch]$AttachOnly,
    [switch]$Automatic,
    [switch]$CheckRuntime
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Get-UnoWindows {
    $found = @(Get-Process -Name @('uno_2006','uno_2006_tu5') -ErrorAction SilentlyContinue |
        Where-Object { $_.MainWindowHandle -ne 0 })
    foreach ($process in $found) {
        try {
            if (!$process.Path) { continue }
            $path = [IO.Path]::GetFullPath($process.Path)
            $bin = Split-Path -Parent $path
            if ((Split-Path -Leaf $bin) -ine 'bin') { continue }
            $root = Split-Path -Parent $bin
            if (!(Test-UnoReady $root)) { continue }
            [pscustomobject]@{ Id=$process.Id; Root=$root; Path=$path; StartTime=$process.StartTime }
        } catch { continue }
    }
}

function Test-UnoReady([string]$root) {
    foreach ($f in @('install-ready.txt','bin\uno_2006_tu5.exe','bin\rexkernel.dll','bin\rexgpu-xenos-d3d12.dll','bin\rexgpu-xenos-vulkan.dll',
                     'game\default.xex','game\default.xexp','update\Uno.xzp')) {
        if (!(Test-Path -LiteralPath (Join-Path $root $f) -PathType Leaf)) { return $false }
    }
    return $true
}

function Confirm-Target {
    param([object[]]$Candidates, [string]$ExactRoot, [switch]$Prompt)
    $choices = @($Candidates | Where-Object { !$ExactRoot -or $_.Root -ieq $ExactRoot })
    if ($choices.Count -eq 0) { return $null }
    if ($choices.Count -eq 1) { return $choices[0] }
    if (!$Prompt) { throw 'More than one new UNO window appeared. Close extras and reopen Start UNO VR.' }
    Write-Host ''
    Write-Host 'Choose the UNO window to use:'
    for ($i=0; $i -lt $choices.Count; $i++) {
        Write-Host ('  {0}. {1} (PID {2})' -f ($i+1),$choices[$i].Root,$choices[$i].Id)
    }
    $choice=0
    if (![int]::TryParse((Read-Host 'Window number, or Enter to cancel'),[ref]$choice) -or
        $choice -lt 1 -or $choice -gt $choices.Count) { return $null }
    return $choices[$choice-1]
}

if ($Automatic) {
    # A normal desktop/launcher start must opt in explicitly. This path never
    # opens any picker or starts the game on its own.
    if ($env:UNO_VR_ENABLED -notmatch '^(1|on|true)$') { exit 0 }
    if (!$PreparedRoot) { throw 'Automatic VR launch requires the exact prepared UNO folder.' }
    if ($Mode -eq 'Choose') {
        $Mode = switch ($env:UNO_VR_INPUT_MODE) {
            'hands' { 'Hands' }
            'gaze' { 'Gaze' }
            default { 'Controller' }
        }
    }
    if (!$PSBoundParameters.ContainsKey('GazeDwellMs')) {
        $fromSettings = 0
        if ([int]::TryParse($env:UNO_VR_GAZE_DWELL_MS,[ref]$fromSettings) -and
            $fromSettings -ge 750 -and $fromSettings -le 5000) { $GazeDwellMs=$fromSettings }
    }
}
if (!$env:LOCALAPPDATA) { throw 'Windows user storage is unavailable.' }
$exe = Join-Path $PSScriptRoot 'vr\UnoVrScreen.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Extract the full UNO Windows ZIP before opening Start UNO VR.' }
if ($CheckRuntime -and $Mode -eq 'Choose') { $Mode='Controller' }
if ($Mode -eq 'Choose') {
    Write-Host ''
    Write-Host 'UNO (2006) in VR'
    Write-Host 'Start and connect your headset through Meta Horizon Link / Air Link or SteamVR first.'
    Write-Host 'Choose how to point and click:'
    Write-Host '  1. Controllers (default)'
    Write-Host '  2. Hands (supported PC runtimes only)'
    Write-Host '  3. Eye gaze (supported PC runtimes only; sustained gaze clicks)'
    Write-Host '  4. Cancel'
    $Mode = switch (Read-Host 'Enter a number') {
        '' { 'Controller' }
        '1' { 'Controller' }
        '2' { 'Hands' }
        '3' { 'Gaze' }
        default { return }
    }
    if (!$Mode) { return }
}
$doctor = @('--doctor')
if ($Mode -eq 'Hands') { $doctor += '--hands' }
if ($Mode -eq 'Gaze') { $doctor += '--gaze' }
& $exe @doctor
if ($LASTEXITCODE -ne 0 -or $CheckRuntime) { exit $LASTEXITCODE }
$chosenRoot = if ($PreparedRoot) { [IO.Path]::GetFullPath($PreparedRoot).TrimEnd('\','/') } else { '' }
if ($chosenRoot -and !(Test-UnoReady $chosenRoot)) { throw 'The selected folder is not a complete UNO installation.' }
$existing = @(Get-UnoWindows)
$target = Confirm-Target -Candidates $existing -ExactRoot $chosenRoot -Prompt:(!$Automatic)
if ($Automatic -and !$target) {
    $deadline=[DateTime]::UtcNow.AddSeconds(45)
    do {
        Start-Sleep -Milliseconds 300
        $target=Confirm-Target -Candidates @(Get-UnoWindows) -ExactRoot $chosenRoot
    } while (!$target -and [DateTime]::UtcNow -lt $deadline)
    if (!$target) { exit 0 }
}
if (!$target) {
    if ($AttachOnly -or $existing.Count -gt 0) {
        Write-Host 'No UNO window selected. Open the intended UNO installation, then run this command again.'
        exit 2
    }
    if (!$chosenRoot) {
        # Normal Windows standalone setup (or update) is still the only source
        # of the prepared executable. The VR helper never builds/copies a game.
        $script = Join-Path $PSScriptRoot 'standalone-build.ps1'
        if (!(Test-Path -LiteralPath $script -PathType Leaf)) { throw 'The matching UNO standalone setup script is missing.' }
        $cmdArgs = '-NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File "' + $script + '"'
    } else {
        $script = Join-Path $PSScriptRoot 'standalone-build.ps1'
        if (!(Test-Path -LiteralPath $script -PathType Leaf)) { throw 'The matching UNO standalone setup script is missing.' }
        $cmdArgs = '-NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File "' + $script + '" -OutputPath "' + $chosenRoot + '"'
    }
    Write-Host 'Opening normal UNO Setup. Finish its prompts in the other window if this is your first launch.'
    $powershell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
    $launcher = Start-Process -FilePath $powershell -ArgumentList $cmdArgs -WorkingDirectory $PSScriptRoot -PassThru
    $launchedAt = $launcher.StartTime.AddSeconds(-1)
    $endsAt = [DateTime]::UtcNow.AddHours(1)
    $local = [IO.Path]::GetFullPath($env:LOCALAPPDATA).TrimEnd('\','/')
    do {
        $newWindows = @(Get-UnoWindows | Where-Object {
            $_.StartTime -ge $launchedAt -and
            ($chosenRoot -or ((Split-Path -Parent $_.Root) -ieq $local -and (Split-Path -Leaf $_.Root) -like 'UNO-Recomp-*'))
        })
        $target = Confirm-Target -Candidates $newWindows -ExactRoot $chosenRoot
        if ($target) { break }
        if ($launcher.HasExited) {
            Write-Host 'UNO Setup closed before a playable game window was ready. Open UNO normally and use Start UNO VR again.'
            exit 2
        }
        Start-Sleep -Milliseconds 300
    } while ([DateTime]::UtcNow -lt $endsAt)
    if (!$target) { throw 'Still waiting on UNO after one hour. Start UNO VR again when the game is ready.' }
}
Write-Host 'UNO VR is starting. Leave the UNO game window visible and focused on the PC.'
$xr = @('--pid',[string]$target.Id)
if ($Mode -eq 'Hands') { $xr += '--hands' }
if ($Mode -eq 'Gaze') { $xr += @('--gaze',[string]$GazeDwellMs) }
& $exe @xr
exit $LASTEXITCODE
