param(
    [Parameter(Mandatory = $true)][string]$BuildTools,
    [Parameter(Mandatory = $true)][string]$Platform,
    [Parameter(Mandatory = $true)][string]$EcjJar,
    [Parameter(Mandatory = $true)][string]$ZxingJar,
    [string]$Keystore,
    [string]$KeyAlias,
    [switch]$Unsigned,
    [string]$StorePass = $env:CLEARPHONE_STORE_PASSWORD,
    [string]$PackageId = 'net.clearphone.mirror.preview',
    [string]$Output = ''
)

$ErrorActionPreference = 'Stop'
if (!$Unsigned -and (!$Keystore -or !$KeyAlias -or !$StorePass)) {
    throw 'Supply Keystore, KeyAlias and CLEARPHONE_STORE_PASSWORD or StorePass.'
}
if ($Unsigned -and (!$Output -or $Output -notlike '*-unsigned.apk')) {
    throw 'Unsigned builds require an explicit output ending in -unsigned.apk.'
}
$release = $PackageId -ceq 'net.clearphone.mirror'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$source = Join-Path $root 'android'
$platformJar = Join-Path $Platform 'android.jar'
$aapt2 = Join-Path $BuildTools 'aapt2.exe'
$d8 = Join-Path $BuildTools 'd8.bat'
$zipalign = Join-Path $BuildTools 'zipalign.exe'
$apksigner = Join-Path $BuildTools 'apksigner.bat'
$coreStubs = Join-Path $BuildTools 'core-lambda-stubs.jar'
$java = Get-Command java.exe -ErrorAction SilentlyContinue
if (-not $java -and $env:JAVA_HOME) {
    $javaPath = Join-Path $env:JAVA_HOME 'bin\java.exe'
    if (Test-Path -LiteralPath $javaPath) { $java = [pscustomobject]@{ Source = $javaPath } }
}
$jarCommand = Get-Command jar.exe -ErrorAction SilentlyContinue
if (-not $jarCommand -and $env:JAVA_HOME) {
    $jarPath = Join-Path $env:JAVA_HOME 'bin\jar.exe'
    if (Test-Path -LiteralPath $jarPath) { $jarCommand = [pscustomobject]@{ Source = $jarPath } }
}

$inputs = @($platformJar, $aapt2, $d8, $zipalign, $coreStubs, $EcjJar, $ZxingJar)
if (!$Unsigned) { $inputs += @($apksigner, $Keystore) }
foreach ($tool in $inputs) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Required build input was not found: $tool" }
}
if (-not $java) { throw 'java.exe was not found. Set JAVA_HOME to a JDK 17 or newer installation.' }
if (-not $jarCommand) { throw 'jar.exe was not found. Use a full JDK and set JAVA_HOME.' }
if ($PackageId -notmatch '^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$') {
    throw 'PackageId must be a valid reverse-domain Android application ID.'
}
if (-not $Output) {
    $suffix = if ($release) { '' } else { '-preview' }
    $Output = Join-Path $root "out\ClearPhone-Android-0.14.1$suffix.apk"
}
$Output = [IO.Path]::GetFullPath($Output)
$OutputDirectory = Split-Path -Parent $Output
if (-not (Test-Path -LiteralPath $OutputDirectory)) {
    New-Item -ItemType Directory -Path $OutputDirectory | Out-Null
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('ClearPhone-android-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work, (Join-Path $work 'gen'), (Join-Path $work 'classes'),
    (Join-Path $work 'dex') | Out-Null
try {
    $manifest = [IO.File]::ReadAllText((Join-Path $source 'AndroidManifest.xml'))
    $manifest = $manifest -creplace 'package="[^"]+"', ('package="' + $PackageId + '"')
    $manifest = $manifest.Replace('net.clearphone.mirror.preview.direct', "$PackageId.direct")
    if ($release) {
        $manifest = $manifest -replace '(android:versionName="[^"]+)-preview"', '$1"'
        $manifest = $manifest -replace '(android:label="[^"]+) [0-9.]+"', '$1"'
    }
    $manifestPath = Join-Path $work 'AndroidManifest.xml'
    [IO.File]::WriteAllText($manifestPath, $manifest, [Text.UTF8Encoding]::new($false))

    & $aapt2 compile --dir (Join-Path $source 'res') -o (Join-Path $work 'res.zip')
    if ($LASTEXITCODE -ne 0) { throw "aapt2 compile failed with exit code $LASTEXITCODE" }
    & $aapt2 link -I $platformJar --manifest $manifestPath -A (Join-Path $source 'assets') `
        --java (Join-Path $work 'gen') -o (Join-Path $work 'base.apk') (Join-Path $work 'res.zip')
    if ($LASTEXITCODE -ne 0) { throw "aapt2 link failed with exit code $LASTEXITCODE" }

    $sources = @(
        Get-ChildItem (Join-Path $source 'src'), (Join-Path $work 'gen') -Recurse -Filter '*.java' |
            ForEach-Object { $_.FullName }
    )
    $bootClasspath = $platformJar + [IO.Path]::PathSeparator + $coreStubs
    & $java.Source -jar $EcjJar -1.8 -encoding UTF-8 -proc:none -warn:none -bootclasspath $bootClasspath `
        -classpath $ZxingJar -d (Join-Path $work 'classes') @sources
    if ($LASTEXITCODE -ne 0) { throw "ECJ compilation failed with exit code $LASTEXITCODE" }

    $classesJar = Join-Path $work 'classes.jar'
    & $jarCommand.Source cf $classesJar -C (Join-Path $work 'classes') .
    if ($LASTEXITCODE -ne 0) { throw "jar creation failed with exit code $LASTEXITCODE" }
    & $d8 --min-api 29 --lib $platformJar --output (Join-Path $work 'dex') $classesJar $ZxingJar
    if ($LASTEXITCODE -ne 0) { throw "d8 failed with exit code $LASTEXITCODE" }
    & $jarCommand.Source uf (Join-Path $work 'base.apk') -C (Join-Path $work 'dex') classes.dex
    if ($LASTEXITCODE -ne 0) { throw "classes.dex packaging failed with exit code $LASTEXITCODE" }

    $aligned = Join-Path $work 'aligned.apk'
    & $zipalign -f 4 (Join-Path $work 'base.apk') $aligned
    if ($LASTEXITCODE -ne 0) { throw "zipalign failed with exit code $LASTEXITCODE" }
    if ($Unsigned) {
        Copy-Item -LiteralPath $aligned -Destination $Output -Force
        return
    }
    $signed = Join-Path $work 'signed.apk'
    $previous = $env:CLEARPHONE_APKSIGNER_PASS
    try {
        $env:CLEARPHONE_APKSIGNER_PASS = $StorePass
        & $apksigner sign --ks $Keystore --ks-key-alias $KeyAlias --ks-pass env:CLEARPHONE_APKSIGNER_PASS `
            --v4-signing-enabled false --out $signed $aligned
        if ($LASTEXITCODE -ne 0) { throw "apksigner failed with exit code $LASTEXITCODE" }
    } finally { $env:CLEARPHONE_APKSIGNER_PASS = $previous }
    if ($release) {
        $expected = (Get-FileHash -LiteralPath (Join-Path $root 'release-cert.der') -Algorithm SHA256).Hash
        $certs = & $apksigner verify --print-certs $signed
        if ($LASTEXITCODE -ne 0 -or $certs -notcontains "Signer #1 certificate SHA-256 digest: $expected") {
            throw 'Unexpected Android release signing certificate.'
        }
    }
    & $zipalign -c 4 $signed
    if ($LASTEXITCODE -ne 0) { throw "APK alignment verification failed with exit code $LASTEXITCODE" }
    & $apksigner verify --verbose $signed
    if ($LASTEXITCODE -ne 0) { throw "APK signature verification failed with exit code $LASTEXITCODE" }
    Copy-Item -LiteralPath $signed -Destination $Output -Force

    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $Output).Hash.ToLowerInvariant()
    Write-Output "Built $Output"
    Write-Output "Application ID: $PackageId"
    Write-Output "SHA-256: $hash"
}
finally {
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}
