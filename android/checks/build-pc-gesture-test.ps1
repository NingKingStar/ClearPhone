param(
    [Parameter(Mandatory = $true)][string]$BuildTools,
    [Parameter(Mandatory = $true)][string]$Platform,
    [Parameter(Mandatory = $true)][string]$EcjJar,
    [Parameter(Mandatory = $true)][string]$ZxingJar
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path ([IO.Path]::GetTempPath()) ('ClearPhone-gestures-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$previous = $env:CLEARPHONE_GESTURE_TEST_PASS
try {
    Copy-Item -LiteralPath "$root/android" -Destination "$work/android" -Recurse
    Copy-Item -LiteralPath "$root/build-android.ps1" -Destination $work
    Copy-Item -LiteralPath "$PSScriptRoot/PcGestureTest.java" -Destination "$work/android/src"
    $manifest = "$work/android/AndroidManifest.xml"
    $test = '<instrumentation android:name="net.clearphone.mirror.PcGestureTest" android:targetPackage="net.clearphone.pcprobe2"/>'
    $xml = [IO.File]::ReadAllText($manifest).Replace('</manifest>', "$test</manifest>")
    [IO.File]::WriteAllText($manifest, $xml, [Text.UTF8Encoding]::new($false))
    $env:CLEARPHONE_GESTURE_TEST_PASS = [guid]::NewGuid().ToString('N')
    & keytool -genkeypair -alias gestures -keyalg RSA -storepass:env CLEARPHONE_GESTURE_TEST_PASS `
        -keystore "$work/test.jks" -dname CN=GestureTest -validity 3
    if ($LASTEXITCODE) { throw 'Failed to create temporary key' }
    & "$work/build-android.ps1" @PSBoundParameters -PackageId net.clearphone.pcprobe2 `
        -Keystore "$work/test.jks" -KeyAlias gestures -StorePass $env:CLEARPHONE_GESTURE_TEST_PASS `
        -Output "$root/out/pc-gestures.apk"
} finally {
    $env:CLEARPHONE_GESTURE_TEST_PASS = $previous
    Remove-Item -LiteralPath $work -Recurse -Force
}
