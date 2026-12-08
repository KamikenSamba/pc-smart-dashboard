param([string]$Zig = 'zig')

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Push-Location -LiteralPath $repo
try {
    $base = @('c++', '-target', 'x86_64-windows-gnu', '-std=c++17', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-Iinclude')
    $stubs = '-Itest/native/display_stubs'
    $arduinoJson = @('-isystem', '.pio/libdeps/esp32dev/ArduinoJson/src')
    if (-not (Test-Path -LiteralPath $arduinoJson[1])) {
        throw 'Run pio run -e esp32dev to prepare ArduinoJson before native tests.'
    }
    $gauge = $arduinoJson + @('src/dashboard_model.cpp', 'src/dashboard_pages.cpp', 'src/gauge_motion.cpp', 'src/gauge_display.cpp', 'src/shortcut_deck.cpp')
    $firmware = $gauge + @('src/main.cpp', 'src/telemetry_receiver.cpp')

    function Invoke-NativeCase([string]$Name, [string[]]$Sources, [string[]]$Modes = @()) {
        $output = Join-Path '.pio' "$Name.exe"
        & $Zig @base @Sources -o $output
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $Name ($LASTEXITCODE)" }
        & ".\$output"
        if ($LASTEXITCODE -ne 0) { throw "Test failed for $Name ($LASTEXITCODE)" }
        foreach ($mode in $Modes) {
            & ".\$output" $mode
            if ($LASTEXITCODE -ne 0) { throw "Test failed for $Name $mode ($LASTEXITCODE)" }
        }
    }

    Invoke-NativeCase 'dashboard_model_tests' ($arduinoJson + @('src/dashboard_model.cpp', 'test/native/test_dashboard_model.cpp'))
    Invoke-NativeCase 'dashboard_v1_tests' ($firmware + @($stubs, 'test/native/test_dashboard_v1.cpp')) @('restore', 'failed-save')
    Invoke-NativeCase 'shortcut_deck_tests' ($firmware + @($stubs, 'test/native/test_shortcut_deck.cpp')) @('home')
    Invoke-NativeCase 'display_power_tests' ($firmware + @($stubs, 'test/native/test_display_power.cpp')) @('manual')
    Invoke-NativeCase 'gauge_motion_tests' @('src/gauge_motion.cpp', 'test/native/test_gauge_motion.cpp')
    Invoke-NativeCase 'gauge_startup_tests' ($firmware + @($stubs, 'test/native/test_gauge_startup.cpp')) @('idle')
    Invoke-NativeCase 'gauge_display_tests' ($gauge + @($stubs, '-DDASHBOARD_DIAGNOSTICS', '-DDASHBOARD_DISABLE_STARTUP', 'test/native/test_gauge_display.cpp')) @('direct')
    Invoke-NativeCase 'dashboard_display_tests' ($arduinoJson + @($stubs, 'src/dashboard_display.cpp', 'test/native/test_dashboard_display.cpp'))
    Invoke-NativeCase 'telemetry_receiver_tests' ($arduinoJson + @('src/telemetry_receiver.cpp', 'test/native/test_telemetry_receiver.cpp'))
} finally {
    Pop-Location
}
