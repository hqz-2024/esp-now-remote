param(
    [ValidateSet("remote", "receiver", "all")]
    [string]$Target = "all"
)

$ErrorActionPreference = "Stop"
$firmwareRoot = Split-Path -Parent $PSScriptRoot

. "$PSScriptRoot\enter-idf.ps1"

$projects = if ($Target -eq "all") {
    @("remote", "receiver")
} else {
    @($Target)
}

foreach ($project in $projects) {
    Write-Host "Building $project"
    Push-Location (Join-Path $firmwareRoot $project)
    try {
        idf.py build
        if ($LASTEXITCODE -ne 0) {
            throw "Build failed for $project"
        }
    } finally {
        Pop-Location
    }
}
