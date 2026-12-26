param(
  [Parameter(Mandatory)][string]$Root,
  [Parameter(Mandatory)][string]$Prepared,
  [Parameter(Mandatory)][string]$CurrentVersion
)
$ErrorActionPreference = 'Stop'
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

  if (Test-Path -LiteralPath $stamp -PathType Leaf) {
    $last = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
    $now = [DateTime]::UtcNow
    if ($last -le $now -and ($now - $last).TotalHours -lt 24) { return }
  }
  Set-Content -LiteralPath $stamp -Value ([DateTime]::UtcNow.ToString('o'))
  Set-Content -LiteralPath $log -Value ('Checking for a standalone update at ' + [DateTime]::UtcNow.ToString('o'))

  [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
  $repo = 'BlashtedPC/Uno-2006-Xbox-360-Recompilation'
  $headers = @{ Accept = 'application/vnd.github+json'; 'User-Agent' = 'UNO-Recomp-Standalone' }
  $release = Invoke-RestMethod -UseBasicParsing -TimeoutSec 10 -Headers $headers -Uri "https://api.github.com/repos/$repo/releases/latest"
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
  $ProgressPreference = 'SilentlyContinue'
  Invoke-WebRequest -UseBasicParsing -TimeoutSec 120 -Headers $headers -Uri $url -OutFile $archive
  if ((Get-Item -LiteralPath $archive).Length -ne [long]$asset.size -or
      (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne ([string]$asset.digest).Substring(7)) {
    throw 'The downloaded ZIP did not match the GitHub release checksum.'
  }

  Add-Type -AssemblyName System.IO.Compression.FileSystem
  $zip = [IO.Compression.ZipFile]::OpenRead($archive)
  try {
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $bytes = 0L
    if ($zip.Entries.Count -gt 20000) { throw 'Too many files in the tools ZIP.' }
    foreach ($entry in $zip.Entries) {
      $path = $entry.FullName.TrimEnd('/')
      if (!$path -or $path.StartsWith('/') -or $path -match '[:\\]' -or
          $path -match '(^|/)\.{1,2}(/|$)' -or !$seen.Add($path) -or
          ($entry.ExternalAttributes -band 0xF0000000) -eq 0xA0000000) {
        throw 'The tools ZIP contains an invalid path or link.'
      }
      if ($path -match '(^|/)uno_2006\.exe$|\.(xex|xexp|xzp)$|(^|/)generated/default(/|$)') {
        throw 'The update is not a tools-only package.'
      }
      $bytes += $entry.Length
      if ($bytes -gt 512MB) { throw 'The unpacked tools ZIP exceeds the update size limit.' }
    }
  } finally { $zip.Dispose() }

  [IO.Compression.ZipFile]::ExtractToDirectory($archive, $bundle)
  $prep = Join-Path $bundle 'uno_2006_prepare.exe'
  if (!(Test-Path -LiteralPath $prep -PathType Leaf) -or
      !(Test-Path -LiteralPath (Join-Path $bundle 'recomplauncher.json') -PathType Leaf)) {
    throw 'The tools ZIP is missing its setup executable or manifest.'
  }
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
      !(Test-Path -LiteralPath (Join-Path $build 'bin/uno_2006.exe') -PathType Leaf)) {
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
    Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
  }
  if ($lock) { $lock.Dispose() }
}
