# Validates every example configuration, and optionally compiles them.
#
#   script\check_examples.ps1            # esphome config only
#   script\check_examples.ps1 -Compile   # also build the firmware (slow)

param(
    [switch]$Compile
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$examples = Get-ChildItem (Join-Path $repo 'examples') -Filter '*.yaml' | Where-Object { $_.Name -ne 'secrets.yaml' }

$failed = @()

foreach ($example in $examples) {
    Write-Host "=== $($example.Name)"

    $needsSecrets = (Select-String -Path $example.FullName -Pattern '!secret' -Quiet)
    $secretsFile = Join-Path $example.DirectoryName 'secrets.yaml'
    $createdSecrets = $false
    if ($needsSecrets -and -not (Test-Path $secretsFile)) {
        "wifi_ssid: placeholder-ssid`nwifi_password: placeholder-password" | Set-Content -Encoding ascii $secretsFile
        $createdSecrets = $true
    }

    try {
        & esphome config $example.FullName | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "config failed for $($example.Name)" }

        if ($Compile) {
            & esphome compile $example.FullName | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "compile failed for $($example.Name)" }
        }
    } catch {
        $failed += $example.Name
        Write-Host "FAILED: $($_.Exception.Message)" -ForegroundColor Red
    } finally {
        if ($createdSecrets) { Remove-Item $secretsFile -ErrorAction SilentlyContinue }
    }
}

if ($failed.Count -gt 0) {
    Write-Host "Failed examples: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}

Write-Host 'All examples are valid.' -ForegroundColor Green
