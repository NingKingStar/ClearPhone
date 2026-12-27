param(
    [string]$QtDir = 'C:\Qt\6.8.3\msvc2022_64',
    [string]$BuildDir = (Join-Path $PSScriptRoot 'build'),
    [string]$OutputDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'dist'),
    [string]$Version = '0.18.2',
    [string]$AndroidApk = '',
    [string]$CMake = '',
    [switch]$SkipBuild,
    [switch]$KeepStage
)

$ErrorActionPreference = 'Stop'
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
$repoRoot = Split-Path $PSScriptRoot -Parent
$exePath = Join-Path $BuildDir 'Release\ClearPhone.exe'
$windeployqt = Join-Path $QtDir 'bin\windeployqt.exe'
$ffmpegBin = Join-Path $PSScriptRoot 'third_party\ffmpeg\bin'
$ffmpegDlls = 'avcodec-63.dll', 'avutil-61.dll', 'swresample-7.dll', 'swscale-10.dll'
$scrcpyDir = Join-Path $repoRoot 'scrcpy'
$packageName = "ClearPhone-Windows-x64-$Version"
$stageDir = Join-Path $OutputDir $packageName
$zipPath = Join-Path $OutputDir "$packageName.zip"
if ($AndroidApk) {
    $androidApkPath = [System.IO.Path]::GetFullPath($AndroidApk)
    $androidApkName = Split-Path -Leaf $androidApkPath
    if (-not (Test-Path -LiteralPath $androidApkPath -PathType Leaf)) {
        throw "Android APK not found: $androidApkPath"
    }
}

# Check only the desktop decoder libraries. Qt and scrcpy ship separate builds.
$ffmpegVersion = $null
foreach ($dll in $ffmpegDlls) {
    $productVersion = (Get-Item -LiteralPath (Join-Path $ffmpegBin $dll)).VersionInfo.ProductVersion
    if ([string]::IsNullOrWhiteSpace($productVersion) -or
        ($ffmpegVersion -and $productVersion -cne $ffmpegVersion)) {
        throw "Missing or inconsistent FFmpeg build identifier in $dll ($productVersion)."
    }
    $ffmpegVersion = $productVersion
}
foreach ($readme in 'README.md', 'README.en.md') {
    $entry = Get-Content -LiteralPath (Join-Path $repoRoot $readme) -Encoding UTF8 |
        Where-Object { $_.StartsWith('- **FFmpeg**') }
    if (-not $entry -or -not $entry.Contains('`' + $ffmpegVersion + '`')) {
        throw "Update the FFmpeg entry in $readme to match the desktop DLLs ($ffmpegVersion)."
    }
}

if (-not $SkipBuild) {
    if (-not $CMake) {
        $command = Get-Command cmake.exe -ErrorAction SilentlyContinue
        if ($command) {
            $CMake = $command.Source
        } else {
            $visualStudioRoots = @(
                (Join-Path $env:ProgramFiles 'Microsoft Visual Studio'),
                (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio')
            ) | Where-Object { $_ -and (Test-Path $_) }
            $CMake = Get-ChildItem $visualStudioRoots -Recurse -Filter cmake.exe -ErrorAction SilentlyContinue |
                Where-Object { $_.FullName -match 'CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake\.exe$' } |
                Select-Object -First 1 -ExpandProperty FullName
        }
    }
    if (-not $CMake) {
        throw 'cmake.exe was not found. Pass -CMake or build manually and use -SkipBuild.'
    }
    & $CMake --build $BuildDir --config Release --parallel 8
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed with exit code $LASTEXITCODE."
    }
}

if (-not (Test-Path -LiteralPath $exePath)) {
    throw "Built executable not found: $exePath"
}
if (-not (Test-Path -LiteralPath $windeployqt)) {
    throw "windeployqt not found: $windeployqt"
}
foreach ($file in 'scrcpy.exe', 'adb.exe', 'scrcpy-server') {
    if (-not (Test-Path -LiteralPath (Join-Path $scrcpyDir $file))) {
        throw "Required scrcpy file not found: $(Join-Path $scrcpyDir $file)"
    }
}

$resolvedOutput = [System.IO.Path]::GetFullPath($OutputDir)
$resolvedStage = [System.IO.Path]::GetFullPath($stageDir)
$outputPrefix = $resolvedOutput.TrimEnd([System.IO.Path]::DirectorySeparatorChar) +
    [System.IO.Path]::DirectorySeparatorChar
if (-not $resolvedStage.StartsWith($outputPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to manage staging directory outside OutputDir: $resolvedStage"
}
if (-not (Test-Path -LiteralPath $resolvedOutput)) {
    New-Item -ItemType Directory -Path $resolvedOutput -Force | Out-Null
}
if (Test-Path -LiteralPath $resolvedStage) {
    Remove-Item -LiteralPath $resolvedStage -Recurse -Force
}
New-Item -ItemType Directory -Path $resolvedStage -Force | Out-Null

Copy-Item -LiteralPath $exePath -Destination (Join-Path $resolvedStage 'ClearPhone.exe')
Copy-Item -LiteralPath (Join-Path $BuildDir 'Release\ClearPhoneNative.exe') -Destination $resolvedStage

$runtimeOption = '--compiler-runtime'
if ($env:VCToolsRedistDir) {
    # Portable MSVC builds may have the redistributable DLLs but no VS installer.
    $crt = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT'
    if (Test-Path -LiteralPath (Join-Path $crt 'vcruntime140.dll')) {
        Get-ChildItem -LiteralPath $crt -File -Filter '*.dll' |
            Copy-Item -Destination $resolvedStage
        $runtimeOption = '--no-compiler-runtime'
    }
}
$previousPath = $env:PATH
try {
    $env:PATH = "$(Join-Path $QtDir 'bin');$previousPath"
    & $windeployqt --release --no-translations $runtimeOption `
        --qmldir (Join-Path $PSScriptRoot 'qml') (Join-Path $resolvedStage 'ClearPhone.exe')
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt failed with exit code $LASTEXITCODE."
    }
} finally {
    $env:PATH = $previousPath
}

foreach ($dll in $ffmpegDlls) {
    Copy-Item -LiteralPath (Join-Path $ffmpegBin $dll) -Destination (Join-Path $resolvedStage $dll)
}

Copy-Item -LiteralPath $scrcpyDir -Destination (Join-Path $resolvedStage 'scrcpy') -Recurse
foreach ($file in 'README.md', 'README.en.md', 'LICENSE') {
    Copy-Item -LiteralPath (Join-Path $repoRoot $file) -Destination (Join-Path $resolvedStage $file)
}

$licenseDir = Join-Path $resolvedStage 'licenses'
$docsDir = Join-Path $resolvedStage 'docs'
New-Item -ItemType Directory -Path $docsDir -Force | Out-Null
foreach ($file in 'pc-control.md', 'pc-control.en.md', 'pc-mouse.png', 'direct-core.md', 'direct-core.en.md', 'direct-core.csv', 'direct-core-package.csv', 'direct-core-0.15.csv',
         'pc-acceptance-0.18.2.md', 'pc-acceptance-0.18.2.en.md', 'pc-capture-0.18.2.csv', 'handoff-0.18.2.md', 'handoff-0.18.2.en.md') {
    Copy-Item -LiteralPath (Join-Path $repoRoot "docs\$file") -Destination $docsDir
}
New-Item -ItemType Directory -Path $licenseDir -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'third_party\ffmpeg\LICENSE.txt') `
    -Destination (Join-Path $licenseDir 'FFmpeg-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'third_party\qrcodegen\LICENSE.txt') `
    -Destination (Join-Path $licenseDir 'qrcodegen-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $scrcpyDir 'LICENSE.txt') `
    -Destination (Join-Path $licenseDir 'scrcpy-LICENSE.txt')
if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'licenses\Qt-LGPL-3.0.txt')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'licenses\Qt-LGPL-3.0.txt') `
        -Destination (Join-Path $licenseDir 'Qt-LGPL-3.0.txt')
}

$verifyErr = Join-Path $env:TEMP "$packageName-err.txt"
Remove-Item -LiteralPath $verifyErr -Force -ErrorAction SilentlyContinue
$previousPlatform = $env:QT_QPA_PLATFORM
$previousLogging = $env:QT_FORCE_STDERR_LOGGING
$previousSmokeTest = $env:CLEARPHONE_SMOKE_TEST
$process = $null
try {
    if ($null -eq $previousPlatform) {
        Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue
    } else {
        $env:QT_QPA_PLATFORM = $previousPlatform
    }
    $env:QT_FORCE_STDERR_LOGGING = '1'
    $env:CLEARPHONE_SMOKE_TEST = '1'
    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = Join-Path $resolvedStage 'ClearPhone.exe'
    $startInfo.WorkingDirectory = $resolvedStage
    $startInfo.UseShellExecute = $false
    # Never load remembered devices, pairing keys or automatic connections
    # from the account building the package.
    $smokeHome = Join-Path $BuildDir ('smoke-' + [Guid]::NewGuid().ToString('N'))
    $smokeAndroid = Join-Path $smokeHome '.android'
    New-Item -ItemType Directory -Path $smokeAndroid -Force | Out-Null
    foreach ($key in 'LOCALAPPDATA', 'APPDATA', 'USERPROFILE') {
        $startInfo.EnvironmentVariables[$key] = $smokeHome
    }
    $startInfo.EnvironmentVariables['ANDROID_USER_HOME'] = $smokeAndroid
    $startInfo.EnvironmentVariables.Remove('CLEARPHONE_DIRECT_CORE')
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($startInfo)
    if (-not $process.WaitForExit(10000)) {
        throw 'Staged application did not complete its startup check.'
    }
    [void]$process.StandardOutput.ReadToEnd()
    $stderrText = $process.StandardError.ReadToEnd()
    if ($stderrText) {
        Set-Content -LiteralPath $verifyErr -Value $stderrText
    }
    if ($process.ExitCode -ne 0) {
        throw "Staged application failed its startup check with code $($process.ExitCode)."
    }
} finally {
    if ($null -ne $process) {
        $process.Refresh()
        if (-not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
        }
    }
    $env:QT_QPA_PLATFORM = $previousPlatform
    $env:QT_FORCE_STDERR_LOGGING = $previousLogging
    $env:CLEARPHONE_SMOKE_TEST = $previousSmokeTest
    Start-Sleep -Milliseconds 300
}
$verificationErrors = if (Test-Path -LiteralPath $verifyErr) {
    Get-Content -LiteralPath $verifyErr -Raw
} else {
    ''
}
if ($verificationErrors -match 'Failed to load|not installed|TypeError|ReferenceError|QQmlApplicationEngine failed|Could not find|no Qt platform plugin') {
    throw "Staged application reported startup errors:`n$verificationErrors"
}

if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $resolvedStage,
    $zipPath,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false
)

$hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$checksums = @("$hash  $packageName.zip")
if ($AndroidApk) {
    $apkDestination = Join-Path $resolvedOutput $androidApkName
    Copy-Item -LiteralPath $androidApkPath -Destination $apkDestination -Force
    $androidHash = (Get-FileHash -LiteralPath $apkDestination -Algorithm SHA256).Hash.ToLowerInvariant()
    $checksums += "$androidHash  $androidApkName"
}
Set-Content -LiteralPath (Join-Path $resolvedOutput 'SHA256SUMS.txt') `
    -Value $checksums -Encoding ASCII
if (-not $KeepStage) {
    Remove-Item -LiteralPath $resolvedStage -Recurse -Force
}

Write-Output "Built $zipPath"
Write-Output "SHA256 $hash"
if ($AndroidApk) {
    Write-Output "Copied $apkDestination"
    Write-Output "SHA256 $androidHash"
}
