#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

# Validate and publish a complete Spellcross GitHub release (ZIP + SFX EXE).
# There are no delta patches: the in-game updater downloads the full EXE.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Version,
    [string]$DistDirectory = '',
    [string]$NotesFile = '',
    [switch]$ValidateOnly
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if ($Version -notmatch '^(?:v)?(?<label>\d+\.\d+\.\d+(?:\.\d+)?(?:-(?:RC|beta)\d+)?)$') {
    throw "Invalid release version: $Version"
}
$label = $Matches['label']
$tag = 'v' + $label
if (-not $DistDirectory) { $DistDirectory = Join-Path $root 'dist' }
$dist = (Resolve-Path -LiteralPath $DistDirectory).Path
$fullZip = Join-Path $dist ("Spellcross_Reloaded_v{0}.zip" -f $label)
if (-not (Test-Path -LiteralPath $fullZip -PathType Leaf)) {
    throw "Full release ZIP missing: $fullZip"
}

$sfx = Join-Path $dist ("Spellcross_Reloaded_v{0}.exe" -f $label)
if (-not (Test-Path -LiteralPath $sfx -PathType Leaf)) {
    throw "Full SFX installer missing: $sfx. In-game updates require the complete EXE."
}
# Reject failed WinRAR output or mislabeled ZIP/HTML downloads.
if ((Get-Item -LiteralPath $sfx).Length -lt 1MB) {
    throw "Full SFX installer is unexpectedly small: $sfx"
}
$stream = [System.IO.File]::OpenRead($sfx)
try {
    if ($stream.ReadByte() -ne 77 -or $stream.ReadByte() -ne 90) {
        throw "Full installer does not start with MZ: $sfx"
    }
} finally {
    $stream.Dispose()
}

$assets = New-Object System.Collections.ArrayList
[void]$assets.Add($fullZip)
[void]$assets.Add($sfx)

if (-not $NotesFile) { $NotesFile = Join-Path $root ("packaging\releases\v{0}.md" -f $label) }
if (-not (Test-Path -LiteralPath $NotesFile -PathType Leaf)) {
    throw "Release notes missing: $NotesFile"
}

Write-Host ("Validated {0}: {1}" -f $tag, (($assets | ForEach-Object { Split-Path -Leaf $_ }) -join ', ')) -ForegroundColor Green
if ($ValidateOnly) { exit 0 }
if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { throw 'GitHub CLI (gh) is required to publish.' }

$assetArguments = @($assets.ToArray())
& gh release create $tag @assetArguments --repo 'luboshorak/spellcross-reloaded' `
    --verify-tag --title ("Spellcross Reloaded {0}" -f $tag) --notes-file $NotesFile
if ($LASTEXITCODE -ne 0) { throw "GitHub release publication failed: $tag" }

$published = & gh release view $tag --repo 'luboshorak/spellcross-reloaded' --json assets | ConvertFrom-Json
if ($LASTEXITCODE -ne 0) { throw "Could not verify published release: $tag" }
$publishedNames = @($published.assets | ForEach-Object { [string]$_.name })
foreach ($assetPath in $assets) {
    $name = Split-Path -Leaf $assetPath
    if ($publishedNames -notcontains $name) { throw "Published release is missing asset: $name" }
}
Write-Host "Published and verified $tag." -ForegroundColor Green
