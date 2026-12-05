# Assemble the SkyCut release zip from a built bridge.
# Usage: pwsh .github/package.ps1 -BuildDir camera-cut-bridge/build -Version 1.1
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$Config = "Release",
    [string]$OutDir = "dist"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path (Resolve-Path $BuildDir) $Config
$name = "skycut-$Version"
$out = [System.IO.Path]::GetFullPath((Join-Path $root $OutDir))
$stage = Join-Path $out $name
$zip = Join-Path $out "$name.zip"

if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }

function Copy-Into {
    param([string]$Dest, [string[]]$Paths)
    $target = Join-Path $stage $Dest
    New-Item -ItemType Directory -Force -Path $target | Out-Null
    foreach ($p in $Paths) {
        $src = Join-Path $root $p
        if (-not (Test-Path -LiteralPath $src)) { throw "Missing release input: $p" }
        Copy-Item -LiteralPath $src -Destination $target -Recurse -Force
    }
}

# Corel macros and workspace
Copy-Into "." @("SKYCut.gms", "SKYMark.gms", "SKYSet.gms", "cutbar8.cdws")
# Vendor files, used as -RepoMch by install.ps1
Copy-Into "CameraCut" @("CameraCut/CameraCut.exe", "CameraCut/CameraCutMch.exe", "CameraCut/CameraCut.cfg", "CameraCut/default.fil")
# Bridge: install.ps1 looks for patchers in ..\tools\
Copy-Into "camera-cut-bridge/install" @("camera-cut-bridge/install/install.ps1", "camera-cut-bridge/install/uninstall.ps1")
Copy-Into "camera-cut-bridge/tools" @("camera-cut-bridge/tools/patch_mch_manifest.py", "camera-cut-bridge/tools/patch_mch_guides_scoped.py", "camera-cut-bridge/tools/plt_guides.py")
Copy-Into "camera-cut-bridge" @("camera-cut-bridge/README.md")
Copy-Into "docs" @("docs/README.md", "docs/build-and-deployment.md", "docs/send-workflow.md", "docs/investigation-findings.md", "docs/testing.md")

$binDest = Join-Path $stage "camera-cut-bridge/bin"
New-Item -ItemType Directory -Force -Path $binDest | Out-Null
foreach ($exe in @("CameraCut.exe", "sendmsg.exe")) {
    $src = Join-Path $bin $exe
    if (-not (Test-Path -LiteralPath $src)) { throw "Missing build output: $src" }
    Copy-Item -LiteralPath $src -Destination $binDest -Force
}

$commit = (git -C $root rev-parse HEAD).Trim()
@"
SkyCut $Version
Commit: $commit

Install (elevated PowerShell, from camera-cut-bridge\):

  powershell -ExecutionPolicy Bypass -File install\install.ps1 -BridgeExe .\bin\CameraCut.exe -RepoMch ..\CameraCut -PreserveGuides

Needs Python 3 for the install-time patchers. Back up C:\Program Files\CameraCut
first. See docs\build-and-deployment.md for details and rollback.
"@ | Set-Content -LiteralPath (Join-Path $stage "INSTALL.txt") -Encoding UTF8

$hashes = Get-ChildItem -LiteralPath $stage -Recurse -File |
    Where-Object { $_.Extension -in ".exe", ".gms", ".cdws", ".py", ".ps1" } |
    ForEach-Object {
        $rel = [System.IO.Path]::GetRelativePath($stage, $_.FullName).Replace('\', '/')
        "{0}  {1}" -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLower(), $rel
    }
$hashes | Set-Content -LiteralPath (Join-Path $stage "SHA256SUMS.txt") -Encoding ASCII

Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Wrote $zip"
if ($env:GITHUB_OUTPUT) { "zip=$zip" | Add-Content -LiteralPath $env:GITHUB_OUTPUT }
