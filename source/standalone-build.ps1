param(
  [string]$OutputPath = (Join-Path $env:LOCALAPPDATA 'UNO-Recomp-v2.0.0'),
  [switch]$RepairOnly
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/tools/uno-build-preflight.ps1"
Assert-UnoSourceInventory (Join-Path "$PSScriptRoot/tools" "host-abi.json")


function Test-UnoKnownInstall([string]$Path) {
  try {
    $root=Get-Item -LiteralPath $Path -ErrorAction Stop
    if (!$root.PSIsContainer -or ($root.Attributes -band [IO.FileAttributes]::ReparsePoint)) {return $false}
    if ((Get-Content -LiteralPath (Join-Path $Path 'install-ready.txt') -Raw -ErrorAction Stop).Trim() -cne 'UNO 2.0 game files prepared (SDK 0.16)') {return $false}
    foreach($part in @('game','update','bin')) {if(!(Test-Path -LiteralPath (Join-Path $Path $part) -PathType Container)){return $false}}
    return $true
  } catch {return $false}
}
function Test-UnoReady([string]$Path) {
  if(!(Test-UnoKnownInstall $Path)){return $false}
  foreach ($name in @('bin/uno_2006_tu5.exe','bin/rexapp.dll','bin/rexapu-sdl3.dll','bin/rexapu.dll','bin/rexbase.dll','bin/rexfilesystem.dll','bin/rexgpu-xenos-d3d12.dll','bin/rexgpu-xenos-null.dll','bin/rexgpu-xenos-vulkan.dll','bin/rexgpu.dll','bin/rexhid-sdl3.dll','bin/rexhid-xinput.dll','bin/rexhid.dll','bin/rexkernel.dll','bin/rexppc.dll','bin/rexui-sdl3.dll','bin/rexui.dll','bin/rexxam.dll','bin/rexxbdm.dll','bin/SDL3.dll','game/default.xex','game/default.xexp','game/Uno.xzp','update/default.xexp','update/Uno.xzp')) {
    try {if((Get-Item -LiteralPath (Join-Path $Path $name) -ErrorAction Stop).Length -le 0){return $false}}catch{return $false}
  }
  $verifier=Join-Path $PSScriptRoot "uno_2006_prepare.exe"
  if(!(Test-Path -LiteralPath $verifier -PathType Leaf)){return $false}
  & $verifier --verify-install --quick "--out=$Path" *> $null
  if($LASTEXITCODE -ne 0){return $false}
  return $true
}
function Test-UnoRepairInputs([string]$Path) {
  try {
    $pins=@{'game/default.xex'='59B20F599AD6ADEEC432DB533F05F752DC92C4C01E2F6D6C6B382DCF962221A7';'game/Uno.xzp'='1F5AF8FF9731B943C75F9AC0D9B204737A039CD97F29127B809332F42091F5AE';'update/default.xexp'='88A18CFC681D0D0C8DE48378F244FE5CF4CABFAD8FE467A6A65D3EAE6032F645';'update/Uno.xzp'='5485B240B1B9128F769217EFF4A166EA0BEAB54365F7010BE71D66071E54DA54'}
    foreach($name in $pins.Keys){if((Get-FileHash -LiteralPath (Join-Path $Path $name) -ErrorAction Stop).Hash -ne $pins[$name]){return $false}}
    return $true
  } catch {return $false}
}
function Test-UnoLegacyReady([string]$Path) {
  foreach ($name in @('install-ready.txt', 'bin/uno_2006.exe', 'bin/rexruntime.dll',
                      'bin/rexgpu-xenos.dll', 'game/default.xex', 'game/default.xexp',
                      'update/Uno.xzp')) {
    if (!(Test-Path -LiteralPath (Join-Path $Path $name) -PathType Leaf)) { return $false }
  }
  return $true
}

function Select-UnoInput([string]$Title, [string]$ExtractedName) {
  $picker = New-Object System.Windows.Forms.OpenFileDialog
  try {
    $picker.Title = $Title
    $picker.InitialDirectory = $PSScriptRoot
    $picker.Filter = 'Xbox 360 files (*.*)|*.*'
    $picker.CheckFileExists = $true
    $picker.Multiselect = $false
    if ($picker.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return $null }
    if ([IO.Path]::GetFileName($picker.FileName) -ieq $ExtractedName) {
      return [IO.Path]::GetDirectoryName($picker.FileName)
    }
    return $picker.FileName
  } finally { $picker.Dispose() }
}

function Add-UnoDesktopShortcut {
  param(
    [Parameter(Mandatory)][string]$Command,
    [Parameter(Mandatory)][string[]]$Names,
    [Parameter(Mandatory)][string]$Description,
    [string]$Bundle = $PSScriptRoot,
    [string]$Desktop = [Environment]::GetFolderPath([Environment+SpecialFolder]::DesktopDirectory)
  )
  try {
    if (!$Desktop -or !(Test-Path -LiteralPath $Desktop -PathType Container)) { return $null }
    $target = Join-Path $Bundle $Command
    if (!(Test-Path -LiteralPath $target -PathType Leaf)) { return $null }
    $shell = New-Object -ComObject WScript.Shell
    foreach ($name in $Names) {
      $link = Join-Path $Desktop ($name + '.lnk')
      $exists = Test-Path -LiteralPath $link
      if ($exists -and !(Test-Path -LiteralPath $link -PathType Leaf)) { continue }
      $shortcut = $shell.CreateShortcut($link)
      if ($exists) {
        if ($shortcut.TargetPath -ieq $target -and !$shortcut.Arguments) { return $name }
        # Refresh an older shortcut only if it belongs to this same project.
        if ($shortcut.Arguments -or [IO.Path]::GetFileName($shortcut.TargetPath) -ine $Command) { continue }
        $oldFolder = Split-Path -Parent $shortcut.TargetPath
        if (!$oldFolder -or $oldFolder -like '\\*') { continue }
        try {
          $oldManifest = Join-Path $oldFolder 'recomplauncher.json'
          if (!(Test-Path -LiteralPath $oldManifest -PathType Leaf)) { continue }
          $repo = (Get-Content -LiteralPath $oldManifest -Raw -Encoding UTF8 | ConvertFrom-Json).repo
          if ($repo -ine 'BlashtedPC/Uno-2006-Xbox-360-Recompilation') { continue }
        } catch { continue }
      }
      $shortcut.TargetPath = $target
      $shortcut.WorkingDirectory = $Bundle
      $shortcut.Description = $Description
      $shortcut.Save()
      return $name
    }
  } catch {
    Write-Warning "Could not add the $($Names[0]) desktop shortcut. Open $Command from the extracted folder instead."
  }
  return $null
}

try {
  $exe = Join-Path $PSScriptRoot 'uno_2006_prepare.exe'
  $out = [IO.Path]::GetFullPath($OutputPath)
  if (!(Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw 'Extract the entire UNO Windows ZIP first, then double-click Start UNO.cmd in the extracted folder.'
  }

  $justBuilt = $false
  $needsSetup = !(Test-UnoReady $out)
  if ($RepairOnly -and !$needsSetup) {
    & $exe --verify-install "--out=$out" | Out-Host
    $needsSetup = $LASTEXITCODE -ne 0
  }
  if ($needsSetup) {
    $repair=@()
    $previous = $null
    if (Test-Path -LiteralPath $out) {
      if(Test-UnoKnownInstall $out) {
        $repair=@('--repair-existing')
        Write-Host 'Repairing UNO. The previous install will be retained until the fresh build succeeds. Your player data stays in place.'
        if(Test-UnoRepairInputs $out){$previous=$out}
      } else {
        $alternate = Join-Path (Split-Path -Parent $out) ('UNO-Recomp-v2.0.0-' + [guid]::NewGuid().ToString('N'))
        throw "This folder exists but is not a recognized UNO 2.0 install: $out. No files were changed. Run standalone-build.ps1 -OutputPath '$alternate'."
      }
    }
    if (!$previous -and $out -ieq (Join-Path $env:LOCALAPPDATA 'UNO-Recomp-v2.0.0')) {
      foreach ($prior in @('UNO-Recomp-v1.6.3', 'UNO-Recomp-v1.6.2-r2', 'UNO-Recomp-v1.6.2', 'UNO-Recomp-v1.6.1', 'UNO-Recomp-v1.6.0')) {
        $candidate = Join-Path $env:LOCALAPPDATA $prior
        if (Test-UnoLegacyReady $candidate) {
          $previous = $candidate
          break
        }
      }
    }
    if ($previous) {
      $game = Join-Path $previous 'game'
      $tu5 = Join-Path $previous 'update'
    } else {
      Add-Type -AssemblyName System.Windows.Forms
      $game = Select-UnoInput 'Select your Xbox 360 UNO game package (or extracted default.xex)' 'default.xex'
      if (!$game) { exit 0 }
      $tu5 = Select-UnoInput 'Select your UNO Title Update 5 package (or extracted default.xexp)' 'default.xexp'
      if (!$tu5) { exit 0 }
  
    }
    Write-Host 'Building your copy of UNO. This may take a few minutes to complete. If build tools are missing, setup will ask before installing them.'
    & $exe "--game=$game" "--content=$tu5" "--out=$out" @repair |
      Where-Object { $_ -notlike 'UNO prepared at:*' } | Out-Host
    $result = $LASTEXITCODE
    if ($result -ne 0) { exit $result }
    if (!(Test-UnoReady $out)) { throw 'Setup ended without producing a ready UNO installation.' }
    $justBuilt = $true
  }

  if ($RepairOnly) {
    & $exe --verify-install "--out=$out" | Out-Host
    exit $LASTEXITCODE
  }

  # A normal desktop shortcut uses the default install. Advanced custom
  # output paths can still be launched by passing -OutputPath to this script.
  $playShortcut = $null
  $settingsShortcut = $null
  if ($out -ieq (Join-Path $env:LOCALAPPDATA 'UNO-Recomp-v2.0.0')) {
    $playShortcut = Add-UnoDesktopShortcut -Command 'Start UNO.cmd' -Names @('UNO (2006)', 'UNO (2006) - Standalone') -Description 'Play UNO (2006) with standalone updates'
    $settingsShortcut = Add-UnoDesktopShortcut -Command 'UNO Settings.cmd' -Names @('UNO Settings', 'UNO Settings - Standalone') -Description 'Change UNO (2006) standalone game settings'
  }
  if ($justBuilt) {
    $next = if ($playShortcut) {
      "Use the $playShortcut desktop shortcut or Start UNO.cmd to play again."
    } else {
      'Use Start UNO.cmd to play again.'
    }
    $next += if ($settingsShortcut) {
      " To change game options, close UNO and use the $settingsShortcut desktop shortcut."
    } else {
      ' To change game options, close UNO and open UNO Settings.cmd in this same folder.'
    }
    [void][System.Windows.Forms.MessageBox]::Show(
      "UNO is ready. Click OK to play.`r`n`r`n$next", 'UNO setup complete',
      [System.Windows.Forms.MessageBoxButtons]::OK, [System.Windows.Forms.MessageBoxIcon]::Information)
  }

  # Start the game without keeping this command window open behind it.
  Start-Process -FilePath $exe -ArgumentList '--play', ('"--out=' + $out + '"') -WorkingDirectory $PSScriptRoot -WindowStyle Hidden
  exit 0
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
}


