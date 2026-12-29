<#
.SYNOPSIS
    Signs and verifies DrumBlend Windows binaries and Inno Setup installers using a PFX certificate.
.DESCRIPTION
    Used by GitHub Actions (.github/workflows/build.yml, studio-release.yml) and local release builds.
    Reads WIN_CERT_PFX_BASE64 and WIN_CERT_PASSWORD from environment variables (or explicit -PfxPath/-Password),
    signs all existing target files with SHA-256 + RFC 3161 DigiCert timestamp, and verifies every signature
    with `signtool verify /pa`. Always cleans up temporary PFX files in a finally block.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string[]]$Files,

    [switch]$RequireSigning,

    [string]$TimestampUrl = "http://timestamp.digicert.com",

    [string]$PfxPath = "",

    [string]$Password = ""
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true

$existingFiles = @()
foreach ($pattern in $Files) {
    if (Test-Path $pattern) {
        $existingFiles += (Get-Item $pattern | Select-Object -ExpandProperty FullName)
    }
}

if ($existingFiles.Count -eq 0) {
    throw "sign_windows.ps1: none of the requested files exist: $($Files -join ', ')"
}

$tempPfx = ""
$resolvedPfx = $PfxPath
$resolvedPassword = if (-not [string]::IsNullOrEmpty($Password)) { $Password } else { $env:WIN_CERT_PASSWORD }

if ([string]::IsNullOrEmpty($resolvedPfx) -and -not [string]::IsNullOrEmpty($env:WIN_CERT_PFX_BASE64)) {
    $tempBase = if (-not [string]::IsNullOrEmpty($env:RUNNER_TEMP)) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
    $tempPfx = Join-Path $tempBase ("drumblend-codesign-" + [guid]::NewGuid().ToString("N") + ".pfx")
    $resolvedPfx = $tempPfx
}

$canSign = (-not [string]::IsNullOrEmpty($resolvedPfx)) -and (-not [string]::IsNullOrEmpty($resolvedPassword))
if (-not $canSign) {
    if ($RequireSigning) {
        throw "Windows Authenticode signing is required, but neither PFX credentials (WIN_CERT_PFX_BASE64 + WIN_CERT_PASSWORD) nor Azure Trusted Signing were configured."
    }
    Write-Output "::warning::Windows PFX code signing skipped (WIN_CERT_PFX_BASE64 / WIN_CERT_PASSWORD not set); binaries remain unsigned."
    exit 0
}

try {
    if (-not [string]::IsNullOrEmpty($tempPfx)) {
        $cleanB64 = $env:WIN_CERT_PFX_BASE64 -replace '\s', ''
        [IO.File]::WriteAllBytes($tempPfx, [Convert]::FromBase64String($cleanB64))
    }

    foreach ($file in $existingFiles) {
        Write-Output "Signing $file ..."
        signtool sign /fd SHA256 /tr $TimestampUrl /td SHA256 /f $resolvedPfx /p $resolvedPassword $file
        Write-Output "Verifying signature on $file ..."
        signtool verify /pa /v $file | Out-Null
        Write-Output "Verified OK: $file"
    }
}
finally {
    if (-not [string]::IsNullOrEmpty($tempPfx) -and (Test-Path $tempPfx)) {
        Remove-Item -Force $tempPfx
    }
}
