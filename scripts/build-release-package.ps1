<#
.SYNOPSIS
    Assembles a complete, self-contained, clean-room release package for Majistic Recomp.
.PARAMETER Version
    The release version tag (defaults to 0.1.0).
.PARAMETER CreateZip
    Whether to create a compressed .zip archive of the release package.
#>
param(
    [string]$Version = "0.1.6",
    [switch]$CreateZip = $true
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$releaseDir = Join-Path $root "release-v$Version"
$zipPath = Join-Path $root "Majistic-Recomp-v$Version-Windows-x64.zip"

Write-Host "============================================================"
Write-Host "Creating Majistic Recomp Release Package: v$Version"
Write-Host "Destination: $releaseDir"
Write-Host "============================================================"

# Ensure release dir is fresh
if (Test-Path $releaseDir) {
    Write-Host "Removing previous release folder: $releaseDir..."
    Remove-Item -Path $releaseDir -Recurse -Force
}
New-Item -ItemType Directory -Path $releaseDir -Force | Out-Null

# 1. Copy Majistic Launcher.exe
$launcherExe = Join-Path $root 'Majistic Launcher.exe'
if (-not (Test-Path $launcherExe)) {
    throw "Launcher executable not found at $launcherExe. Please build it first."
}
Copy-Item $launcherExe (Join-Path $releaseDir 'Majistic Launcher.exe') -Force
Write-Host "[1/7] Copied Majistic Launcher.exe"

# 2. Copy scripts
$destScripts = Join-Path $releaseDir 'scripts'
New-Item -ItemType Directory -Path $destScripts -Force | Out-Null
$scriptFiles = @(
    'build-launcher-usa.ps1',
    'build-usa.ps1',
    'diagnostics-common.ps1',
    'extract-iso.ps1',
    'generate-icons.ps1',
    'run-usa.ps1',
    'unpack-xex-usa.ps1',
    'vs-env.ps1'
)
foreach ($s in $scriptFiles) {
    $src = Join-Path $root "scripts\$s"
    if (Test-Path $src) {
        Copy-Item $src (Join-Path $destScripts $s) -Force
    }
}
Write-Host "[2/7] Copied core scripts"

# 3. Copy tools/sdk/win-amd64 (precompiled SDK)
$destSdk = Join-Path $releaseDir 'tools\sdk\win-amd64'
New-Item -ItemType Directory -Path $destSdk -Force | Out-Null
$srcSdk = Join-Path $root 'tools\sdk\win-amd64'
Copy-Item "$srcSdk\*" $destSdk -Recurse -Force
Write-Host "[3/7] Copied tools/sdk/win-amd64"

# 4. Copy prototype-usa (excluding build cache 'out' and 'private')
$destProto = Join-Path $releaseDir 'prototype-usa'
New-Item -ItemType Directory -Path $destProto -Force | Out-Null
$srcProto = Join-Path $root 'prototype-usa'
Get-ChildItem -Path $srcProto -Exclude 'out', 'private' | ForEach-Object {
    Copy-Item $_.FullName (Join-Path $destProto $_.Name) -Recurse -Force
}
Remove-Item -Path (Join-Path $destProto 'private') -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "[4/7] Copied prototype-usa (source & manifest)"

# 4b. Copy prototype (PAL, excluding build cache 'out' and 'private')
$destPalProto = Join-Path $releaseDir 'prototype'
New-Item -ItemType Directory -Path $destPalProto -Force | Out-Null
$srcPalProto = Join-Path $root 'prototype'
Get-ChildItem -Path $srcPalProto -Exclude 'out', 'private' | ForEach-Object {
    Copy-Item $_.FullName (Join-Path $destPalProto $_.Name) -Recurse -Force
}
Remove-Item -Path (Join-Path $destPalProto 'private') -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "[4b/7] Copied prototype (PAL source & manifest)"

# 4c. Copy shared unified source
$destSrc = Join-Path $releaseDir 'src'
New-Item -ItemType Directory -Path $destSrc -Force | Out-Null
Copy-Item (Join-Path $root 'src\*') $destSrc -Recurse -Force
Write-Host "[4c/7] Copied shared unified source (src/)"

# 5. Copy branding & licenses
$destBranding = Join-Path $releaseDir 'branding'
New-Item -ItemType Directory -Path $destBranding -Force | Out-Null
Copy-Item (Join-Path $root 'branding\majistic_logo.png') (Join-Path $destBranding 'majistic_logo.png') -Force
Copy-Item (Join-Path $root 'branding\majistic_icon.png') (Join-Path $destBranding 'majistic_icon.png') -Force
if (Test-Path (Join-Path $root 'branding\majistic_icon.ico')) {
    Copy-Item (Join-Path $root 'branding\majistic_icon.ico') (Join-Path $destBranding 'majistic_icon.ico') -Force
}

$destLicenses = Join-Path $releaseDir 'LICENSES'
New-Item -ItemType Directory -Path $destLicenses -Force | Out-Null
Copy-Item (Join-Path $root 'LICENSES\*') $destLicenses -Recurse -Force
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $releaseDir 'LICENSE') -Force
Copy-Item (Join-Path $root 'README.md') (Join-Path $releaseDir 'README.md') -Force
Write-Host "[5/7] Copied branding, LICENSE, and README.md"

# 5b. Copy Clean-Room shader prebuild manifest (.xpl + shader_recipes.json)
$srcPrebuild = Join-Path $root 'launcher\resources\prebuild'
$xplManifest = Join-Path $srcPrebuild '4E4D0816.fbo.vk.xpl'
$recipesManifest = Join-Path $srcPrebuild 'shader_recipes.json'
if (-not (Test-Path $xplManifest) -or -not (Test-Path $recipesManifest)) {
    throw "Clean-Room prebuild manifest files (4E4D0816.fbo.vk.xpl / shader_recipes.json) not found in $srcPrebuild."
}
$destPrebuild = Join-Path $releaseDir 'launcher\resources\prebuild'
New-Item -ItemType Directory -Path $destPrebuild -Force | Out-Null
Copy-Item $xplManifest (Join-Path $destPrebuild '4E4D0816.fbo.vk.xpl') -Force
Copy-Item $recipesManifest (Join-Path $destPrebuild 'shader_recipes.json') -Force
Write-Host "[5b/7] Copied Clean-Room shader prebuild manifest (4E4D0816.fbo.vk.xpl + shader_recipes.json)"

# 5c. Copy built-in HD Button Prompt texture packs (Kenney.nl CC0)
$srcTexPacks = Join-Path $root 'texture-packs'
if (Test-Path $srcTexPacks) {
    $destTexPacks = Join-Path $releaseDir 'texture-packs'
    New-Item -ItemType Directory -Path $destTexPacks -Force | Out-Null
    Copy-Item "$srcTexPacks\*" $destTexPacks -Recurse -Force
    Get-ChildItem -Path $destTexPacks -Recurse -Filter 'pack-manifest.json' -File -ErrorAction SilentlyContinue | Remove-Item -Force
    Write-Host "[5c/7] Copied HD Button Prompt texture packs (texture-packs/)"
}

# 6. Deploy precompiled game binary, runtime DLLs, and game-data template
$destGameData = Join-Path $releaseDir 'game-data'
$destBin = Join-Path $destGameData 'bin'
$destUnpacked = Join-Path $destGameData 'unpacked'
New-Item -ItemType Directory -Path $destGameData, $destBin, $destUnpacked -Force | Out-Null

$srcBin = Join-Path $root 'game-data\bin'
$srcPalExe = Join-Path $root 'prototype\out\build\win-amd64-release\majin.exe'
$srcUsaExe = Join-Path $root 'prototype-usa\out\build\win-amd64-release\majin.exe'

# Copy edition-specific binaries
if (Test-Path $srcPalExe) {
    Copy-Item $srcPalExe (Join-Path $destBin 'majin-pal.exe') -Force
} elseif (Test-Path (Join-Path $srcBin 'majin-pal.exe')) {
    Copy-Item (Join-Path $srcBin 'majin-pal.exe') (Join-Path $destBin 'majin-pal.exe') -Force
}

if (Test-Path $srcUsaExe) {
    Copy-Item $srcUsaExe (Join-Path $destBin 'majin-usa.exe') -Force
} elseif (Test-Path (Join-Path $srcBin 'majin-usa.exe')) {
    Copy-Item (Join-Path $srcBin 'majin-usa.exe') (Join-Path $destBin 'majin-usa.exe') -Force
}

# Deploy default majin.exe
$exeSource = if (Test-Path (Join-Path $destBin 'majin-pal.exe')) {
    Join-Path $destBin 'majin-pal.exe'
} elseif (Test-Path (Join-Path $destBin 'majin-usa.exe')) {
    Join-Path $destBin 'majin-usa.exe'
} elseif (Test-Path (Join-Path $srcBin 'majin.exe')) {
    Join-Path $srcBin 'majin.exe'
} else {
    $null
}

if ($exeSource) {
    Copy-Item $exeSource (Join-Path $destBin 'majin.exe') -Force
    $exeSize = (Get-Item (Join-Path $destBin 'majin.exe')).Length / 1MB
    Write-Host ("[6/7] Copied precompiled majin.exe ({0:N1} MB), majin-pal.exe, and majin-usa.exe" -f $exeSize)
} else {
    Write-Warning "majin.exe not found! Please build it before packaging."
}

# Copy runtime DLLs to game-data/bin
$runtimeDll = if (Test-Path (Join-Path $srcBin 'rexruntime.dll')) {
    Join-Path $srcBin 'rexruntime.dll'
} else {
    Join-Path $root 'tools\sdk\win-amd64\bin\rexruntime.dll'
}
$gpuDll = if (Test-Path (Join-Path $srcBin 'rexgpu-xenos.dll')) {
    Join-Path $srcBin 'rexgpu-xenos.dll'
} else {
    Join-Path $root 'tools\sdk\win-amd64\bin\rexgpu-xenos.dll'
}
if (Test-Path $runtimeDll) { Copy-Item $runtimeDll $destBin -Force }
if (Test-Path $gpuDll) { Copy-Item $gpuDll $destBin -Force }

$readmeText = @"
Majistic Recomp - Game Data Directory
====================================
This directory contains the game executable and your extracted game assets.
Use 'Majistic Launcher.exe' (in the Setup & Build tab) to automatically
extract your legally owned Xbox 360 ISO image of Majin and the Forsaken Kingdom.

Structure:
- game-data/bin/        -> Native game executable (majin.exe) and runtime DLLs
- game-data/unpacked/   -> Decrypted executable image (loaded-image.bin)
- game-data/runtime/    -> Save profiles (saves/), cache, and logs
"@
Set-Content -Path (Join-Path $destGameData 'README.txt') -Value $readmeText -Encoding UTF8
Write-Host "[6/7] Initialized game-data/ with precompiled binary and runtime DLLs"

# Security & Copyright Verification Gate:
# Strictly verify that NO original/proprietary game assets exist anywhere in the release folder.
Write-Host "Verifying release package compliance (zero-asset policy)..."
$prohibitedPatterns = @('*.iso', '*.xex', '*.cpk', '*.bik', '*.csb', '*.xma', 'loaded-image.bin', '*.xsh', '*.vkpc')
$violations = Get-ChildItem -Path $releaseDir -Recurse -Include $prohibitedPatterns -File -ErrorAction SilentlyContinue
if ($violations) {
    Remove-Item -Path $releaseDir -Recurse -Force
    throw "SECURITY ABORT: Proprietary game files found in release directory! Aborting release generation:`n$($violations.FullName -join "`n")"
}
Write-Host "Verification PASSED: 100% clean-room package confirmed (Zero original game assets present)."

# Purge any residual debug captures, screenshots, reports, or launcher logs from release distribution
Get-ChildItem -Path $releaseDir -Recurse -Include 'capture_*.bmp', 'launcher-debug.log', 'launcher-chromium.log', 'Majistic Launcher (Dev).exe' -File -ErrorAction SilentlyContinue | Remove-Item -Force
Get-ChildItem -Path $releaseDir -Recurse -Filter 'reports' -Directory -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force


# 7. Create ZIP archive if requested
if ($CreateZip) {
    if (Test-Path $zipPath) {
        Remove-Item $zipPath -Force
    }
    Write-Host "[7/7] Compressing into $zipPath..."
    Compress-Archive -Path "$releaseDir\*" -DestinationPath $zipPath -CompressionLevel Optimal
    $zipSize = (Get-Item $zipPath).Length / 1MB
    $msg = "Created archive: {0} ({1:N1} MB)" -f $zipPath, $zipSize
    Write-Host $msg

    # Sign archive with minisign for Tauri auto-updater and generate latest.json (Strictly UTF-8 without BOM)
    $keyPath = Join-Path $env:USERPROFILE ".tauri\majistic-launcher.key"
    if (Test-Path $keyPath) {
        Write-Host "Signing release archive for in-app updater..."
        Push-Location (Join-Path $root 'launcher')
        try {
            $signOutput = & npm run tauri -- signer sign --private-key-path $keyPath --app-version $Version $zipPath
            $sigPath = "$zipPath.sig"
            $sig = if (Test-Path $sigPath) {
                (Get-Content -Path $sigPath -Raw).Trim()
            } else {
                $rawSig = ($signOutput | Out-String).Trim()
                $sigMatch = [regex]::Match($rawSig, '(?s)(dW50cnVzdGVkIGNvbW1lbnQ6[A-Za-z0-9+/=\r\n]+?)(?:\r?\n\r?\n|$)')
                if ($sigMatch.Success) { $sigMatch.Groups[1].Value.Trim() } else { $null }
            }
            if ($sig) {
                $cleanReinstallHeader = "[!] IMPORTANT — CLEAN REINSTALL REQUIRED:`n" +
                    "This update performs a clean installation of Majistic Recomp v$Version to avoid conflicts with older engine binaries and shader caches.`n" +
                    "- Your existing save files and achievements will be backed up and migrated automatically into the new Save Profiles folder (game-data\runtime\saves).`n" +
                    "- You will need your Xbox 360 game ISO file again after updating to re-extract assets and precompile shaders in Setup Game.`n" +
                    "- Please make sure you have your ISO available before clicking Update Now.`n`n"
                $releaseHighlights = "What's New in Majistic Recomp v$Version`:`n" +
                    "- Major Vulkan GPU performance boost: direct GPU-to-GPU color/depth/shadow resolves, dynamic UBOs, TexReq fast-paths, and 4x-to-1x clear aliasing`n" +
                    "- Graphics Presets (Native / Medium / High / Ultra), Optical Bokeh Depth of Field, Fog & Bloom Intensity sliders, wide-FOV frustum fix, and open-world Draw Distance streaming upgrades`n" +
                    "- Vulkan Shadow upgrades (PCF filtering, Receiver Plane Bias, Two-Sided casters, cascade snapping, uniform cascade derivatives) + Foliage Alpha Cutout modes and Tepeu Ambient VFX / Tyndall toggles`n" +
                    "- HD Button Prompts (Kenney.nl CC0) with Xbox HD, PlayStation HD, and PC Keyboard & Mouse packs + real-time hot-swapping in Launcher and In-Game ImGui`n" +
                    "- Redesigned Launcher UI/UX, step-by-step Setup Game wizard, Save Achievements viewer, Fullscreen default, and automatic PlayStation/Xbox controller & layout detection`n" +
                    "- Standardized In-Game ImGui Overlay (Rubik + Solar Icons, fullscreen/windowed toggle, live FPS counter, live Render Scale & FPS limit, Start+Select gamepad toggle, full gamepad navigation)`n" +
                    "- Expanded Clean-Room Vulkan shader precompilation to 396 pipelines (261 recipes, full USA & PAL parity) and native Majistic icon for majin.exe"
                $latestJson = [ordered]@{
                    version = $Version
                    notes = ($cleanReinstallHeader + $releaseHighlights)
                    pub_date = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
                    platforms = @{
                        "windows-x86_64" = @{
                            signature = $sig
                            url = "https://github.com/kelvynzucco/majistic-recomp/releases/download/v$Version/Majistic-Recomp-v$Version-Windows-x64.zip"
                        }
                    }
                } | ConvertTo-Json -Depth 5
                $latestJsonPath = Join-Path $root 'latest.json'
                $utf8NoBom = [System.Text.UTF8Encoding]::new($false)
                [System.IO.File]::WriteAllText($latestJsonPath, $latestJson, $utf8NoBom)
                Write-Host "Generated latest.json (UTF-8 without BOM) pointing to unified package ($latestJsonPath)"
            } else {
                Write-Warning "Could not extract signature from output: $rawSig"
            }
        } finally {
            Pop-Location
        }
    }
}

Write-Host @"
============================================================
SUCCESS: Release v$Version generated!
Folder:  $releaseDir
Archive: $zipPath

You can test 'Majistic Launcher.exe' inside '$releaseDir'.
============================================================
"@
