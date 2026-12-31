param(
  [Parameter(Mandatory)][string]$Root,
  [Parameter(Mandatory)][string]$Prepared,
  [Parameter(Mandatory)][string]$CurrentVersion,
  [switch]$Now
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Assert-UpdateUri([Uri]$Uri, [string[]]$AllowedHosts) {
  if (!$Uri.IsAbsoluteUri -or $Uri.Scheme -cne 'https' -or $Uri.Port -ne 443 -or
      $Uri.UserInfo -or $Uri.Fragment -or $AllowedHosts -cnotcontains $Uri.IdnHost) {
    throw 'The standalone update was redirected outside the expected GitHub HTTPS hosts.'
  }
}
function Open-UpdateResponse([Uri]$Uri, [string[]]$AllowedHosts, [string]$Accept) {
  for ($hop=0; $hop -le 5; $hop++) {
    Assert-UpdateUri $Uri $AllowedHosts
    $request = [Net.HttpWebRequest]::Create($Uri)
    $request.AllowAutoRedirect = $false
    $request.Timeout = 12000
    $request.ReadWriteTimeout = 12000
    $request.UserAgent = 'UNO-Recomp-Standalone'
    $request.Accept = $Accept
    $response = $request.GetResponse()
    $code = [int]$response.StatusCode
    if ($code -eq 200) {
      try { Assert-UpdateUri $response.ResponseUri $AllowedHosts }
      catch { $response.Dispose(); throw }
      return $response
    }
    try {
      if ($code -notin @(301,302,303,307,308) -or $hop -eq 5 -or !$response.Headers['Location']) {
        throw "Unexpected GitHub response ($code)."
      }
      $Uri = [Uri]::new($Uri,$response.Headers['Location'])
    } finally { $response.Dispose() }
  }
  throw 'Too many standalone update redirects.'
}
function Copy-BoundedUpdateStream([IO.Stream]$InputStream, [IO.Stream]$OutputStream,
                                  [long]$Limit, [int]$DeadlineSeconds, [bool]$ExactLength) {
  if ($Limit -le 0 -or $DeadlineSeconds -le 0) { throw 'Invalid standalone update transfer limit.' }
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $buffer = New-Object byte[] 65536
  $total = 0L
  while ($true) {
    if ($watch.Elapsed.TotalSeconds -ge $DeadlineSeconds) { throw 'Standalone update transfer timed out.' }
    $read = $InputStream.Read($buffer,0,$buffer.Length)
    if ($watch.Elapsed.TotalSeconds -ge $DeadlineSeconds) { throw 'Standalone update transfer timed out.' }
    if (!$read) { break }
    if ($read -gt ($Limit - $total)) { throw 'The standalone update exceeded its verified download size.' }
    $OutputStream.Write($buffer,0,$read)
    $total += $read
  }
  if ($ExactLength -and $total -ne $Limit) { throw 'The standalone update was truncated.' }
  return $total
}
function Get-UpdateRelease([Uri]$Uri) {
  $response = Open-UpdateResponse $Uri @('api.github.com') 'application/vnd.github+json'
  try {
    if ($response.ContentLength -gt 1MB) { throw 'GitHub release metadata exceeds the size limit.' }
    $memory = New-Object IO.MemoryStream
    try {
      $null = Copy-BoundedUpdateStream $response.GetResponseStream() $memory 1MB 20 $false
      return [Text.Encoding]::UTF8.GetString($memory.ToArray()) | ConvertFrom-Json
    } finally { $memory.Dispose() }
  } finally { $response.Dispose() }
}
function Receive-UpdateZip([Uri]$Uri,[string]$Destination,[long]$ExpectedSize) {
  $response = Open-UpdateResponse $Uri @('github.com','release-assets.githubusercontent.com','objects.githubusercontent.com') 'application/octet-stream'
  try {
    if ($response.ContentLength -ge 0 -and $response.ContentLength -ne $ExpectedSize) {
      throw 'The download length did not match GitHub release metadata.'
    }
    $output = [IO.File]::Open($Destination,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try { $null = Copy-BoundedUpdateStream $response.GetResponseStream() $output $ExpectedSize 120 $true }
    finally { $output.Dispose() }
  } finally { $response.Dispose() }
}
function Assert-UpdateArchive([IO.Compression.ZipArchive]$Zip) {
  $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
  $nodes = New-Object 'System.Collections.Generic.Dictionary[string,string]' ([StringComparer]::OrdinalIgnoreCase)
  $directories = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
  $bytes = 0L
  if (!$Zip.Entries.Count -or $Zip.Entries.Count -gt 20000) { throw 'Invalid number of files in the tools ZIP.' }
  foreach ($entry in $Zip.Entries) {
    $directory = $entry.FullName.EndsWith('/')
    $path = $entry.FullName.TrimEnd('/')
    $parts = $path.Split('/')
    $kind = ($entry.ExternalAttributes -band 0xF0000000)
    if (!$path -or $entry.FullName.EndsWith('//') -or $path.Length -gt 240 -or $parts.Count -gt 20 -or
        !$seen.Add($path) -or ($entry.ExternalAttributes -band 0x400) -ne 0 -or
        ($directory -and $kind -notin @(0,0x40000000)) -or
        (!$directory -and $kind -notin @(0,0x80000000))) {
      throw 'The tools ZIP contains an invalid path, duplicate, special file or link.'
    }
    foreach ($part in $parts) {
      if (!$part -or $part.Length -gt 180 -or $part -match '[<>:"\\|?*\x00-\x1F]' -or
          $part -match '[. ]$' -or $part -match '^(CON|PRN|AUX|NUL|COM[1-9\u00B9\u00B2\u00B3]|LPT[1-9\u00B9\u00B2\u00B3])(?: *\.| *$)') {
        throw 'The tools ZIP contains a reserved or ambiguous Windows path.'
      }
    }
    if ($path -match '(^|/)(uno_2006(?:_tu5)?\.exe|recompdata)(/|$)|\.(xex|xexp|xzp|iso|pdb|pyc)$|(^|/)generated/default(/|$)') {
      throw 'The update is not a tools-only package.'
    }
    # Register implicit parents as well. Reject file/directory collisions and
    # conflicting case spellings before extraction rather than after writes.
    $node = ''
    for ($i=0; $i -lt $parts.Count; $i++) {
      $node = if ($node) { "$node/$($parts[$i])" } else { $parts[$i] }
      $isDirectory = $i -lt ($parts.Count-1) -or $directory
      if ($nodes.ContainsKey($node)) {
        if ($nodes[$node] -cne $node -or $directories.Contains($node) -ne $isDirectory) {
          throw 'The tools ZIP contains a conflicting Windows path.'
        }
      } else {
        $nodes.Add($node,$node)
        if ($isDirectory) { $null = $directories.Add($node) }
      }
    }
    if ($entry.Length -lt 0 -or $entry.Length -gt (512MB - $bytes) -or ($directory -and $entry.Length -ne 0)) {
      throw 'The unpacked tools ZIP exceeds the update size limit.'
    }
    $bytes += $entry.Length
  }
}


$Root = [IO.Path]::GetFullPath($Root)
$Prepared = [IO.Path]::GetFullPath($Prepared)
New-Item -ItemType Directory -Path $Root -Force | Out-Null
$log = Join-Path $Root 'update.log'
$stamp = Join-Path $Root 'last-attempt.txt'
$lock = $null
$stage = $null
try {
  # Do not allow overlapping background builds for this installation.
  try {
    $lock = [IO.File]::Open((Join-Path $Root 'update.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
  } catch [IO.IOException] { return }

  if (!$Now -and (Test-Path -LiteralPath $stamp -PathType Leaf)) {
    $last = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
    # Not $now: PowerShell names ignore case, so that is the [switch]$Now parameter.
    $utcNow = [DateTime]::UtcNow
    if ($last -le $utcNow -and ($utcNow - $last).TotalHours -lt 24) { return }
  }
  Set-Content -LiteralPath $stamp -Value ([DateTime]::UtcNow.ToString('o'))
  Set-Content -LiteralPath $log -Value ('Checking for a standalone update at ' + [DateTime]::UtcNow.ToString('o'))

  [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
  $repo = 'BlashtedPC/Uno-2006-Xbox-360-Recompilation'
  $release = Get-UpdateRelease "https://api.github.com/repos/$repo/releases/latest"
  if ($release.draft -ne $false -or $release.prerelease -ne $false) { return }
  $tag = [string]$release.tag_name
  if ($tag -cnotmatch '^v(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})$') { return }
  if ([version]$tag.Substring(1) -le [version]$CurrentVersion) { return }
  $final = Join-Path $Root $tag
  if (Test-Path -LiteralPath $final) { return }

  $name = "UnoRecomp-$tag-Windows-x64.zip"
  $url = "https://github.com/$repo/releases/download/$tag/$name"
  $assets = @($release.assets | Where-Object { $_.name -ceq $name -and $_.state -ceq 'uploaded' })
  if ($assets.Count -ne 1) { throw 'No uniquely named Windows tools ZIP was published.' }
  $asset = $assets[0]
  if ($asset.browser_download_url -cne $url -or $asset.size -le 0 -or $asset.size -gt 128MB -or
      [string]$asset.digest -notmatch '^sha256:[0-9a-f]{64}$') {
    throw 'GitHub did not supply the expected release URL, size, and SHA-256.'
  }

  $stage = Join-Path $Root ('.stage-' + [guid]::NewGuid().ToString('N'))
  New-Item -ItemType Directory -Path $stage | Out-Null
  $archive = Join-Path $stage 'release.zip'
  $bundle = Join-Path $stage 'tools'
  Receive-UpdateZip $url $archive ([long]$asset.size)
  if ((Get-Item -LiteralPath $archive).Length -ne [long]$asset.size -or
      (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne ([string]$asset.digest).Substring(7)) {
    throw 'The downloaded ZIP did not match the GitHub release checksum.'
  }

  $zip = [IO.Compression.ZipFile]::OpenRead($archive)
  try { Assert-UpdateArchive $zip } finally { $zip.Dispose() }

  [IO.Compression.ZipFile]::ExtractToDirectory($archive, $bundle)
  $prep = Join-Path $bundle 'uno_2006_prepare.exe'
  if (!(Test-Path -LiteralPath $prep -PathType Leaf) -or
      !(Test-Path -LiteralPath (Join-Path $bundle 'recomplauncher.json') -PathType Leaf)) {
    throw 'The tools ZIP is missing its setup executable or manifest.'
  }
  $manifestFile = Join-Path $bundle 'recomplauncher.json'
  if ((Get-Item -LiteralPath $manifestFile).Length -gt 1MB) { throw 'The update manifest is too large.' }
  $manifest = Get-Content -LiteralPath $manifestFile -Raw -Encoding UTF8 | ConvertFrom-Json
  if ($manifest.repo -cne $repo -or $manifest.format -ne 1 -or @($manifest.start.program).Count -ne 1 -or
      $manifest.start.program[0] -cne 'uno_2006_prepare.exe') { throw 'The update manifest does not describe the expected Windows title.' }
  Remove-Item -LiteralPath $archive
  $build = Join-Path $stage 'prepared'
  $game = Join-Path $Prepared 'game'
  $update = Join-Path $Prepared 'update'
  Add-Content -LiteralPath $log -Value "Building $tag locally."
  # Reuse the current copy and TU5 on disk, never downloading either.
  # The prep tool still validates both and must not install build tools silently.
  $ErrorActionPreference = 'Continue'
  & $prep "--game=$game" "--content=$update" "--out=$build" --no-tool-install-prompt 2>&1 |
    Out-File -LiteralPath $log -Encoding utf8 -Append
  $code = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($code -ne 0 -or !(Test-Path -LiteralPath (Join-Path $build 'install-ready.txt') -PathType Leaf) -or
      !(Test-Path -LiteralPath (Join-Path $build 'bin/uno_2006_tu5.exe') -PathType Leaf)) {
    throw "Update build failed (exit $code); keeping the current installation."
  }
  Set-Content -LiteralPath (Join-Path $stage 'update-ready.txt') -Value $tag
  [IO.Directory]::Move($stage, $final)
  $stage = $null
  Add-Content -LiteralPath $log -Value "$tag is ready for the next launch."
} catch {
  Add-Content -LiteralPath $log -Value ("Update skipped: " + $_.Exception.Message)
} finally {
  if ($stage -and (Test-Path -LiteralPath $stage)) {
    $resolved = [IO.Path]::GetFullPath($stage)
    $expectedParent = $Root.TrimEnd([IO.Path]::DirectorySeparatorChar)
    if ([IO.Path]::GetDirectoryName($resolved) -ieq $expectedParent -and
        [IO.Path]::GetFileName($resolved) -match '^\.stage-[0-9a-f]{32}$' -and
        ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint) -eq 0) {
      Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue
    }
  }
  if ($lock) { $lock.Dispose() }
}

