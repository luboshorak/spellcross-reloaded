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

# Spellcross Reloaded + original map editor: clean portable x64 release.
# Windows PowerShell 5.1+, MSVC Build Tools, wxWidgets/vcpkg x64.
# Usage: .\packaging\Build-UniversalNoRelease.ps1 [-SkipBuild] [-Rebuild] [-WxRoot <path>] [-NoSfx] [-WinRARPath <path>]
# Builds the local working tree, including uncommitted edits. Does not invoke
# Release.ps1, commit, tag, push or create a GitHub release. The package version
# is taken from the existing local app_version.h release tag (offline-safe).
[CmdletBinding()]
param(
    [switch]$SkipBuild,
    [switch]$Rebuild,
    [string]$WxRoot = '',
    [string]$OutputDirectory = '',
    [switch]$NoZip,
    [switch]$NoSfx,
    [string]$WinRARPath = '',
    [switch]$PruneOldBuilds,
    [string]$PreviousStageDirectory = '',
    [string]$PreviousVersion = ''
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# The script works both from repository-root and from packaging/.
$root = $null
foreach ($candidate in @($PSScriptRoot, (Join-Path $PSScriptRoot '..'))) {
    $candidatePath = (Resolve-Path -LiteralPath $candidate).Path
    $candidateHeader = Join-Path $candidatePath 'spellcross-remaster-main\source\app_version.h'
    if (Test-Path -LiteralPath $candidateHeader -PathType Leaf) {
        $root = $candidatePath
        break
    }
}
if (-not $root) {
    throw 'Repository root not found. Put the script into the repository root or the packaging folder.'
}
$packagingDir = Join-Path $root 'packaging'
$game = Join-Path $root 'spellcross-remaster-main'
$versionHeader = Join-Path $game 'source\app_version.h'
$resourceFile = Join-Path $game 'source\resources.rc'
foreach ($required in @($versionHeader, $resourceFile)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Release metadata file not found: $required"
    }
}

# Build the current local working tree with the release version already
# defined by the project. No GitHub API, no git tag lookup, no version prompt.
# This allows offline builds and does not change the actual build workflow.
$localHeader = Get-Content -LiteralPath $versionHeader -Raw
$tagMatch = [regex]::Match($localHeader,
    '(?m)^[ \t]*#define[ \t]+SPELLCROSS_RELEASE_TAG[ \t]+"(?<tag>v[A-Za-z0-9.-]+)"[ \t]*\r?$')
$labelMatch = [regex]::Match($localHeader,
    '(?m)^[ \t]*#define[ \t]+SPELLCROSS_RELEASE_LABEL[ \t]+"(?<label>[A-Za-z0-9.-]+)"[ \t]*\r?$')
if (-not $tagMatch.Success -or -not $labelMatch.Success) {
    throw "Cannot read release version from $versionHeader."
}
$releaseTag = $tagMatch.Groups['tag'].Value
if ($releaseTag -cne ('v' + $labelMatch.Groups['label'].Value)) {
    throw "Release tag '$releaseTag' differs from local release label '$($labelMatch.Groups['label'].Value)'."
}
$versionPattern = '^v(?<major>0|[1-9][0-9]*)\.(?<minor>0|[1-9][0-9]*)\.(?<patch>0|[1-9][0-9]*)(?:\.(?<build>0|[1-9][0-9]*))?(?<suffix>-(?:RC|beta)(?:0|[1-9][0-9]*))?$'
$versionSource = 'app_version.h'
$releaseUrl = '(local project version)'
$parsedVersion = [regex]::Match($releaseTag, $versionPattern)
if (-not $parsedVersion.Success) {
    throw "Unsupported release tag '$releaseTag' in $versionHeader."
}
$numbers = @()
foreach ($part in @('major','minor','patch','build')) {
    $component = if ($part -eq 'build' -and -not $parsedVersion.Groups[$part].Success) {
        '0'
    } else {
        $parsedVersion.Groups[$part].Value
    }
    $number = 0
    if (-not [int]::TryParse($component, [ref]$number) -or $number -gt 65535) {
        throw "Invalid Windows version component $part in ${releaseTag}: $component"
    }
    $numbers += $number
}
$releaseVersion = $numbers -join '.'
$packageVersion = $releaseTag.Substring(1)
Write-Host "Building local checkout as $releaseTag (Windows FileVersion $releaseVersion)" -ForegroundColor Cyan
Write-Host "Version source: $versionSource ($releaseUrl)" -ForegroundColor Cyan
Write-Host 'No Git commit, tag, push or GitHub Release will be created.' -ForegroundColor Cyan

# Windows FileVersion/ProductVersion and displayed app version must match the
# local release label. If source metadata is inconsistent, temporarily
# adjust ONLY the version macros/resources, then restore byte-for-byte in finally.
# This allows building uncommitted code without writing a version commit.
function Set-ExactlyOneVersionValue([string]$text, [string]$pattern, [string]$value, [string]$label) {
    $hits = [regex]::Matches($text, $pattern)
    if ($hits.Count -ne 1) {
        throw "Expected exactly one $label in source metadata, found $($hits.Count)."
    }
    $old = $hits[0].Groups['value']
    return $text.Substring(0, $old.Index) + $value + $text.Substring($old.Index + $old.Length)
}
function Set-VersionMacro([string]$text, [string]$name, [string]$value) {
    $pattern = '(?m)^[ \t]*#define[ \t]+' + [regex]::Escape($name) + '[ \t]+(?<value>[^\r\n]+)'
    return Set-ExactlyOneVersionValue $text $pattern $value $name
}
$byteEncoding = [System.Text.Encoding]::GetEncoding(28591)
$originalHeaderBytes = [IO.File]::ReadAllBytes($versionHeader)
$originalResourceBytes = [IO.File]::ReadAllBytes($resourceFile)
$originalHeaderText = $byteEncoding.GetString($originalHeaderBytes)
$originalResourceText = $byteEncoding.GetString($originalResourceBytes)
$patchedHeaderText = $originalHeaderText
$patchedResourceText = $originalResourceText
$versionMacros = [ordered]@{
    'SPELLCROSS_VERSION_MAJOR' = [string]$numbers[0]
    'SPELLCROSS_VERSION_MINOR' = [string]$numbers[1]
    'SPELLCROSS_VERSION_PATCH' = [string]$numbers[2]
    'SPELLCROSS_VERSION_BUILD' = [string]$numbers[3]
    'SPELLCROSS_VERSION_COMMA' = ($numbers -join ',')
    'SPELLCROSS_VERSION_STRING' = ('"' + $releaseVersion + '"')
    'SPELLCROSS_VERSION_WSTRING' = ('L"' + $releaseVersion + '"')
    'SPELLCROSS_RELEASE_LABEL' = ('"' + $packageVersion + '"')
    'SPELLCROSS_RELEASE_TAG' = ('"' + $releaseTag + '"')
}
foreach ($name in $versionMacros.Keys) {
    $patchedHeaderText = Set-VersionMacro $patchedHeaderText $name $versionMacros[$name]
}
foreach ($name in @('FileVersion','ProductVersion')) {
    $pattern = '(?m)^[ \t]*VALUE[ \t]+"' + $name + '"[ \t]*,[ \t]*"(?<value>[0-9]+(?:\.[0-9]+){3})\\0"'
    $patchedResourceText = Set-ExactlyOneVersionValue $patchedResourceText $pattern $releaseVersion $name
}
$needsVersionOverride = ($patchedHeaderText -cne $originalHeaderText -or
    $patchedResourceText -cne $originalResourceText)
# Capture the real working-tree state BEFORE any temporary version override
# or generated build files can make an otherwise clean checkout appear dirty.
$gitWorktreeAtStart = '(no git)'
if (Get-Command git -ErrorAction SilentlyContinue) {
    $gitStatusAtStart = @(& git -C $root status --porcelain --untracked-files=normal 2>$null)
    if ($LASTEXITCODE -eq 0) {
        $gitWorktreeAtStart = if ($gitStatusAtStart.Count -eq 0) { 'clean' } else { 'modified (uncommitted files may be included)' }
    } else {
        $gitWorktreeAtStart = '(unknown)'
    }
}
$sourceOverrideApplied = $false
try {
    if ($SkipBuild -and $needsVersionOverride) {
        throw "-SkipBuild cannot stamp ${releaseTag}: local version metadata differs. Run without -SkipBuild."
    }
    if ($needsVersionOverride) {
        # Flag first, so even a partial write is restored by finally.
        $sourceOverrideApplied = $true
        [IO.File]::WriteAllBytes($versionHeader, $byteEncoding.GetBytes($patchedHeaderText))
        [IO.File]::WriteAllBytes($resourceFile, $byteEncoding.GetBytes($patchedResourceText))
        # Version header changes must be reflected in ALL compiled source and RC.
        $Rebuild = $true
        Write-Host "Temporarily stamping $releaseTag for a full rebuild; sources will be restored." -ForegroundColor Yellow
    }
$editor = Join-Path $root 'external\map-editor'
$gameProject = Join-Path $game 'source\spellcross_map_editor.vcxproj'
$editorProject = Join-Path $editor 'source\spellcross_map_editor.vcxproj'
$gameExe = Join-Path $game 'builds\x64\Release\Spellcross.exe'
$gamePdb = Join-Path $game 'builds\x64\Release\Spellcross.pdb'
$editorExe = Join-Path $editor 'builds\x64\Release\spellcross_map_editor.exe'

function Assert-File([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing file: $Path" }
}
function Copy-Required([string]$From, [string]$To) {
    Assert-File $From
    Copy-Item -LiteralPath $From -Destination $To -Force
}
Assert-File $gameProject
Assert-File $editorProject
Assert-File (Join-Path $editor 'data\COMMON.fs')

# WinRAR is optional for regular ZIP builds, but when found we also emit an
# SFX installer. -NoSfx disables it; -WinRARPath overrides autodetection.
# SFX branding assets are version-independent and live in packaging\setup.
$winrarExe = $null
$sfxSetup = Join-Path $packagingDir 'setup'
$sfxIcon = Join-Path $sfxSetup 'spellcross_reloaded.ico'
$sfxLogo = Join-Path $sfxSetup 'spellcross_sfx_logo.png'
$sfxLogoHd = Join-Path $sfxSetup 'spellcross_sfx_logo_hd.png'
if ($NoSfx -and $WinRARPath) {
    throw 'Choose either -NoSfx or -WinRARPath, not both.'
}
if (-not $NoSfx) {
    if ($WinRARPath) {
        Assert-File $WinRARPath
        $winrarExe = (Resolve-Path -LiteralPath $WinRARPath).Path
    } else {
        $candidates = @()
        $found = Get-Command 'WinRAR.exe' -ErrorAction SilentlyContinue
        if ($found) { $candidates += $found.Source }
        if ($env:ProgramFiles) {
            $candidates += (Join-Path $env:ProgramFiles 'WinRAR\WinRAR.exe')
        }
        if (${env:ProgramFiles(x86)}) {
            $candidates += (Join-Path ${env:ProgramFiles(x86)} 'WinRAR\WinRAR.exe')
        }
        foreach ($candidate in $candidates) {
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $winrarExe = (Resolve-Path -LiteralPath $candidate).Path
                break
            }
        }
    }
    if ($winrarExe) {
        foreach ($asset in @($sfxIcon, $sfxLogo, $sfxLogoHd)) { Assert-File $asset }
        # Use the GUI RAR SFX module, which understands Title, Path and Shortcut.
        Assert-File (Join-Path (Split-Path -Parent $winrarExe) 'Default.SFX')
        Write-Host "WinRAR SFX enabled: $winrarExe" -ForegroundColor Cyan
    } else {
        Write-Warning 'WinRAR.exe was not found: the ZIP will be created, but not an SFX EXE. Install WinRAR or use -WinRARPath to specify it.'
    }
}

$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = $null
$dumpbin = $null
if (Test-Path -LiteralPath $vswhere) {
    $m = @(& $vswhere -latest -products '*' -find 'MSBuild\Current\Bin\MSBuild.exe')
    $d = @(& $vswhere -latest -products '*' -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe')
    if ($m.Count -gt 0) { $msbuild = $m[0] }
    if ($d.Count -gt 0) { $dumpbin = $d[0] }
}
if (-not $msbuild) {
    $cmd = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($cmd) { $msbuild = $cmd.Source }
}
if (-not $dumpbin) {
    $cmd = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
    if ($cmd) { $dumpbin = $cmd.Source }
}

if (-not $WxRoot) {
    foreach ($candidate in @(
        $env:wxwin,
        (Join-Path $HOME 'vcpkg\installed\x64-windows'),
        $(if ($env:VCPKG_ROOT) { Join-Path $env:VCPKG_ROOT 'installed\x64-windows' })
    )) {
        if ($candidate -and (Test-Path -LiteralPath (Join-Path $candidate 'include') -PathType Container)) {
            $WxRoot = $candidate
            break
        }
    }
}
if ($WxRoot) { $WxRoot = (Resolve-Path -LiteralPath $WxRoot).Path.TrimEnd('\') + '\' }

if ($SkipBuild -and $Rebuild) { throw 'Cannot combine -SkipBuild and -Rebuild.' }
if (-not $SkipBuild) {
    if (-not $msbuild) { throw 'MSBuild unavailable. Install Visual Studio C++ tools or use -SkipBuild.' }
    if (-not $WxRoot) { throw 'wxWidgets root unavailable. Supply -WxRoot path-to-vcpkg\installed\x64-windows.' }
    $buildTarget = if ($Rebuild) { '/t:Rebuild' } else { '/t:Build' }
    foreach ($project in @($gameProject, $editorProject)) {
        Write-Host "Building Release|x64 ($buildTarget): $project"
        & $msbuild $project '/m' $buildTarget '/p:Configuration=Release' '/p:Platform=x64' ("/p:wxwin=" + $WxRoot) '/v:minimal'
        if ($LASTEXITCODE -ne 0) { throw "MSBuild failed: $project" }
    }
}
Assert-File $gameExe
# A matching full linker PDB enables automatic source file/line stack traces
# in the shipped game (and removes the need to request the player's EXE).
Assert-File $gamePdb
Assert-File $editorExe
# The package name and BUILD-INFO.txt must reflect the actual binary, not just
# the current source header. This catches stale Release builds after a version
# bump (especially when -SkipBuild is used).
$builtVersionInfo = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($gameExe)
$builtFileVersion = [string]$builtVersionInfo.FileVersion
$builtProductVersion = [string]$builtVersionInfo.ProductVersion
if ($builtFileVersion.Trim() -ne $releaseVersion -or
    $builtProductVersion.Trim() -ne $releaseVersion) {
    throw "Spellcross.exe version mismatch: expected $releaseVersion, got FileVersion='$builtFileVersion', ProductVersion='$builtProductVersion'. Run Build-UniversalNoRelease.ps1 -Rebuild before packaging."
}
Write-Host "Validated executable FileVersion/ProductVersion: $releaseVersion" -ForegroundColor Green
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $root 'dist' }
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$name = 'Spellcross-Reloaded-v' + $packageVersion + '-Win64-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
$stage = Join-Path $OutputDirectory $name
$stageEditor = Join-Path $stage 'editor'
$gameData = Join-Path $stage 'data'
$editorData = Join-Path $stageEditor 'data'
New-Item -ItemType Directory -Path $gameData, $editorData -Force | Out-Null
Copy-Required $gameExe (Join-Path $stage 'Spellcross.exe')
$stageSymbols = Join-Path $stage 'symbols'
New-Item -ItemType Directory -Path $stageSymbols -Force | Out-Null
Copy-Required $gamePdb (Join-Path $stageSymbols 'spellcross.pdb')
Copy-Required $editorExe (Join-Path $stageEditor 'spellcross_map_editor.exe')

# Trace exactly which Git checkout and executable produced this package. A
# release version alone is not an adequate identifier for a bugfix build.
$gitBranch = '(no git)'
$gitCommit = '(no git)'
$gitWorktree = $gitWorktreeAtStart
if (Get-Command git -ErrorAction SilentlyContinue) {
    $gitBranchCandidate = & git -C $root branch --show-current
    if ($LASTEXITCODE -eq 0 -and $gitBranchCandidate) { $gitBranch = "$gitBranchCandidate".Trim() }
    $gitCommitCandidate = & git -C $root rev-parse HEAD
    if ($LASTEXITCODE -eq 0 -and $gitCommitCandidate) { $gitCommit = "$gitCommitCandidate".Trim() }
}
$gameHash = (Get-FileHash -LiteralPath (Join-Path $stage 'Spellcross.exe') -Algorithm SHA256).Hash
$pdbHash = (Get-FileHash -LiteralPath (Join-Path $stageSymbols 'spellcross.pdb') -Algorithm SHA256).Hash
@"
Git branch: $gitBranch
Git base commit (no commit created): $gitCommit
Git working tree: $gitWorktree
GitHub release URL: $releaseUrl
Game version: $releaseVersion
Release label: $packageVersion
Release tag: $releaseTag
Built executable: $gameExe
Spellcross.exe SHA256: $gameHash
Spellcross.pdb SHA256: $pdbHash
Build UTC: $((Get-Date).ToUniversalTime().ToString('o'))
"@ | Set-Content -LiteralPath (Join-Path $stageSymbols 'build-info.txt') -Encoding UTF8
Write-Host "Package provenance: $gitBranch / $gitCommit / worktree: $gitWorktree / exe SHA256 $gameHash / PDB SHA256 $pdbHash" -ForegroundColor Cyan

# Whitelist project-authored support files. NEVER package retail DATA archives.
$gameAssets = Join-Path $game 'data'
foreach ($f in @('C_NAMES.DEF','DEVAST.fs','PUST.fs','T11.FS',
  'font_spellcross_7pix.fnt','font_spellcross_14pix.fnt',
  'font.ttf','logo.png','units.fsa','units.json')) {
    if (Test-Path -LiteralPath (Join-Path $gameAssets $f) -PathType Leaf) {
        Copy-Item -LiteralPath (Join-Path $gameAssets $f) -Destination $gameData -Force
    }
}
Copy-Item -LiteralPath (Join-Path $gameAssets 'menu') -Destination $gameData -Recurse -Force
# Optional authored widescreen backgrounds, separate from retail archives.
$extendedSource = Join-Path $gameAssets 'ui\extended_backgrounds'
if (Test-Path -LiteralPath $extendedSource -PathType Container) {
    $extendedTarget = Join-Path $gameData 'ui\extended_backgrounds'
    New-Item -ItemType Directory -Path $extendedTarget -Force | Out-Null
    Get-ChildItem -LiteralPath $extendedSource -File -Filter '*.png' | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $extendedTarget -Force
    }
}

# Retain the physical CD track numbers, not playlist order.
$musicSource = Join-Path $root 'packaging\music'
$musicTarget = Join-Path $gameData 'music'
New-Item -ItemType Directory -Path $musicTarget -Force | Out-Null
foreach ($track in 2..7) {
    $trackFile = "Spellcross [$track].ogg"
    Copy-Required (Join-Path $musicSource $trackFile) (Join-Path $musicTarget $trackFile)
}
# UI translations are project-authored files, independent of licensed retail assets.
# Keep them editable beside Spellcross.exe so additional translations require no rebuild.
$localeSource = Join-Path $game 'locales'
$localeTarget = Join-Path $stage 'locales'
foreach ($language in @('en', 'cs')) {
    Assert-File (Join-Path $localeSource ($language + '.lang'))
}
Copy-Item -LiteralPath $localeSource -Destination $localeTarget -Recurse -Force
$editorAssets = Join-Path $editor 'data'
foreach ($f in @('COMMON.fs','DEVAST.con','DEVAST.fs','PUST.con',
    'PUST.fs','T11.FS','T11.con','font_spellcross_7pix.fnt',
    'font_spellcross_14pix.fnt','units.fsa')) {
    Copy-Required (Join-Path $editorAssets $f) (Join-Path $editorData $f)
}
Copy-Item -LiteralPath (Join-Path $editorAssets 'tree_randomizer') -Destination $editorData -Recurse -Force

# Follow actual PE imports, including transitive vcpkg DLL dependencies.
if (-not $dumpbin) { throw 'dumpbin.exe not found. Required for safe runtime DLL bundling.' }
if (-not $WxRoot) { throw 'Supply -WxRoot pointing to x64 wxWidgets/vcpkg installation.' }
$wxBin = Join-Path $WxRoot 'bin'
if (-not (Test-Path -LiteralPath $wxBin -PathType Container)) {
    throw "Missing runtime DLL folder: $wxBin"
}
$copiedDlls = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
function Copy-DllImports([string]$InitialBinary, [string]$Destination) {
    $queue = New-Object 'System.Collections.Generic.Queue[string]'
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
    $queue.Enqueue($InitialBinary)
    while ($queue.Count -gt 0) {
        $binary = $queue.Dequeue()
        if (-not $seen.Add($binary)) { continue }
        $imports = & $dumpbin '/nologo' '/dependents' $binary 2>&1
        if ($LASTEXITCODE -ne 0) { throw "dumpbin failed: $binary" }
        foreach ($line in $imports) {
            if ([string]$line -notmatch '^\s*([a-zA-Z0-9_.-]+\.dll)\s*$') { continue }
            $dllName = $Matches[1]
            $src = Join-Path $wxBin $dllName
            if (-not (Test-Path -LiteralPath $src -PathType Leaf)) {
                if ($dllName -match '^wx(base|msw|expat|zlib|png|jpeg)') {
                    throw "wxWidgets dependency missing: $dllName in $wxBin"
                }
                continue # System DLL or system-installed MSVC redistributable
            }
            Copy-Item -LiteralPath $src -Destination (Join-Path $Destination $dllName) -Force
            [void]$copiedDlls.Add($dllName)
            $queue.Enqueue($src)
        }
    }
}
Copy-DllImports (Join-Path $stage 'Spellcross.exe') $stage
Copy-DllImports (Join-Path $stageEditor 'spellcross_map_editor.exe') $stageEditor

$licenseDir = Join-Path $stage 'licenses'
New-Item -ItemType Directory -Path $licenseDir -Force | Out-Null
Copy-Required (Join-Path $root 'LICENSE') (Join-Path $licenseDir 'license-reloaded.txt')
Copy-Required (Join-Path $editor 'LICENSE') (Join-Path $licenseDir 'license-map-editor.txt')
if ($SkipBuild) { Write-Warning 'Verify that existing binaries match the supplied corresponding source before distribution.' }
& (Join-Path $packagingDir 'Add-DistributionLicenses.ps1') -Root $root -EditorRoot $editor -Stage $stage -WxRoot $WxRoot -ReleaseTag $releaseTag
$wxLicense = Join-Path $WxRoot 'share\wxwidgets\copyright'
if (Test-Path -LiteralPath $wxLicense -PathType Leaf) {
    $licenseDir = Join-Path $stage 'licenses'
    New-Item -ItemType Directory -Path $licenseDir -Force | Out-Null
    Copy-Item -LiteralPath $wxLicense -Destination (Join-Path $licenseDir 'wxwidgets.txt') -Force
}
# Bundle copyright notices for DLLs copied from vcpkg.
$info = Join-Path $WxRoot 'vcpkg\info'
if (Test-Path -LiteralPath $info -PathType Container) {
    $licenseDir = Join-Path $stage 'licenses'
    New-Item -ItemType Directory -Path $licenseDir -Force | Out-Null
    foreach ($manifest in (Get-ChildItem -LiteralPath $info -Filter '*_x64-windows.list' -File)) {
        $providesDll = $false
        foreach ($line in [System.IO.File]::ReadLines($manifest.FullName)) {
            if ($line -match '/bin/([^/]+\.dll)$' -and $copiedDlls.Contains($Matches[1])) {
                $providesDll = $true
                break
            }
        }
        if (-not $providesDll) { continue }
        if ($manifest.BaseName -notmatch '^(.+?)_[0-9]') { continue }
        $port = $Matches[1]
        $copyright = Join-Path $WxRoot ('share\' + $port + '\copyright')
        if (Test-Path -LiteralPath $copyright -PathType Leaf) {
            Copy-Item -LiteralPath $copyright -Destination (Join-Path $licenseDir ($port + '.txt')) -Force
        } else {
            Write-Warning "License notice missing for vcpkg package $port"
        }
    }
}
# The patch updater is optional for a full ZIP/SFX build. Older/local
# checkouts may not have Install-Patch.ps1; do not fail a complete build
# just because the separate incremental-update helper is unavailable.
$updaterPath = Join-Path $packagingDir 'Install-Patch.ps1'
if (Test-Path -LiteralPath $updaterPath -PathType Leaf) {
    $stageUpdater = Join-Path $stage 'updater'
    New-Item -ItemType Directory -Force -Path $stageUpdater | Out-Null
    Copy-Required $updaterPath (Join-Path $stageUpdater 'Install-Patch.ps1')
} else {
    Write-Warning 'Optional Install-Patch.ps1 is missing. Creating the full ZIP/SFX without the in-game patch updater.'
}

# SFX artwork is embedded by WinRAR and must not enter the installed payload.
@'
SPELLCROSS RELOADED - WINDOWS X64 PORTABLE BUILD

Game:       Spellcross.exe
Map editor: editor\spellcross_map_editor.exe

1. ZIP: unpack the whole archive into a writable folder.
   SFX EXE: choose a writable installation folder in the installer.
2. Launch Spellcross.exe first. Configure your own original Spellcross
   game archives, or download CZ/EN ISO, choose a local ISO, or use a CD.
3. The game keeps new imported archives in game_data\imports\DATA-*.
4. Launch editor\spellcross_map_editor.exe. It locates that game-data folder.
5. Game and editor have SEPARATE config.ini files in their executable folders.
Cinematics: decoded directly from the original retail archives.

Original retail game archives are NOT included. Do not confuse editor's
editor\data\common.fs with the original game's COMMON.FS archive.

Requires Microsoft Visual C++ Redistributable x64 on systems without it:
https://aka.ms/vc14/vc_redist.x64.exe

Crash diagnostics: after a crash, send debug\debug.log and debug\crash-last.txt (plus
debug\crash-last.dmp if needed). The included symbols\spellcross.pdb allows the
crash report to include source file/line information when available.
Minidumps can contain private game/user data; review before sharing.

Before publishing, verify the package on a clean Windows machine.
'@ | Set-Content -LiteralPath (Join-Path $stage 'readme-first.txt') -Encoding UTF8
# Normalize only our freshly staged Windows distribution, not the source tree
# or any existing installation. Use a temporary name for case-only renames.
$stageFullPath = (Resolve-Path -LiteralPath $stage).Path
foreach ($item in (Get-ChildItem -LiteralPath $stageFullPath -Recurse -Force | Sort-Object { $_.FullName.Length } -Descending)) {
    if ((Split-Path -Parent $item.FullName) -eq $stageFullPath -and $item.Name -ceq 'Spellcross.exe') { continue }
    $lower = $item.Name.ToLowerInvariant()
    if ($item.Name -ceq $lower) { continue }
    $parent = Split-Path -Parent $item.FullName
    $temporary = '.case-' + [guid]::NewGuid().ToString('N')
    Rename-Item -LiteralPath $item.FullName -NewName $temporary -ErrorAction Stop
    Rename-Item -LiteralPath (Join-Path $parent $temporary) -NewName $lower -ErrorAction Stop
}
if (-not (Get-ChildItem -LiteralPath $stageFullPath -File | Where-Object { $_.Name -ceq 'Spellcross.exe' })) { throw 'Incorrect game executable casing in staged package.' }

# Optional delta assets from the *previous verified release staging folder*.
# The new build always remains a complete, standalone portable distribution.
if ([bool]$PreviousStageDirectory -ne [bool]$PreviousVersion) {
    throw 'Use -PreviousStageDirectory and -PreviousVersion together to generate patch assets.'
}
if ($PreviousStageDirectory) {
    $patchScript = Join-Path $packagingDir 'New-Patch.ps1'
    if (-not (Test-Path -LiteralPath $patchScript -PathType Leaf)) {
        throw 'Delta patch generation requires packaging\New-Patch.ps1, which is missing. Run without -PreviousStageDirectory and -PreviousVersion to create a full ZIP/SFX.'
    }
    & $patchScript `
        -PreviousDirectory $PreviousStageDirectory `
        -CurrentDirectory $stage `
        -FromVersion $PreviousVersion `
        -ToVersion $packageVersion `
        -OutputDirectory $OutputDirectory
}
if (-not $NoZip) {
    # Stable asset name for GitHub Releases. Build folders retain timestamps
    # for troubleshooting, but the ZIP itself contains files at its root.
    $zip = Join-Path $OutputDirectory ("Spellcross_Reloaded_v$packageVersion.zip")
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -CompressionLevel Optimal -Force
    Write-Host "Package created: $zip" -ForegroundColor Green
}
# Build a graphical, install-to-user-chosen-folder WinRAR SFX from the SAME
# staged contents as the ZIP. Keep the file layout flat (Spellcross.exe at root)
# to avoid broken shortcuts or creating a nested version directory.
if ($winrarExe) {
    $sfx = Join-Path $OutputDirectory ("Spellcross_Reloaded_v$packageVersion.exe")
    $id = [Guid]::NewGuid().ToString('N')
    # Build under a normal versioned filename in an isolated work directory.
    # Publish to dist only after WinRAR has finished and the EXE was checked.
    $sfxWorkDir = Join-Path $OutputDirectory ("Spellcross-SFX-Work-$id")
    New-Item -ItemType Directory -Path $sfxWorkDir -Force | Out-Null
    $temporarySfx = Join-Path $sfxWorkDir ("Spellcross_Reloaded_v$packageVersion.exe")
    $sfxScript = Join-Path ([System.IO.Path]::GetTempPath()) ("spellcross-sfx-$id.txt")

    # No Silent or TempMode: the user sees the folder selection dialog and
    # the game remains installed there. SavePath remembers custom destinations
    # across versions because the default Path does not contain the version.
    $sfxOptions = @"
;The comment below contains SFX script commands
Path=%USERPROFILE%\Games\Spellcross Reloaded
SavePath
Title=Spellcross Reloaded v$packageVersion
Text
{
Spellcross Reloaded v$packageVersion

Select the installation folder and click Install.
The game and the standalone map editor will be extracted together.
Original commercial Spellcross game data is not included.
}
Overwrite=1
Delete=SOURCE-CODE.zip
Delete=BUILD-INFO.txt
Delete=AUTHORS.md
Delete=CHANGES.md
Delete=LICENSING.md
Delete=NOTICE.md
Delete=THIRD_PARTY_NOTICES.md
Delete=SOURCE-AND-RELINKING.txt
Delete=LICENSE-Reloaded.txt
Delete=LICENSE-Map-Editor.txt
Delete=README-FIRST.txt
Delete=setup\spellcross_reloaded.ico
Delete=setup\spellcross_sfx_logo.png
Delete=setup\spellcross_sfx_logo_hd.png
Shortcut=D,Spellcross.exe,,Spellcross Reloaded,Spellcross Reloaded
"@
    try {
        # ASCII is intentional: SFX config commands and displayed text here
        # are ASCII-only, so no BOM/codepage ambiguity with WinRAR.
        [System.IO.File]::WriteAllText($sfxScript, $sfxOptions,
            [System.Text.Encoding]::ASCII)
        Write-Host "Creating SFX installer: $sfx"
        # IMPORTANT: WinRAR.exe is a GUI application. Calling it with '&' may
        # return to PowerShell before the SFX has finished being written.
        # Start-Process -Wait waits for WinRAR and its child processes; only
        # after that may we validate, move or delete the temporary archive.
        # Quote switch values and the output path explicitly: paths can contain
        # spaces (e.g. C:\Program Files or the user's repository directory).
        $rarArguments = @(
            'a', '-cfg-', '-r', '-y', '-m5', '-sfxDefault.SFX',
            ('-iimg"{0}"' -f $sfxLogo),
            ('-iimg"{0}"' -f $sfxLogoHd),
            ('-iicon"{0}"' -f $sfxIcon),
            ('-z"{0}"' -f $sfxScript),
            ('"{0}"' -f $temporarySfx), '*'
        ) -join ' '
        Write-Host 'Waiting for WinRAR to finish creating the SFX archive...'
        Write-Verbose ("WinRAR: {0} {1}" -f $winrarExe, $rarArguments)
        $rarProcess = Start-Process -FilePath $winrarExe -WorkingDirectory $stage `
            -ArgumentList $rarArguments -PassThru -Wait
        if ($rarProcess.ExitCode -ne 0) {
            throw "WinRAR SFX creation failed (exit code $($rarProcess.ExitCode))."
        }
        if (-not (Test-Path -LiteralPath $temporarySfx -PathType Leaf)) {
            $producedFiles = @(Get-ChildItem -LiteralPath $sfxWorkDir -File |
                Select-Object -ExpandProperty Name) -join ', '
            throw "WinRAR exited with code 0 but no SFX EXE was found at $temporarySfx. Files found in work directory: $producedFiles"
        }
        # Validate that the output is an actual Windows executable before publishing.
        $stream = [System.IO.File]::OpenRead($temporarySfx)
        try {
            $signature = New-Object byte[] 2
            if ($stream.Read($signature, 0, 2) -ne 2 -or
                $signature[0] -ne 0x4D -or $signature[1] -ne 0x5A) {
                throw "WinRAR output is not an EXE: $temporarySfx"
            }
        } finally {
            $stream.Dispose()
        }
        Move-Item -LiteralPath $temporarySfx -Destination $sfx -Force
        Write-Host "SFX installer created: $sfx" -ForegroundColor Green
    } finally {
        Remove-Item -LiteralPath $sfxScript -Force -ErrorAction SilentlyContinue
        # Safe now: Start-Process -Wait finished before this cleanup.
        Remove-Item -LiteralPath $sfxWorkDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
Write-Host "Staged release: $stage; copied $($copiedDlls.Count) distinct DLLs." -ForegroundColor Green
if ($PruneOldBuilds) {
    # Keep the latest three staging folders when the optional cleanup helper
    # exists. A missing helper must not invalidate completed ZIP/SFX output.
    $cleanupScript = Join-Path $packagingDir 'Clean-OldBuilds.ps1'
    if (Test-Path -LiteralPath $cleanupScript -PathType Leaf) {
        & $cleanupScript -DistDirectory $OutputDirectory -Keep 3 -Apply
    } else {
        Write-Warning 'Optional Clean-OldBuilds.ps1 is missing; generated ZIP/SFX files are preserved, and old staging folders were not pruned.'
    }
}
} finally {
    if ($sourceOverrideApplied) {
        [IO.File]::WriteAllBytes($versionHeader, $originalHeaderBytes)
        [IO.File]::WriteAllBytes($resourceFile, $originalResourceBytes)
        Write-Host 'Original app_version.h and resources.rc restored (no version commit).' -ForegroundColor Green
    }
}
