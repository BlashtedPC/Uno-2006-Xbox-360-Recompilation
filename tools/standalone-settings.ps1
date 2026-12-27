param(
  [switch]$FunctionsOnly,
  [string]$GuideConfigPath,
  [ValidateSet('Standalone','Launcher')][string]$GuideMode
)
$ErrorActionPreference = 'Stop'
$script:UnoManifest = Join-Path (Split-Path -Parent $PSScriptRoot) 'recomplauncher.json'
$script:Utf8 = New-Object Text.UTF8Encoding($false, $true)
$script:Invariant = [Globalization.CultureInfo]::InvariantCulture
$script:Pair = '^\s*(?<key>[A-Za-z0-9_-]+)\s*=\s*(?<value>"(?:[^"\\]|\\.)*"|''[^'']*''|[^#\s]+)(?<tail>\s*(?:#.*)?)$'

function Convert-UnoDefaults($Setting) {
  $map = @{}
  foreach ($p in $Setting.defaults.PSObject.Properties) {
    $value = [string]$p.Value
    if ($Setting.bindings) { $value = ConvertTo-Json -InputObject $value -Compress }
    $map[$p.Name] = $value
  }
  $map
}

function Get-UnoDefinitions {
  $manifest = Get-Content -LiteralPath $script:UnoManifest -Raw -Encoding UTF8 | ConvertFrom-Json
  $settings = @($manifest.settings)
  if (!$settings.Count -or !$settings[0]) { throw 'The UNO settings list is missing. Extract the entire Windows ZIP and try again.' }
  foreach ($s in $settings) {
    if (!$s.choices -and !$s.slider -and !$s.bindings) { throw "Unsupported settings control: $($s.id)" }
  }
  $settings
}

function Get-UnoProfilePath {
  Join-Path $env:LOCALAPPDATA 'UNO-Recomp-Settings\uno_2006-v2.toml'
}

function Get-UnoEditorTarget([string]$ConfigPath, [string]$Mode) {
  $defaultPath = if ($Mode -ne 'Launcher') { [IO.Path]::GetFullPath((Get-UnoProfilePath)) }
  if ([string]::IsNullOrEmpty($ConfigPath) -and [string]::IsNullOrEmpty($Mode)) {
    return [pscustomobject]@{ Path=$defaultPath; Mode='Standalone'; Legacy=$true; FromGuide=$false }
  }
  if (!$ConfigPath -or $Mode -notin @('Standalone','Launcher')) {
    throw 'GuideConfigPath and GuideMode must be supplied together.'
  }
  $candidate = $ConfigPath.Replace('/','\')
  # Disallow drive-relative, root-relative and device spellings. Accept ordinary
  # UNC paths so a configured Windows folder can live on a network drive.
  if ($candidate -notmatch '^(?:[A-Za-z]:\\|\\\\[^\\?.][^\\]*\\[^\\]+\\)' -or $candidate -match '(?:^|\\)\.\.?(?:\\|$)') {
    throw 'UNO Settings requires an absolute, canonical configuration path.'
  }
  $canonical = [IO.Path]::GetFullPath($candidate)
  if ($canonical -ine $candidate -or [IO.Path]::GetFileName($canonical) -ine 'uno_2006-v2.toml') {
    throw 'UNO Settings requires the canonical uno_2006-v2.toml path.'
  }
  [pscustomobject]@{ Path=$canonical; Mode=$Mode; Legacy=($Mode -eq 'Standalone' -and $canonical -ieq $defaultPath); FromGuide=$true }
}

function Get-UnoEditorInitialProfile($Target) {
  $expected = if ([IO.File]::Exists($Target.Path)) { [IO.File]::ReadAllText($Target.Path, $script:Utf8) } else { '' }
  $original = [string]$expected
  if ($Target.Legacy -and ![IO.File]::Exists($Target.Path)) {
    $oldPath=Join-Path $env:LOCALAPPDATA 'UNO-Recomp-Settings/uno_2006.toml'
    if(![IO.File]::Exists($oldPath)){$legacy=Get-UnoLegacyProfile;if($legacy){$oldPath=$legacy.FullName}}
    if([IO.File]::Exists($oldPath)){
      $known=@{};foreach($setting in @(Get-UnoDefinitions)){foreach($key in $setting.defaults.PSObject.Properties.Name){$known[$key]=$true}}
      $mapped=@{};foreach($line in ([IO.File]::ReadAllLines($oldPath,$script:Utf8))){
        if($line -match '^\s*\['){break};if($line -notmatch $script:Pair){continue}
        $oldKey=$Matches.key;$val=$Matches.value;$newKey=switch -Regex ($oldKey){
         '^bind_guide$'{'uno/guide_key';break};'^uno_hdr$'{'gpu.d3d12/hdr';break};'^uno_hdr_paper_white$'{'gpu.d3d12/hdr_brightness';break};'^uno_hdr_black_millinits$'{'gpu.d3d12/hdr_black_millinits';break};'^uno_color_vision$'{'gpu.d3d12/color_vision';break};'^uno_high_contrast$'{'gpu.d3d12/high_contrast';break};'^uno_mono_audio$'{'apu.sdl/mono';break};'^uno_'{'uno/'+$oldKey.Substring(4);break};'^keybind_|^mnk_mode$|^guide_button$'{'hid/'+$oldKey;break};'^swap_post_effect$'{'gpu.xenos/swap_post_effect';break};'^vsync$'{'gpu/vsync';break};'^fullscreen$'{'ui/fullscreen';break};default{''}}
        if($newKey -and $known.ContainsKey($newKey)){$mapped[$newKey]=$val}
      }
      if($mapped.Count){$original=Merge-UnoProfile '' $mapped}
    }
  }
  [pscustomobject]@{ Expected=[string]$expected; Original=$original }
}

function Get-UnoEditorFolders($Target) {
  if ($Target -and $Target.Mode -eq 'Launcher') {
    $parent = Split-Path -Parent $Target.Path
    return [pscustomobject]@{ Saves=(Join-Path $parent 'userdata'); Logs=(Join-Path $parent 'logs');
      DLC=(Join-Path $parent 'DLC/Mods'); Avatars=(Join-Path $parent 'Avatars'); Music=(Join-Path $parent 'Music'); Ready=$true }
  }
  if ($Target -and $Target.FromGuide) {
    return Get-UnoLaunchFolders -EditorConfigPath $Target.Path -LauncherData ''
  }
  Get-UnoLaunchFolders
}

function Get-UnoLegacyProfile {
  $folders = @(Get-ChildItem -LiteralPath $env:LOCALAPPDATA -Directory -Filter 'UNO-Recomp-v1.*' -ErrorAction SilentlyContinue)
  $candidates = foreach ($folder in $folders) {
    if ($folder.Name -notmatch '^UNO-Recomp-v1\.\d+\.\d+(?:-r\d+)?$') { continue }
    $roots = @($folder.FullName)
    $updates = Join-Path $folder.FullName '.standalone-updates'
    if ([IO.Directory]::Exists($updates)) {
      $roots += @(Get-ChildItem -LiteralPath $updates -Directory | Where-Object {
        [IO.File]::Exists((Join-Path $_.FullName 'update-ready.txt'))
      } | ForEach-Object { Join-Path $_.FullName 'prepared' })
    }
    foreach ($root in $roots) {
      if (![IO.File]::Exists((Join-Path $root 'install-ready.txt'))) { continue }
      foreach ($name in @('uno_2006.toml', 'uno_2006_tu5.toml')) {
        $file = Join-Path $root "bin\$name"
        if ([IO.File]::Exists($file)) { Get-Item -LiteralPath $file; break }
      }
    }
  }
  $candidates | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
}

function Test-UnoPrepared([string]$Path) {
  foreach ($name in @('install-ready.txt','bin/uno_2006_tu5.exe','bin/rexkernel.dll','bin/rexgpu-xenos-d3d12.dll',
                     'game/default.xex','game/default.xexp','update/Uno.xzp')) {
    if (![IO.File]::Exists((Join-Path $Path $name))) { return $false }
  }
  $true
}

function Get-UnoInstallTarget([string]$Base) {
  if (!(Test-UnoPrepared $Base)) { return $null }
  $best = [version]'0.0.0'
  if ((Split-Path $Base -Leaf) -match '^UNO-Recomp-v(?<v>\d+\.\d+\.\d+)(?:-(?:r\d+|[a-f0-9]+))?$') { $best = [version]$Matches.v }
  $selected = $Base
  foreach ($entry in @(Get-ChildItem -LiteralPath (Join-Path $Base '.standalone-updates') -Directory -ErrorAction SilentlyContinue)) {
    if ($entry.Name -cnotmatch '^v(?<v>(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5}))$') { continue }
    $version = [version]$Matches.v
    $prepared = Join-Path $entry.FullName 'prepared'
    if ($version -le $best -or ![IO.File]::Exists((Join-Path $entry.FullName 'update-ready.txt')) -or
        ![IO.File]::Exists((Join-Path $entry.FullName 'tools/uno_2006_prepare.exe')) -or !(Test-UnoPrepared $prepared)) { continue }
    $best = $version
    $selected = $prepared
  }
  $selected
}

function Convert-UnoFolderPath([string]$Value, [string]$Working) {
  if ([IO.Path]::IsPathRooted($Value)) { return [IO.Path]::GetFullPath($Value) }
  [IO.Path]::GetFullPath((Join-Path $Working $Value))
}

function Get-UnoFolderLogFile([string]$Config) {
  if (![IO.File]::Exists($Config)) {
    $Config = Join-Path (Split-Path $Config -Parent) 'uno_2006_tu5.toml'
    if (![IO.File]::Exists($Config)) { return $null }
  }
  $values = Read-UnoProfile ([IO.File]::ReadAllText($Config, $script:Utf8)) @{ log_file = '' }
  $value = [string]$values['log_file']
  if (!$value) { return $null }
  if ($value.StartsWith('"')) { return [string](ConvertFrom-Json -InputObject $value) }
  if ($value.StartsWith("'")) { return $value.Substring(1, $value.Length - 2) }
  $value
}

function Get-UnoLaunchFolders {
  param(
    [string]$LocalAppData = $env:LOCALAPPDATA,
    [string]$Documents = [Environment]::GetFolderPath([Environment+SpecialFolder]::MyDocuments),
    [string]$PreparedRoot,
    [string]$UserOverride = $env:REX_USER_DATA_ROOT,
    [string]$CacheOverride = $env:REX_CACHE_ROOT,
    [string]$LogOverride = $env:REX_LOG_FILE,
    [string]$EditorConfigPath,
    [string]$LauncherData = $env:RECOMPLAUNCHER_DATA
  )
  if (!$PreparedRoot) {
    $build = Join-Path (Split-Path -Parent $PSScriptRoot) 'standalone-build.ps1'
    $text = [IO.File]::ReadAllText($build)
    if ($text -notmatch '\$OutputPath\s*=\s*\(Join-Path\s+\$env:LOCALAPPDATA\s+''(?<name>UNO-Recomp-v\d+\.\d+\.\d+(?:-r\d+)?)''') {
      throw 'Cannot identify the default standalone install for this copy of UNO Settings.'
    }
    $PreparedRoot = Join-Path $LocalAppData $Matches.name
  }
  $selected = Get-UnoInstallTarget $PreparedRoot
  $bin = Join-Path $(if ($selected) { $selected } else { $PreparedRoot }) 'bin'
  $profile = if ($EditorConfigPath) { $EditorConfigPath } else { Join-Path $LocalAppData 'UNO-Recomp-Settings/uno_2006-v2.toml' }
  $adjacent = Join-Path $bin 'recompdata'
  $dataRoot = $null
  if ($LauncherData) { $dataRoot = Convert-UnoFolderPath $LauncherData $bin }
  elseif ([IO.File]::Exists((Join-Path $adjacent 'uno/install-ready.txt')) -or
          [IO.File]::Exists((Join-Path $adjacent 'uno-tu5/tu5-installed.txt'))) { $dataRoot = $adjacent }
  if ($dataRoot) {
    $saves = Join-Path $dataRoot 'userdata'
    $cache = Join-Path $dataRoot 'cache-v2'
    $config = Join-Path $dataRoot 'uno_2006-v2.toml'
  } else {
    if (!$UserOverride -and !$Documents) { throw 'Windows could not resolve your Documents folder.' }
    $saves = if ($UserOverride) { Convert-UnoFolderPath $UserOverride $bin } else { Join-Path $Documents 'uno_2006' }
    if (!$UserOverride -and !(Test-Path -LiteralPath $saves)) {
      $legacy = Join-Path $Documents 'uno_2006_tu5'
      if ([IO.Directory]::Exists($legacy)) { $saves = $legacy }
    }
    $cache = if ($CacheOverride) { Convert-UnoFolderPath $CacheOverride $bin } else { Join-Path $saves 'cache-v2' }
    $config = if ([IO.File]::Exists($profile)) { $profile } else { Join-Path $bin 'uno_2006-v2.toml' }
    $dataRoot = $saves
  }
  $logFile = if ($LogOverride) { $LogOverride } else { Get-UnoFolderLogFile $config }
  $logs = if ($logFile) { Split-Path (Convert-UnoFolderPath $logFile $bin) -Parent } else { Join-Path $dataRoot 'logs' }
  [pscustomobject]@{
    Saves = $saves; Logs = $logs; DLC = Join-Path $dataRoot 'DLC/Mods'; Avatars = Join-Path $dataRoot 'Avatars'; Music = Join-Path $dataRoot 'Music'
    Cache = $cache; Config = $config; Prepared = $selected; Ready = [bool]$selected
  }
}

function Add-UnoFoldersTab($Tabs, $Target) {
  $page = New-Object Windows.Forms.TabPage
  $page.Text = 'Folders'
  $Tabs.TabPages.Add($page)
  $null = Add-UnoLabel $page 'Open the folders this copy of UNO uses. Nothing is moved or changed.' 14 12 690 35
  try { $paths = Get-UnoEditorFolders $Target }
  catch {
    $null = Add-UnoLabel $page $_.Exception.Message 14 52 690 58
    return
  }
  if (!$paths.Ready) {
    $null = Add-UnoLabel $page 'Start UNO once to prepare this copy and let it create any missing folders.' 14 48 690 28
  }
  $y = 87
  foreach ($name in @('Saves','Logs','DLC','Avatars','Music')) {
    $button = New-UnoButton $(if($name -eq 'DLC'){'Open DLC/Mods Folder'}else{"Open $name Folder"}) 147
    $button.Location = New-Object Drawing.Point(14, $y)
    $button.Tag = [string]$paths.$name
    $button.add_Click({
      param($sender, $eventArgs)
      $target = [string]$sender.Tag
      try {
        if ($sender.Text -eq 'Open Avatars Folder' -and [IO.Path]::IsPathRooted($target)) {
          [void][IO.Directory]::CreateDirectory($target)
        }
        if (![IO.Directory]::Exists($target)) {
          [void][Windows.Forms.MessageBox]::Show(('UNO has not created this folder yet.' + [Environment]::NewLine + $target),
            'UNO Settings', 'OK', 'Information')
          return
        }
        Invoke-Item -LiteralPath $target -ErrorAction Stop
      } catch {
        [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Could not open UNO folder', 'OK', 'Warning')
      }
    })
    $page.Controls.Add($button)
    $display = New-Object Windows.Forms.TextBox
    $display.ReadOnly = $true
    $display.Text = [string]$button.Tag
    $display.AccessibleName = "$name folder path"
    $display.SetBounds(172, ($y + 4), 530, 25)
    $page.Controls.Add($display)
    $y += 53
  }
}

function Read-UnoProfile([string]$Text,[hashtable]$Known) {
  $values=@{};$scope='';$seen=@{}
  foreach($line in ($Text -split '\r?\n')) {
    if($line -match '^\s*(#|$)'){continue}
    if($line -match '"""|'''''''){throw 'Multiline TOML requires editing in-game; no changes were made.'}
    if($line -match '^\s*\[(?<scope>[A-Za-z0-9_.-]+)\]\s*(?:#.*)?$') {
      $scope=$Matches.scope;if($seen.ContainsKey($scope)){throw "Duplicate TOML section $scope."};$seen[$scope]=$true;continue
    }
    if($line -match '^\s*\['){$scope='@unknown';continue}
    if($line -match $script:Pair){
      $key=if($scope){"$scope/$($Matches.key)"}else{$Matches.key}
      if($Known.ContainsKey($key)){
          if($values.ContainsKey($key)){throw "Duplicate setting $key."}
          $value=$Matches.value
          if($value -notmatch '^(true|false|[+-]?[0-9]+(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?)$' -and !$value.StartsWith('"') -and !$value.StartsWith("'")){throw "Unsupported TOML value for $key."}
          $values[$key]=$value
        }
    }
  }
  $values
}
function Merge-UnoProfile([string]$Text,[hashtable]$Changes) {
  $null=Read-UnoProfile $Text $Changes
  $todo=@{}+$Changes;$lines=New-Object 'System.Collections.Generic.List[string]';$seen=@{};$scope=''
  foreach($key in $Changes.Keys){if($key -cnotmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_-]+$'){throw "Invalid scoped setting $key."}}
  $flush={param($s) if(!$s -or $s -eq '@unknown'){return};foreach($key in @($todo.Keys|Sort-Object)){if($key.StartsWith("$s/")){ $lines.Add("$($key.Substring($s.Length+1)) = $($todo[$key])");$todo.Remove($key)}}}
  foreach($line in ($Text -split '\r?\n')) {
    if($line -match '^\s*\['){& $flush $scope;if($line -match '^\s*\[(?<scope>[A-Za-z0-9_.-]+)\]\s*(?:#.*)?$'){$scope=$Matches.scope;$seen[$scope]=$true}else{$scope='@unknown'};$lines.Add($line);continue}
    if($scope -and $scope -ne '@unknown' -and $line -match $script:Pair){
      $key="$scope/$($Matches.key)";if($todo.ContainsKey($key)){$lines.Add("$($Matches.key) = $($todo[$key])$($Matches.tail)");$todo.Remove($key);continue}
    }
    $lines.Add($line)
  }
  & $flush $scope
  foreach($section in @($todo.Keys|ForEach-Object{($_ -split '/',2)[0]}|Sort-Object -Unique)){
    if($seen.ContainsKey($section)){throw "Cannot safely insert into $section."}
    $lines.Add('');$lines.Add("[$section]");& $flush $section
  }
  if($todo.Count){throw 'Could not safely merge settings.'}
  ($lines -join [Environment]::NewLine).TrimEnd([char[]]@(13,10))+[Environment]::NewLine
}
function Save-UnoProfile([string]$Path, [string]$Expected, [string]$Text) {
  $dir = Split-Path -Parent $Path
  [IO.Directory]::CreateDirectory($dir) | Out-Null
  $lockPath = Join-Path $dir 'settings-v2.lock'
  $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
  $temp = Join-Path $dir ([guid]::NewGuid().ToString('N') + '.tmp')
  try {
    $now = if ([IO.File]::Exists($Path)) { [IO.File]::ReadAllText($Path, $script:Utf8) } else { '' }
    if ($now -cne $Expected) { throw 'Settings changed while this window was open. Reopen UNO Settings before saving.' }
    [IO.File]::WriteAllText($temp, $Text, $script:Utf8)
    if ([IO.File]::Exists($Path)) { [IO.File]::Replace($temp, $Path, "$Path.bak") }
    else { [IO.File]::Move($temp, $Path) }
  } finally {
    $lock.Dispose()
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
  }
}

function ConvertFrom-UnoBinding([string]$Literal) {
  if ($Literal.Length -lt 2) { return '' }
  if ($Literal.StartsWith("'")) { return $Literal.Substring(1, $Literal.Length - 2) }
  # Key names don't contain escapes. Reject a value we cannot safely show.
  if ($Literal -notmatch '^"(?<binding>[A-Za-z0-9+, _-]*)"$') {
    throw 'The existing keyboard binding cannot be read. No settings were changed.'
  }
  $Matches.binding
}

function Get-UnoKeyNames {
  'Space','Return','Tab','Escape','Backspace','Left','Right','Up','Down','Shift','Control','Alt',
  'Delete','Insert','Home','End','PageUp','PageDown','PrintScreen','Pause','CapsLock','NumLock','ScrollLock',
  'LMB','RMB','MMB','Backtick','Minus','Plus','Comma','Period','Semicolon','Slash','Backslash','LBracket','RBracket','Quote',
  'NumpadEnter','NumpadPlus','NumpadMinus','NumpadStar','NumpadSlash'
  65..90 | ForEach-Object { [string][char]$_ }
  0..9 | ForEach-Object { [string]$_; "Numpad$_" }
  1..24 | ForEach-Object { "F$_" }
}

function Convert-UnoKeyPress($Event, $Aliases, [bool]$SingleKey = $false) {
  $key = [string]$Event.KeyCode
  $names = @{
    Enter='Return'; Back='Backspace'; Prior='PageUp'; Next='PageDown'; Snapshot='PrintScreen'; Capital='CapsLock'
    Scroll='ScrollLock'; ShiftKey='Shift'; ControlKey='Control'; Menu='Alt'; Add='NumpadPlus'
    Subtract='NumpadMinus'; Multiply='NumpadStar'; Divide='NumpadSlash'; Oemtilde='Backtick'
    Oem3='Backtick'; OemMinus='Minus'; Oemplus='Plus'; Oemcomma='Comma'; OemPeriod='Period'
    OemSemicolon='Semicolon'; Oem1='Semicolon'; OemQuestion='Slash'; Oem2='Slash'
    OemPipe='Backslash'; Oem5='Backslash'; OemOpenBrackets='LBracket'; Oem4='LBracket'
    OemCloseBrackets='RBracket'; Oem6='RBracket'; OemQuotes='Quote'; Oem7='Quote'
  }
  if ($names.ContainsKey($key)) { $key = $names[$key] }
  elseif ($key -match '^D([0-9])$') { $key = $Matches[1] }
  elseif ($key -match '^NumPad([0-9])$') { $key = "Numpad$($Matches[1])" }
  if ((Get-UnoKeyNames) -cnotcontains $key) { return }
  if ($SingleKey) { return $key }
  if ($key -eq 'Control' -and $Aliases -and $Aliases.PSObject.Properties['Ctrl']) {
    return [string]$Aliases.Ctrl
  }
  $prefix = ''
  if ($Event.Control -and $key -ne 'Control') { $prefix += 'Ctrl+' }
  if ($Event.Shift -and $key -ne 'Shift') { $prefix += 'Shift+' }
  if ($Event.Alt -and $key -ne 'Alt') { $prefix += 'Alt+' }
  $prefix + $key
}

function Get-UnoChoiceIndex($Setting, [hashtable]$Values) {
  for ($i = 0; $i -lt $Setting.choices.Count; $i++) {
    $match = $true
    foreach ($p in $Setting.choices[$i].set.PSObject.Properties) {
      if ($Values[$p.Name] -cne [string]$p.Value) { $match = $false; break }
    }
    if ($match) { return $i }
  }
  -1
}

function Set-UnoBindPicker($Picker, [string]$Key) {
  if (!$Key) { $Picker.SelectedIndex = 0; return }
  if (!$Picker.Items.Contains($Key)) { [void]$Picker.Items.Add($Key) }
  $Picker.SelectedItem = $Key
}

function Add-UnoLabel($Parent, [string]$Title, [int]$X, [int]$Y, [int]$Width, [int]$Height) {
  $label = New-Object Windows.Forms.Label
  $label.Text = $Title
  $label.SetBounds($X, $Y, $Width, $Height)
  $Parent.Controls.Add($label)
  $label
}

function New-UnoButton([string]$Title, [int]$Width) {
  $b = New-Object Windows.Forms.Button
  $b.Text = $Title
  $b.Size = New-Object Drawing.Size($Width, 32)
  $b
}

function New-UnoCombo([string]$Title, $Parent, [int]$X, [int]$Y, [int]$Width) {
  $box = New-Object Windows.Forms.ComboBox
  $box.DropDownStyle = 'DropDownList'
  $box.AccessibleName = $Title
  $box.SetBounds($X, $Y, $Width, 26)
  $Parent.Controls.Add($box)
  $box
}

function New-UnoRow($TabList, [int]$Height) {
  $row = New-Object Windows.Forms.Panel
  $row.Size = New-Object Drawing.Size(650, $Height)
  $TabList.Controls.Add($row)
  $row
}

function Set-UnoPanelValues([hashtable]$Values) {
  foreach ($row in $script:UnoRows) {
    if ($row.Kind -eq 'Choice') {
      $row.Control.SelectedIndex = Get-UnoChoiceIndex $row.Setting $Values
    } elseif ($row.Kind -eq 'Slider') {
      $row.Control.Value = [Math]::Min($row.Control.Maximum, [Math]::Max($row.Control.Minimum, [decimal]::Parse($Values[$row.Key], $script:Invariant)))
    } else {
      $items = @((ConvertFrom-UnoBinding $Values[$row.Key]) -split [regex]::Escape($row.Setting.bindings.separator))
      for ($j = 0; $j -lt $row.Pickers.Count; $j++) {
        Set-UnoBindPicker $row.Pickers[$j] $(if ($j -lt $items.Count) { $items[$j].Trim() })
      }
    }
  }
  Update-UnoVisibility
}

function Get-UnoPanelEdits {
  $changes = @{}
  foreach ($row in $script:UnoRows) {
    if ($row.Kind -eq 'Choice') {
      if ($row.Control.SelectedIndex -ge 0) {
        foreach ($p in $row.Setting.choices[$row.Control.SelectedIndex].set.PSObject.Properties) {
          $changes[$p.Name] = [string]$p.Value
        }
      }
    } elseif ($row.Kind -eq 'Slider') {
      $changes[$row.Key] = $row.Control.Value.ToString($script:Invariant)
    } else {
      $keys = @($row.Pickers | Where-Object { $_.SelectedIndex -gt 0 } | ForEach-Object { [string]$_.SelectedItem } | Select-Object -Unique)
      $changes[$row.Key] = ConvertTo-Json -InputObject ($keys -join $row.Setting.bindings.separator) -Compress
    }
  }
  $changes
}

function Update-UnoVisibility {
  foreach ($row in $script:UnoRows) {
    if (!$row.Setting.when) { continue }
    $enabled = $true
    foreach ($condition in $row.Setting.when.PSObject.Properties) {
      $actual = $script:UnoStart[$condition.Name]
      foreach ($choice in $script:UnoRows) {
        if ($choice.Kind -ne 'Choice' -or $choice.Control.SelectedIndex -lt 0) { continue }
        $p = $choice.Setting.choices[$choice.Control.SelectedIndex].set.PSObject.Properties[$condition.Name]
        if ($p) { $actual = [string]$p.Value; break }
      }
      if ($actual -cne [string]$condition.Value) { $enabled = $false; break }
    }
    $row.Panel.Enabled = $enabled
  }
}

function Convert-UnoComparable([string]$Value) {
  if ($Value.StartsWith('"')) {
    try { return 's:' + [string](ConvertFrom-Json -InputObject $Value) } catch { return 'r:' + $Value }
  }
  if ($Value.StartsWith("'") -and $Value.EndsWith("'") -and $Value.Length -ge 2) { return 's:' + $Value.Substring(1, $Value.Length - 2) }
  $number = 0.0
  if ([double]::TryParse($Value, [Globalization.NumberStyles]::Float, $script:Invariant, [ref]$number)) {
    return 'n:' + $number.ToString('R', $script:Invariant)
  }
  'r:' + $Value
}

function Get-UnoRestartChanges($Settings, [hashtable]$Start, [hashtable]$Changes) {
  foreach ($setting in $Settings) {
    if ([string]$setting.label -cnotmatch ' \(restart required\)$') { continue }
    $label = [string]$setting.label -creplace ' \(restart required\)$',''
    if ($setting.bindings) {
      foreach ($action in $setting.bindings.actions) {
        if ($Changes.ContainsKey($action.key) -and
            (Convert-UnoComparable $Changes[$action.key]) -cne (Convert-UnoComparable $Start[$action.key])) {
          "$label - $($action.label)"
        }
      }
    } else {
      $keys = if ($setting.slider) { @($setting.slider.key) } else {
        @($setting.choices | ForEach-Object { $_.set.PSObject.Properties.Name } | Sort-Object -Unique)
      }
      foreach ($key in $keys) {
        if ($Changes.ContainsKey($key) -and
            (Convert-UnoComparable $Changes[$key]) -cne (Convert-UnoComparable $Start[$key])) {
          $label
          break
        }
      }
    }
  }
}

function New-UnoSettingsWindow($Settings, $Target = $null) {
  [Windows.Forms.Application]::EnableVisualStyles()
  $window = New-Object Windows.Forms.Form
  $window.Text = 'UNO (2006) Settings'
  $window.StartPosition = 'CenterScreen'
  $window.AutoScaleMode = 'Font'
  $window.Font = New-Object Drawing.Font('Segoe UI', 9)
  $window.Size = New-Object Drawing.Size(770, 650)
  $window.MinimumSize = New-Object Drawing.Size(754, 500)
  $window.MaximizeBox = $false
  $banner = New-Object Windows.Forms.Label
  $banner.Text = 'Save while playing. Settings marked restart required take effect the next time you start UNO.'
  $banner.Padding = New-Object Windows.Forms.Padding(12, 12, 12, 0)
  $banner.Dock = 'Top'
  $banner.Height = 42
  $footer = New-Object Windows.Forms.FlowLayoutPanel
  $footer.Dock = 'Bottom'
  $footer.Height = 53
  $footer.Padding = New-Object Windows.Forms.Padding(8, 8, 8, 0)
  $footer.FlowDirection = 'RightToLeft'
  $save = New-UnoButton 'Save Settings' 120
  $cancel = New-UnoButton 'Cancel' 85
  $reset = New-UnoButton 'Restore Defaults' 130
  $cancel.DialogResult = 'Cancel'
  $window.CancelButton = $cancel
  $footer.Controls.AddRange(@($save, $cancel, $reset))
  $tabs = New-Object Windows.Forms.TabControl
  $tabs.Dock = 'Fill'
  $window.Controls.AddRange(@($tabs, $footer, $banner))
  $pages = @{}
  $script:UnoRows = New-Object 'System.Collections.Generic.List[object]'
  foreach ($s in $Settings) {
    if (!$pages.ContainsKey($s.group)) {
      $page = New-Object Windows.Forms.TabPage
      $page.Text = $s.group
      $flow = New-Object Windows.Forms.FlowLayoutPanel
      $flow.Dock = 'Fill'
      $flow.AutoScroll = $true
      $flow.FlowDirection = 'TopDown'
      $flow.WrapContents = $false
      $page.Controls.Add($flow)
      $tabs.TabPages.Add($page)
      $pages[$s.group] = $flow
    }
    $tab = $pages[$s.group]
    if ($s.bindings) {
      $header = New-UnoRow $tab 32
      $heading = Add-UnoLabel $header $s.label 10 8 260 20
      $heading.Font = New-Object Drawing.Font($window.Font, [Drawing.FontStyle]::Bold)
      if ($s -eq ($Settings | Where-Object bindings | Select-Object -First 1)) {
        $null = Add-UnoLabel $header 'Click a box and press a key, or choose from its menu.' 275 8 370 20
      }
      foreach ($action in $s.bindings.actions) {
        $row = New-UnoRow $tab 32
        $null = Add-UnoLabel $row $action.label 18 5 255 22
        $pickers = for ($i = 0; $i -lt $s.bindings.max; $i++) {
          $picker = New-UnoCombo "$($action.label), binding $($i + 1)" $row (275 + 121 * $i) 1 116
          [void]$picker.Items.Add('Unassigned')
          [void]$picker.Items.AddRange([object[]](Get-UnoKeyNames))
          $picker.Tag = @{ Aliases=$s.bindings.names; SingleKey=($action.key -eq 'bind_guide') }
          $picker.add_PreviewKeyDown({ param($sender,$event) if ($event.KeyCode -ne 'Tab' -and $event.KeyCode -ne 'F4') { $event.IsInputKey = $true } })
          $picker.add_KeyDown({
            param($sender,$event)
            if ($sender.DroppedDown -or $event.KeyCode -eq 'Tab' -or ($event.Alt -and $event.KeyCode -eq 'F4')) { return }
            $key = Convert-UnoKeyPress $event $sender.Tag.Aliases $sender.Tag.SingleKey
            if ($key) { Set-UnoBindPicker $sender $key; $event.SuppressKeyPress = $true }
          })
          $picker
        }
        $script:UnoRows.Add(@{ Kind='Binding'; Setting=$s; Key=$action.key; Pickers=@($pickers); Panel=$row })
      }
    } else {
      $row = New-UnoRow $tab 69
      $null = Add-UnoLabel $row $s.label 10 8 270 23
      if ($s.choices) {
        $control = New-UnoCombo $s.label $row 280 4 330
        [void]$control.Items.AddRange([object[]]@($s.choices | ForEach-Object { [string]$_.label }))
        $control.add_SelectedIndexChanged({ Update-UnoVisibility })
        $script:UnoRows.Add(@{ Kind='Choice'; Setting=$s; Control=$control; Panel=$row })
      } else {
        $control = New-Object Windows.Forms.NumericUpDown
        $control.AccessibleName = $s.label
        $control.Maximum = [decimal]$s.slider.max
        $control.Minimum = [decimal]$s.slider.min
        $control.Increment = [decimal]$s.slider.step
        $control.SetBounds(280, 5, 135, 26)
        $row.Controls.Add($control)
        $script:UnoRows.Add(@{ Kind='Slider'; Setting=$s; Key=$s.slider.key; Control=$control; Panel=$row })
      }
      $help = Add-UnoLabel $row $s.help 10 34 631 34
      $help.ForeColor = [Drawing.SystemColors]::GrayText
    }
  }
  Add-UnoFoldersTab $tabs $Target
  $reset.add_Click({ Set-UnoPanelValues $script:UnoDefaults })
  $save.add_Click({
    try {
      $changes = Get-UnoPanelEdits
      $restart = @(Get-UnoRestartChanges @(Get-UnoDefinitions) $script:UnoStart $changes)
      $running = [bool](Get-Process -Name 'uno_2006','uno_2006_tu5' -ErrorAction SilentlyContinue)
      if ($restart.Count) {
        $nl = [Environment]::NewLine
        $message = 'These settings require restarting UNO. They will take effect the next time you start the game:' +
                   $nl + $nl + (($restart | ForEach-Object { '- ' + $_ }) -join $nl) +
                   $nl + $nl + 'Save these changes now?'
        $answer = [Windows.Forms.MessageBox]::Show($script:UnoWindow, $message, 'Restart required',
                    'OKCancel', 'Warning', 'Button2')
        if ($answer -ne [Windows.Forms.DialogResult]::OK) { return }
      }
      $out = Merge-UnoProfile $script:UnoOriginal $changes
      Save-UnoProfile $script:UnoPath $script:UnoExpected $out
      $notice = if ($restart.Count -and $running) { 'Settings saved. Restart UNO to apply settings marked restart required.' }
        elseif ($restart.Count) { 'Settings saved. The listed settings will apply next time you start UNO.' }
        else { 'Settings saved.' }
      [void][Windows.Forms.MessageBox]::Show($script:UnoWindow, $notice, 'UNO Settings', 'OK', 'Information')
      $script:UnoWindow.DialogResult = 'OK'
      $script:UnoWindow.Close()
    } catch {
      [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Could not save UNO settings', 'OK', 'Warning')
    }
  })
  $window
}

if ($FunctionsOnly) { return }

try {
  Add-Type -AssemblyName System.Windows.Forms,System.Drawing
  $settings = @(Get-UnoDefinitions)
  $target = Get-UnoEditorTarget $GuideConfigPath $GuideMode
  $initial = Get-UnoEditorInitialProfile $target
  $script:UnoPath = $target.Path
  $script:UnoExpected = $initial.Expected
  $script:UnoOriginal = $initial.Original
  $script:UnoDefaults = @{}
  foreach ($setting in $settings) { foreach ($kv in (Convert-UnoDefaults $setting).GetEnumerator()) { $script:UnoDefaults[$kv.Key] = $kv.Value } }
  $script:UnoStart = @{} + $script:UnoDefaults
  foreach ($kv in (Read-UnoProfile $script:UnoOriginal $script:UnoDefaults).GetEnumerator()) { $script:UnoStart[$kv.Key] = $kv.Value }
  $script:UnoWindow = New-UnoSettingsWindow $settings $target
  try {
    Set-UnoPanelValues $script:UnoStart
    [void]$script:UnoWindow.ShowDialog()
  } finally { $script:UnoWindow.Dispose() }
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
}


