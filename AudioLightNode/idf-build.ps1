#Requires -Version 5.1
param(
    [Parameter(Position = 0)]
    [ValidateSet('help', 'rebuild', 'build', 'flash', 'monitor')]
    [string]$Action,

    [switch]$Release,

    [string]$Port,

    [switch]$Erase,

    [switch]$NoMonitor,

    [ValidateSet('C3-SuperMini', 'S3-Zero')]
    [string]$Target
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Show-Usage {
    Write-Host 'Usage: .\idf-build.ps1 [help]'
    Write-Host '       .\idf-build.ps1 <rebuild|build> -Target <C3-SuperMini|S3-Zero> [-Release]'
    Write-Host '       .\idf-build.ps1 flash -Target <C3-SuperMini|S3-Zero> [-Port COM#] [-Erase] [-NoMonitor] [-Release]'
    Write-Host '       .\idf-build.ps1 monitor -Target <C3-SuperMini|S3-Zero> [-Port COM#] [-Release]'
}

if (-not $Action -or $Action -eq 'help') {
    Show-Usage
    exit 0
}

if (-not $Target) {
    Write-Error '-Target is required for this action.'
    exit 1
}

function Get-EspressifSerialPort {
    $devices = Get-CimInstance -ClassName Win32_PnPEntity -Filter "PNPClass = 'Ports'"

    foreach ($device in $devices) {
        if ($device.PNPDeviceID -notmatch '^USB\\VID_303A&' -or $device.Name -notmatch '\((COM\d+)\)') {
            continue
        }

        return $Matches[1]
    }

    return $null
}

if ($Action -in @('flash', 'monitor') -and [string]::IsNullOrWhiteSpace($Port)) {
    $Port = Get-EspressifSerialPort
    if ([string]::IsNullOrWhiteSpace($Port)) {
        Write-Error 'No Espressif USB serial device (VID_303A) with a COM port was found. Connect a device or specify -Port COM#.'
        exit 1
    }

    Write-Host "Using detected Espressif serial port $Port."
}
if ($Erase -and $Action -ne 'flash') {
    Write-Error '-Erase is only valid for flash.'
    Show-Usage
    exit 1
}
if ($NoMonitor -and $Action -ne 'flash') {
    Write-Error '-NoMonitor is only valid for flash.'
    Show-Usage
    exit 1
}
switch ($Target) {
    'C3-SuperMini' { $board = 'c3_supermini'; $chip = 'esp32c3' }
    'S3-Zero' { $board = 's3_zero'; $chip = 'esp32s3' }
}
if ([string]::IsNullOrWhiteSpace($env:IDF_PATH)) {
    Write-Error 'IDF_PATH is not set. Run this from an ESP-IDF environment.'
    exit 1
}

$buildProfile = if ($Release) { 'release' } else { 'debug' }
$preset = "$buildProfile-$board"
$buildDir = Join-Path $PSScriptRoot (Join-Path (Join-Path 'build' $buildProfile) $board)
$idfPy = Join-Path $env:IDF_PATH 'tools\idf.py'

if (-not (Test-Path -LiteralPath $idfPy)) {
    Write-Error "Unable to find idf.py at $idfPy."
    exit 1
}

Push-Location -LiteralPath $PSScriptRoot
try {
    switch ($action) {
        'rebuild' {
            if (Test-Path -LiteralPath $buildDir) {
                Remove-Item -LiteralPath $buildDir -Recurse -Force
            }
            & python $idfPy --preset $preset -D "IDF_TARGET=$chip" set-target $chip update-dependencies build
        }

        'build' {
            & python $idfPy --preset $preset build
        }

        'flash' {
            if ($Erase) {
                & python $idfPy --preset $preset -p $Port erase-flash
                if ($LASTEXITCODE -ne 0) {
                    exit $LASTEXITCODE
                }
            }

            & python $idfPy --preset $preset -p $Port flash --all
            if ($LASTEXITCODE -ne 0) {
                exit $LASTEXITCODE
            }

            if (-not $NoMonitor) {
                & python $idfPy --preset $preset -p $Port monitor
            }
        }

        'monitor' {
            & python $idfPy --preset $preset -p $Port monitor
        }
    }
    exit $LASTEXITCODE
}
finally {
    Pop-Location
}
