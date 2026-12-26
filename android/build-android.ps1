param(
    [Parameter(Mandatory = $true)][string]$BuildTools,
    [Parameter(Mandatory = $true)][string]$Platform,
    [Parameter(Mandatory = $true)][string]$EcjJar,
    [Parameter(Mandatory = $true)][string]$ZxingJar,
    [Parameter(Mandatory = $true)][string]$Keystore,
    [Parameter(Mandatory = $true)][string]$KeyAlias,
    [Parameter(Mandatory = $true)][string]$StorePass,
    [string]$PackageId = 'net.clearphone.mirror.preview',
    [string]$Output = ''
)

$ErrorActionPreference = 'Stop'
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

foreach ($tool in @($platformJar, $aapt2, $d8, $zipalign, $apksigner, $coreStubs, $EcjJar, $ZxingJar, $Keystore)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Required build input was not found: $tool" }
}
if (-not $java) { throw 'java.exe was not found. Set JAVA_HOME to a JDK 17 or newer installation.' }
if (-not $jarCommand) { throw 'jar.exe was not found. Use a full JDK and set JAVA_HOME.' }
if ($PackageId -notmatch '^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$') {
    throw 'PackageId must be a valid reverse-domain Android application ID.'
}
if (-not $Output) {
    $Output = Join-Path $root 'out\ClearPhone-Android-0.13.0-preview.apk'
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
    $manifest = $manifest -replace 'package="[^"]+"', ('package="' + $PackageId + '"')
    $manifest = $manifest.Replace('net.clearphone.mirror.preview.direct', "$PackageId.direct")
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
    & $apksigner sign --ks $Keystore --ks-key-alias $KeyAlias --ks-pass ('pass:' + $StorePass) `
        --v4-signing-enabled false --out $Output $aligned
    if ($LASTEXITCODE -ne 0) { throw "apksigner failed with exit code $LASTEXITCODE" }
    & $zipalign -c 4 $Output
    if ($LASTEXITCODE -ne 0) { throw "APK alignment verification failed with exit code $LASTEXITCODE" }
    & $apksigner verify --verbose $Output
    if ($LASTEXITCODE -ne 0) { throw "APK signature verification failed with exit code $LASTEXITCODE" }

    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $Output).Hash.ToLowerInvariant()
    Write-Output "Built $Output"
    Write-Output "Application ID: $PackageId"
    Write-Output "SHA-256: $hash"
}
finally {
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}
