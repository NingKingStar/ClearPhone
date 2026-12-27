param(
    [string]$Dist = (Join-Path $PSScriptRoot '..\..\dist'),
    [string]$Build = (Join-Path $PSScriptRoot '..\build')
)
$ErrorActionPreference = 'Stop'
$distPath = (Resolve-Path -LiteralPath $Dist).Path
$buildPath = (Resolve-Path -LiteralPath $Build).Path
$manifest = Get-Content -LiteralPath (Join-Path $distPath 'SHA256SUMS.txt')
$entries = @($manifest | Where-Object {
    $_ -cmatch '^[0-9a-f]{64}  ClearPhone-Windows-x64-\d+\.\d+\.\d+\.zip$'
})
if ($entries.Count -ne 1) { throw 'Expected one Windows x64 checksum' }
$hash, $name = $entries[0].Split(' ', [StringSplitOptions]::RemoveEmptyEntries)
$zip = Join-Path $distPath $name
if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $hash) {
    throw 'Windows package checksum mismatch'
}
$run = Join-Path $buildPath ('verify-' + [Guid]::NewGuid().ToString('N'))
$stage = Join-Path $run 'package'
$homePath = Join-Path $run 'profile'
$android = Join-Path $homePath '.android'
New-Item -ItemType Directory -Path $android -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $stage)
foreach ($binary in 'ClearPhone.exe', 'ClearPhoneNative.exe', 'scrcpy\scrcpy.exe') {
    $file = Join-Path $stage $binary
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($file))
    try {
        if ($reader.ReadUInt16() -ne 0x5A4D) { throw "Missing DOS header in $binary" }
        $reader.BaseStream.Position = 60
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "Not an AMD64 executable: $binary"
        }
    } finally { $reader.Dispose() }
}
foreach ($required in 'README.md', 'README.en.md', 'docs\pc-control.md', 'docs\pc-control.en.md',
         'docs\direct-core.md', 'docs\direct-core.en.md', 'docs\direct-core.csv',
         'docs\direct-core-package.csv', 'docs\direct-core-0.15.csv',
         'docs\pc-acceptance-0.18.2.md', 'docs\pc-acceptance-0.18.2.en.md', 'docs\pc-capture-0.18.2.csv', 'docs\handoff-0.18.2.md', 'docs\handoff-0.18.2.en.md',
         'scrcpy\scrcpy-server', 'scrcpy\adb.exe', 'd3dcompiler_47.dll', 'avcodec-63.dll',
         'avutil-61.dll', 'swresample-7.dll', 'swscale-10.dll', 'platforms\qwindows.dll') {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $required) -PathType Leaf)) {
        throw "Missing runtime or documentation: $required"
    }
}
foreach ($name in 'ClearPhoneTests.exe','SyntheticAdb.exe','devices.json','settings.ini','nearby.json') {
    if (Get-ChildItem -LiteralPath $stage -File -Filter $name -Recurse) {
        throw "Unexpected file in archive: $name"
    }
}
$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = Join-Path $stage 'ClearPhone.exe'
$info.WorkingDirectory = $stage
$info.UseShellExecute = $false
$info.RedirectStandardError = $true
$info.RedirectStandardOutput = $true
foreach ($key in 'LOCALAPPDATA','APPDATA','USERPROFILE') {
    $info.EnvironmentVariables[$key] = $homePath
}
foreach ($key in 'QT_PLUGIN_PATH','QML2_IMPORT_PATH','QML_IMPORT_PATH','CLEARPHONE_DIRECT_CORE',
         'QT_QPA_PLATFORM_PLUGIN_PATH','QT_QUICK_CONTROLS_STYLE') {
    $info.EnvironmentVariables.Remove($key)
}
$info.EnvironmentVariables['ANDROID_USER_HOME'] = $android
$info.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
$info.EnvironmentVariables['QT_QPA_PLATFORM'] = 'windows'
$info.EnvironmentVariables['QT_FORCE_STDERR_LOGGING'] = '1'
$info.EnvironmentVariables['CLEARPHONE_SMOKE_TEST'] = '1'
$process = [Diagnostics.Process]::Start($info)
try {
    $stderr = $process.StandardError.ReadToEndAsync()
    $stdout = $process.StandardOutput.ReadToEndAsync()
    if (-not $process.WaitForExit(15000)) { throw 'Extracted application startup timeout' }
    $output = $stderr.Result + $stdout.Result
    if ($process.ExitCode -ne 0 -or
        $output -match 'Failed to load|not installed|TypeError|ReferenceError|QQmlApplicationEngine failed|Could not find|no Qt platform plugin') {
        throw "Startup failed with exit code $($process.ExitCode) $output"
    }
} finally {
    if (-not $process.HasExited) { $process.Kill() }
    $process.Dispose()
}
Write-Host "Verified AMD64 package, isolated startup and SHA256 $hash"
Write-Output $stage
