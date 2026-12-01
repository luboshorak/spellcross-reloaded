# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

# Copy attribution and dependency notices. GitHub provides source archives.
# Never copy the user's retail archives, saves, config or local source tree.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$EditorRoot,
    [Parameter(Mandatory=$true)][string]$Stage,
    [Parameter(Mandatory=$true)][string]$WxRoot,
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
Copy-Notice (Join-Path $Root 'third_party\libsmacker\COPYING') (Join-Path $licenses 'libsmacker-lgpl-2.1.txt')
Copy-Notice (Join-Path $Root 'third_party\stb\LICENSE.txt') (Join-Path $licenses 'stb_vorbis.txt')
Copy-Notice (Join-Path $legalRoot 'LICENSES\LGPL-2.0.txt') (Join-Path $licenses 'xmidi-lgpl-2.0.txt')
# Extract the full copyright + permission + disclaimer from vendored headers.
$headers = @{
    'rtaudio.txt' = 'RtAudio.h'
    'simpleini.txt' = 'SimpleIni.h'
    'cxxmidi.txt' = 'cxxmidi\file.hpp'
}
foreach ($name in $headers.Keys) {
    $header = Get-Content -Raw -LiteralPath (Join-Path (Join-Path $Root 'spellcross-remaster-main\source') $headers[$name])
    $license = [regex]::Match($header, '(?s)Copyright \(c\).*?THE SOFTWARE IS PROVIDED.*?SOFTWARE\.')
    if (-not $license.Success) { throw "Cannot extract required license: $name" }
    Set-Content -LiteralPath (Join-Path $licenses $name) -Value $license.Value -Encoding UTF8
}
# Record immutable source revisions; GitHub's automatic archives omit submodules.
$notice = Get-Content -Raw -LiteralPath (Join-Path $Root 'packaging\SOURCE-AND-RELINKING.txt')
$notice += "`r`nRelease page (automatic Source code archives): https://github.com/luboshorak/spellcross-reloaded/releases/tag/$ReleaseTag`r`n"
if (Get-Command git -ErrorAction SilentlyContinue) {
    $gameCommit = & git -C $Root rev-parse HEAD 2>$null
    if ($LASTEXITCODE -eq 0 -and "$gameCommit" -match '^[0-9a-f]{40}$') {
        $notice += "Game repository base revision: https://github.com/luboshorak/spellcross-reloaded/tree/$gameCommit`r`n"
    }
    $editorCommit = & git -C $EditorRoot rev-parse HEAD 2>$null
    if ($LASTEXITCODE -eq 0 -and "$editorCommit" -match '^[0-9a-f]{40}$') {
        $notice += "Editor source (exact checkout revision): https://github.com/luboshorak/spellcross-reloaded-editor/archive/$editorCommit.zip`r`n"
    } else {
        Write-Warning 'Cannot identify the editor source revision; do not publish without corresponding source.'
    }
} else {
    Write-Warning 'Git unavailable: source revisions could not be verified. Do not publish without corresponding source.'
}
Set-Content -LiteralPath (Join-Path $licenses 'source-and-relinking.txt') -Value $notice -Encoding UTF8
Write-Host 'Included attribution and GitHub source references.' -ForegroundColor Green
