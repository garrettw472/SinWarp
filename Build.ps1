param(
    [Parameter(Mandatory)][string]$Zig,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Python,
    [Parameter(Mandatory)][string]$MpcSdk
)
$ErrorActionPreference = 'Stop'
$Zig = (Resolve-Path -LiteralPath $Zig).Path
$build = (New-Item -ItemType Directory -Force $BuildDirectory).FullName
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $build 'zig-global'
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $build 'zig-local'
$version = (Get-Content -Raw "$PSScriptRoot/plugin.json" | ConvertFrom-Json).version
$plugin = Join-Path $build "package/$version/SinWarp - VST - SinWarp"
New-Item -ItemType Directory -Force "$plugin/VST" | Out-Null
$include = "-I$PSScriptRoot/vendor"
& $Zig c++ -target aarch64-linux-gnu.2.31 -mcpu=generic -O2 -fPIC -std=c++20 -fvisibility=hidden -shared -s '-Wl,-z,nodelete' $include "$PSScriptRoot/src/SinWarp.cpp" -ldl -lpthread -o "$plugin/VST/sinwarp-arm64.so"
if ($LASTEXITCODE) { throw 'ARM64 compilation failed' }
& $Zig c++ -target x86_64-windows-gnu -O2 -std=c++20 $include "$PSScriptRoot/tests/Audio.cpp" -o "$build/sinwarp-tests.exe"
if ($LASTEXITCODE) { throw 'Desktop test compilation failed' }
& "$build/sinwarp-tests.exe" "$PSScriptRoot/tests/Legacy-v0.1.0.state" "$PSScriptRoot/tests/Legacy-v0.2.0.state"
if ($LASTEXITCODE) { throw 'Desktop tests failed' }
& $Zig c++ -target x86_64-windows-gnu -O2 -std=c++20 "$PSScriptRoot/tests/Stage.cpp" -o "$build/sinwarp-stage-tests.exe"
if ($LASTEXITCODE) { throw 'Stage test compilation failed' }
& "$build/sinwarp-stage-tests.exe"
if ($LASTEXITCODE) { throw 'Stage tests failed' }
Copy-Item "$PSScriptRoot/plugin.json","$PSScriptRoot/THIRD_PARTY_NOTICES.md" $plugin
Copy-Item "$PSScriptRoot/vendor/LICENSE" "$plugin/MPC-SDK-LICENSE.txt"
$zigRoot = Split-Path -Parent $Zig
$notices = Join-Path $plugin 'Licenses'
New-Item -ItemType Directory -Force $notices | Out-Null
Copy-Item "$zigRoot/LICENSE" "$notices/Zig.txt"
foreach ($runtime in 'libcxx', 'libcxxabi', 'libunwind') {
    Copy-Item "$zigRoot/lib/$runtime/LICENSE.TXT" "$notices/$runtime.txt"
}
& $Zig c++ -target x86_64-windows-gnu -O2 -std=c++20 $include "$PSScriptRoot/tools/UiParams.cpp" -o "$build/sinwarp-ui-params.exe"
if ($LASTEXITCODE) { throw 'UI parameter metadata build failed' }
& "$build/sinwarp-ui-params.exe" | Set-Content -Encoding utf8 "$build/ui-params.json"
if ($LASTEXITCODE) { throw 'UI parameter metadata export failed' }
& $Python "$PSScriptRoot/tools/BuildSkin.py" $MpcSdk "$build/ui-params.json" "$plugin/Plugin Skins" "$build/SinWarp-Touchscreen.png"
if ($LASTEXITCODE) { throw 'MPC skin generation failed' }
@"
<?xml version="1.0" encoding="utf-8"?>
<plugincontent version="1.0">
    <version>${version}.0</version>
    <uiversion>0.1.0.0</uiversion>
</plugincontent>
"@ | Set-Content -Encoding utf8 "$plugin/version.xml"
& $Python "$PSScriptRoot/tools/ValidateSkin.py" $MpcSdk $plugin "$build/ui-params.json"
if ($LASTEXITCODE) { throw 'MPC package validation failed' }
Compress-Archive -Path $plugin -DestinationPath "$build/SinWarp-MPC-v$version.zip" -Force
