[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$ShortcutsConfig,
    [string]$ConnectionConfig,
    [string]$VidPid,
    [string]$UsbLocation,
    [string]$Python = 'py.exe',
    [switch]$PrepareOnly,
    [switch]$UseProtectedSensorLogs
)

$ErrorActionPreference = 'Stop'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$taskName = "PC Smart Dashboard ($($identity.User.Value))"
$root = Join-Path $env:LOCALAPPDATA 'PCSmartDashboard'
$operation = if ($PrepareOnly) { 'Prepare the persistent installation' } else { 'Install and register the logon task' }
if (-not $PSCmdlet.ShouldProcess($root, $operation)) { return }

$configDir = Join-Path $root 'config'
$shortcuts = Join-Path $configDir 'shortcuts.local.json'
$connection = Join-Path $configDir 'dashboard.local.json'
if (-not (Test-Path -LiteralPath $shortcuts -PathType Leaf) -and -not $ShortcutsConfig) {
    throw 'Specify -ShortcutsConfig on the first installation.'
}
if (-not (Test-Path -LiteralPath $connection -PathType Leaf) -and
    -not $ConnectionConfig -and (-not $VidPid -or -not $UsbLocation)) {
    throw 'Specify -ConnectionConfig or both -VidPid and -UsbLocation on the first installation.'
}

# A different source hash gets a separate installation even while the previous monitor runs.
$files = @('monitor.py', 'hardware_sensors.py', 'shortcut_link.py', 'shortcuts.py', 'requirements.txt')
$hashes = foreach ($file in $files) {
    (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file) -Algorithm SHA256).Hash
}
$hasher = [Security.Cryptography.SHA256]::Create()
try {
    $digest = $hasher.ComputeHash([Text.Encoding]::ASCII.GetBytes(($hashes -join '')))
} finally {
    $hasher.Dispose()
}
$version = [BitConverter]::ToString($digest).Replace('-', '').Substring(0, 20)
$app = Join-Path (Join-Path $root 'app') $version
$venv = Join-Path $app '.venv'
$pythonConsole = Join-Path $venv 'Scripts\python.exe'
$pythonWindowless = Join-Path $venv 'Scripts\pythonw.exe'
$program = Join-Path $app 'monitor.py'
$ready = Join-Path $app '.ready'
if (-not (Test-Path -LiteralPath $ready) -or
    -not (Test-Path -LiteralPath $pythonWindowless -PathType Leaf)) {
    New-Item -Path $app -ItemType Directory -Force | Out-Null
    foreach ($file in $files) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $app -Force
    }
    if ($Python -eq 'py.exe') {
        & $Python -3.12 -m venv $venv
    } else {
        & $Python -m venv $venv
    }
    if ($LASTEXITCODE) { throw 'Creating the Python environment failed.' }
    & $pythonConsole -m pip install -r (Join-Path $app 'requirements.txt') | Out-Host
    if ($LASTEXITCODE) { throw 'Installing Python dependencies failed.' }
    New-Item -Path $ready -ItemType File -Force | Out-Null
}

# Validate first-install inputs before copying. Existing files are read in place.
$stage = Join-Path $root ('setup-' + [Guid]::NewGuid().ToString('N'))
New-Item -Path $stage -ItemType Directory | Out-Null
try {
    $checkShortcuts = $shortcuts
    $checkConnection = $connection
    if (-not (Test-Path -LiteralPath $shortcuts -PathType Leaf)) {
        $checkShortcuts = (Resolve-Path -LiteralPath $ShortcutsConfig -ErrorAction Stop).Path
    }
    if (-not (Test-Path -LiteralPath $connection -PathType Leaf)) {
        if ($ConnectionConfig) {
            $checkConnection = (Resolve-Path -LiteralPath $ConnectionConfig -ErrorAction Stop).Path
        } else {
            $checkConnection = Join-Path $stage 'dashboard.local.json'
            & $pythonConsole $program --usb-location $VidPid $UsbLocation --config $checkConnection --save-config | Out-Host
            if ($LASTEXITCODE) { throw 'Creating the USB location configuration failed.' }
        }
    }
    & $pythonConsole $program --config $checkConnection --shortcuts $checkShortcuts --check-config
    if ($LASTEXITCODE) { throw 'Configuration validation failed.' }
    $locationConfig = Get-Content -Raw -Encoding UTF8 -LiteralPath $checkConnection | ConvertFrom-Json
    if (-not $locationConfig.usb_location) { throw 'The logon task requires a USB location configuration.' }

    New-Item -Path $configDir -ItemType Directory -Force | Out-Null
    if ($checkShortcuts -ne $shortcuts) { [IO.File]::Copy($checkShortcuts, $shortcuts, $false) }
    if ($checkConnection -ne $connection) { [IO.File]::Copy($checkConnection, $connection, $false) }
} finally {
    $generated = Join-Path $stage 'dashboard.local.json'
    if (Test-Path -LiteralPath $generated -PathType Leaf) { Remove-Item -LiteralPath $generated }
    Remove-Item -LiteralPath $stage
}

$log = Join-Path $root 'monitor.log'
$arguments = '"{0}" --config "{1}" --shortcuts "{2}" --log "{3}"' -f $program, $connection, $shortcuts, $log
if ($UseProtectedSensorLogs) { $arguments += ' --protected-sensor-logs' }
$action = New-ScheduledTaskAction -Execute $pythonWindowless -Argument $arguments -WorkingDirectory $app
$logonTrigger = New-ScheduledTaskTrigger -AtLogOn -User $identity.Name
# Task Scheduler can record an action's nonzero exit without retrying the task.
# This trigger also recovers an exited monitor while IgnoreNew protects the live one.
$recoveryTrigger = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(1) -RepetitionInterval (New-TimeSpan -Minutes 1)
$recoveryTrigger.Repetition.StopAtDurationEnd = $false
$principal = New-ScheduledTaskPrincipal -UserId $identity.User.Value -LogonType Interactive -RunLevel Limited
$settingsArgs = @{
    MultipleInstances = 'IgnoreNew'
    StartWhenAvailable = $true
    AllowStartIfOnBatteries = $true
    DontStopIfGoingOnBatteries = $true
    ExecutionTimeLimit = [TimeSpan]::Zero
    RestartCount = 10
    RestartInterval = New-TimeSpan -Minutes 1
}
$settings = New-ScheduledTaskSettingsSet @settingsArgs
$definition = New-ScheduledTask -Action $action -Trigger @($logonTrigger, $recoveryTrigger) -Principal $principal -Settings $settings
if ($PrepareOnly) {
    Write-Host "Prepared $app. No task registered."
    return $definition
}
Register-ScheduledTask -TaskName $taskName -InputObject $definition -Force
