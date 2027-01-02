# Starts the local test environment (local/compose.yml) from the checked-out sources. Windows PowerShell or
# PowerShell 7, with Docker Desktop running. Not part of any release.
#
#   .\local\start.ps1              build what changed and start; then open http://localhost:8080
#   .\local\start.ps1 -Compiler    also the game code compiler (large image; the first build takes long)
#   .\local\start.ps1 -NoBuild     start the images built last time
param(
    [switch]$Compiler,
    [switch]$NoBuild
)
$ErrorActionPreference = "Stop"
$compose = Join-Path $PSScriptRoot "compose.yml"

$arguments = @("compose", "-f", $compose)
if ($Compiler) {
    # A new shared secret for this run (the compiler refuses one shorter than 32 characters).
    $bytes = New-Object byte[] 32
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    $env:COMPILER_SECRET = ([System.BitConverter]::ToString($bytes) -replace "-", "").ToLower()
    $env:COMPILER_URL = "http://compiler:2581"
    $arguments += @("--profile", "compiler")
} else {
    $env:COMPILER_SECRET = ""
    $env:COMPILER_URL = ""
}
$arguments += @("up", "-d")
if (-not $NoBuild) { $arguments += "--build" }

& docker @arguments
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host ""
Write-Host "Verteron runs at http://localhost:8080 (sign in with any email address)."
Write-Host "Logs: docker compose -f local/compose.yml logs -f app    Stop: docker compose -f local/compose.yml down"
