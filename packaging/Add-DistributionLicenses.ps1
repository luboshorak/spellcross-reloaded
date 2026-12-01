# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

# Copy attribution, dependency notices and corresponding build source.
# The ZIP contains the actual working source, including local changes in the
# universal builder. Never copy the user's retail archives, saves or config.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$EditorRoot,
    [Parameter(Mandatory=$true)][string]$Stage,
    [Parameter(Mandatory=$true)][string]$WxRoot,
    [Parameter(Mandatory=$true)][string]$SourceArchive,
    [Parameter(Mandatory=$true)][string]$ReleaseTag
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Copy-Notice([string]$source, [string]$target) {
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Required notice missing: $source" }
    Copy-Item -LiteralPath $source -Destination $target -Force
}
$legalRoot = Join-Path $Root 'docs\legal'
$licenses = Join-Path $Stage 'licenses'
New-Item -ItemType Directory -Path $licenses -Force | Out-Null
foreach ($name in @('AUTHORS.md','NOTICE.md','LICENSING.md','THIRD_PARTY_NOTICES.md','CHANGES.md')) {
    Copy-Notice (Join-Path $legalRoot $name) (Join-Path $licenses $name.ToLowerInvariant())
}
foreach ($file in Get-ChildItem -LiteralPath (Join-Path $legalRoot 'LICENSES') -File) {
    Copy-Notice $file.FullName (Join-Path $licenses $file.Name.ToLowerInvariant())
}
Copy-Notice (Join-Path $Root 'third_party\libsmacker\COPYING') (Join-Path $licenses 'libsmacker-LGPL-2.1.txt')
Copy-Notice (Join-Path $Root 'third_party\stb\LICENSE.txt') (Join-Path $licenses 'stb_vorbis.txt')
Copy-Notice (Join-Path $legalRoot 'LICENSES\LGPL-2.0.txt') (Join-Path $licenses 'XMIDI-LGPL-2.0.txt')
# Extract the full copyright + permission + disclaimer from vendored headers.
$headers = @{
    'RtAudio.txt' = 'RtAudio.h'
    'SimpleIni.txt' = 'SimpleIni.h'
    'cxxmidi.txt' = 'cxxmidi\file.hpp'
}
foreach ($name in $headers.Keys) {
    $header = Get-Content -Raw -LiteralPath (Join-Path (Join-Path $Root 'spellcross-remaster-main\source') $headers[$name])
    $license = [regex]::Match($header, '(?s)Copyright \(c\).*?THE SOFTWARE IS PROVIDED.*?SOFTWARE\.')
    if (-not $license.Success) { throw "Cannot extract required license: $name" }
    Set-Content -LiteralPath (Join-Path $licenses $name) -Value $license.Value -Encoding UTF8
}
# Build source (including source for statically compiled LGPL components)
# is published separately beside the binaries; recipients can rebuild/relink.
# The explicitly staged support data is reused, not the user's original DATA.
$temp = Join-Path ([IO.Path]::GetTempPath()) ('spellcross-source-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null
function Copy-CodeTree([string]$from, [string]$to) {
    if (-not (Test-Path -LiteralPath $from -PathType Container)) { throw "Missing build source: $from" }
    $from = (Resolve-Path -LiteralPath $from).Path.TrimEnd('\','/')
    foreach ($file in Get-ChildItem -LiteralPath $from -Recurse -File) {
        $relative = $file.FullName.Substring($from.Length + 1)
        # Only source, build definitions, embedded resources and build scripts.
        # Exclude generated trees, local IDE state and raw game-data catalog.
        if ($relative -match '(^|[\\/])(\.git|\.vs|builds|x64|Debug|Release|spellcross_ui_coordinate_catalog)([\\/]|$)') { continue }
        if ($file.Extension -notmatch '^\.(c|cc|cpp|cxx|h|hh|hpp|hxx|inl|inc|rc|ico|bmp|png|sln|vcxproj|filters|props|targets|natvis|ps1|py|md|txt)$' -and
            $file.Name -notin @('COPYING','LICENSE','config.example.ini')) { continue }
        if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { throw "Unexpected linked source: $($file.FullName)" }
        $destination = Join-Path $to $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $destination -Force
    }
}
try {
    $gameSource = Join-Path $temp 'spellcross-remaster-main'
    $editorSource = Join-Path $temp 'external\map-editor'
    New-Item -ItemType Directory -Path $gameSource,$editorSource -Force | Out-Null
    Copy-CodeTree (Join-Path $Root 'spellcross-remaster-main\source') (Join-Path $gameSource 'source')
    Copy-CodeTree (Join-Path $EditorRoot 'source') (Join-Path $editorSource 'source')
    Copy-CodeTree (Join-Path $Root 'third_party') (Join-Path $temp 'third_party')
    Copy-CodeTree (Join-Path $Root 'packaging') (Join-Path $temp 'packaging')
    foreach ($name in @('LICENSE','README.md','README.cs.md')) {
        Copy-Notice (Join-Path $Root $name) (Join-Path $temp $name)
    }
    Copy-Notice (Join-Path $Root 'spellcross-remaster-main\LICENSE') (Join-Path $gameSource 'LICENSE')
    Copy-Notice (Join-Path $EditorRoot 'LICENSE') (Join-Path $editorSource 'LICENSE')
    Copy-CodeTree $legalRoot (Join-Path $temp 'docs\legal')
    Copy-Item -LiteralPath (Join-Path $Stage 'data') -Destination $gameSource -Recurse -Force
    # The source archive is buildable but should not duplicate the soundtrack.
    $sourceMusic = Join-Path $gameSource 'data\music'
    if (Test-Path -LiteralPath $sourceMusic) {
        Remove-Item -LiteralPath $sourceMusic -Recurse -Force
    }
    Copy-Item -LiteralPath (Join-Path $Stage 'locales') -Destination $gameSource -Recurse -Force
    Copy-Item -LiteralPath (Join-Path $Stage 'editor\data') -Destination $editorSource -Recurse -Force
    # Source-only build instructions work without a Git checkout or a remote.
    Copy-Notice (Join-Path $Root 'packaging\SOURCE-AND-RELINKING.txt') (Join-Path $temp 'SOURCE-AND-RELINKING.txt')
    $notice = Get-Content -Raw -LiteralPath (Join-Path $Root 'packaging\SOURCE-AND-RELINKING.txt')
    $sourceName = Split-Path -Leaf $SourceArchive
    $sourceUrl = "https://github.com/luboshorak/spellcross-reloaded/releases/download/$ReleaseTag/$sourceName"
    $notice += "`r`nCorresponding source for this exact binary release: $sourceUrl`r`n"
    Set-Content -LiteralPath (Join-Path $licenses 'source-and-relinking.txt') -Value $notice -Encoding UTF8
    $archive = $SourceArchive
    Compress-Archive -Path (Join-Path $temp '*') -DestinationPath $archive -CompressionLevel Optimal -Force
    if (-not (Test-Path -LiteralPath $archive -PathType Leaf)) { throw 'Corresponding source archive was not created.' }
    $sourceHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    Add-Content -LiteralPath (Join-Path $Stage 'symbols\build-info.txt') -Value "Corresponding source ZIP SHA256: $sourceHash" -Encoding UTF8
    Write-Host "Created separate corresponding source archive and included attribution notices." -ForegroundColor Green
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
}
