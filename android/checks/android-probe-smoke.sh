#!/usr/bin/env bash
set -euo pipefail
SDK="${1:?Android SDK platform android.jar path}"
ECJ="${2:?Path to ECJ compiler jar}"
STUBS="${3:?Path to Android build-tools core-lambda-stubs.jar}"
ZXING="$4"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
W="$(mktemp -d)"
trap 'rm -rf -- "$W"' EXIT
keytool -genkeypair -noprompt -keystore "$W/fixture.p12" -storetype PKCS12 -storepass synthetic-fixture -keyalg EC -groupname secp256r1 -alias fixture -validity 2 -dname "CN=Disposable loopback smoke test" >/dev/null 2>&1
find "$ROOT/android/src" -name '*.java' -print0 | xargs -0 java -jar "$ECJ" -1.8 -proc:none -warn:none -bootclasspath "$SDK:$STUBS" -classpath "$ZXING" -d "$W/classes" "$ROOT/checks/AndroidTlsProbeSmoke.java"
java -cp "$W/classes:$SDK:$ZXING" AndroidTlsProbeSmoke "$W/fixture.p12"
