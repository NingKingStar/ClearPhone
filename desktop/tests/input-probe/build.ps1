param(
    [string]$Sdk = "$env:LOCALAPPDATA\Android\Sdk",
    [string]$Jdk = "C:\Program Files\Android\Android Studio\jbr",
    [string]$BuildTools = "36.0.0",
    [string]$Platform = "android-36"
)

$ErrorActionPreference = 'Stop'
$tools = Join-Path $Sdk "build-tools\$BuildTools"
$jar = Join-Path $Sdk "platforms\$Platform\android.jar"
$store = Join-Path $HOME '.android\debug.keystore'
$output = Join-Path $PSScriptRoot '..\..\build\input-probe'
$oldJava = $env:JAVA_HOME
function Invoke-ProbeTool {
    param([string]$Executable)
    & $Executable @args
    if ($LASTEXITCODE -ne 0) { throw "$Executable failed ($LASTEXITCODE)" }
}
New-Item -ItemType Directory -Force -Path "$output\classes" | Out-Null
Push-Location $output
try {
    $env:JAVA_HOME = $Jdk
    Invoke-ProbeTool "$Jdk\bin\javac.exe" --release 17 -classpath $jar -d classes "$PSScriptRoot\Probe.java"
    $classFiles = @(Get-ChildItem -LiteralPath classes -Filter '*.class' -Recurse | ForEach-Object FullName)
    Invoke-ProbeTool "$tools\d8.bat" --lib $jar --min-api 28 @classFiles
    Invoke-ProbeTool "$tools\aapt.exe" package -f -M "$PSScriptRoot\AndroidManifest.xml" -I $jar -F probe.apk
    Invoke-ProbeTool "$tools\aapt.exe" add probe.apk classes.dex
    Invoke-ProbeTool "$tools\apksigner.bat" sign --ks $store --ks-pass pass:android probe.apk
    Invoke-ProbeTool "$tools\apksigner.bat" verify probe.apk
    Get-Item probe.apk
} finally {
    Pop-Location
    $env:JAVA_HOME = $oldJava
}
