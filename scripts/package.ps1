# Makes the Windows release zip after a build (the same as the release workflow):
#   ./scripts/package.ps1 [-BuildDir build-ci] [-OutDir dist] [-Version 0.4.0]
# The third-party tools (TinyCC, Real-ESRGAN) are downloaded by scripts/fetch_tools.py into <OutDir>/thirdparty.
param(
    [string]$BuildDir = "build-ci",
    [string]$OutDir = "dist",
    [string]$Version = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$tools = Join-Path $OutDir "thirdparty"
python scripts/fetch_tools.py windows $tools
if ($LASTEXITCODE -ne 0) { throw "fetch_tools.py failed" }
python scripts/package.py windows $BuildDir $tools $OutDir $Version
if ($LASTEXITCODE -ne 0) { throw "package.py failed" }
