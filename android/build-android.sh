#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
if test "$#" -ne 1; then printf '用法：bash build-android.sh <Android SDK 和 ECJ 根目录>\n' >&2; exit 1; fi
TOOLROOT="$1"
OUT="$ROOT/out"
P="$TOOLROOT/sdk/android-35/android.jar"
BT="$TOOLROOT/sdk/android-15"
ECJ="$TOOLROOT/ecj.jar"
ZXING="$TOOLROOT/qr-v04/zxing-core-3.5.4.jar"
test -s "$ZXING" || { echo '需要已校验的 ZXing Core 3.5.4'; exit 1; }
printf '%s  %s\n' 71de5d89341b5fcf5dd89da7f44e84d825d0e084cdf3ec77c9abe26b0f0ceb13 "$ZXING" | sha256sum -c -
W="$(mktemp -d "$ROOT/build-android.XXXXXX")"
cleanup(){ rm -rf -- "$W"; }
trap cleanup EXIT
mkdir -p "$OUT" "$W/generated" "$W/classes" "$W/dex"
"$BT/aapt2" compile --dir "$ROOT/android/res" -o "$W/res.zip"
"$BT/aapt2" link -I "$P" --manifest "$ROOT/android/AndroidManifest.xml" -A "$ROOT/android/assets" --java "$W/generated" -o "$W/base.apk" "$W/res.zip"
find "$ROOT/android/src" "$W/generated" -type f -name '*.java' -print0 | sort -z | xargs -0 java -jar "$ECJ" -1.8 -proc:none -warn:none -bootclasspath "$P:$BT/core-lambda-stubs.jar" -classpath "$ZXING" -d "$W/classes"
(cd "$W/classes"; zip -q -r "$W/classes.jar" .)
"$BT/d8" --min-api 29 --lib "$P" --output "$W/dex" "$W/classes.jar" "$ZXING"
(cd "$W/dex"; zip -q -j "$W/base.apk" classes.dex)
"$BT/zipalign" -f 4 "$W/base.apk" "$W/aligned.apk"
if [[ -n "${CLEARPHONE_SIGN_KEYSTORE:-}" || -n "${CLEARPHONE_SIGN_STOREPASS_FILE:-}" ]]; then
  : "${CLEARPHONE_SIGN_KEYSTORE:?supply a PKCS12 keystore}"
  : "${CLEARPHONE_SIGN_STOREPASS_FILE:?supply its private password file}"
  KEY="$CLEARPHONE_SIGN_KEYSTORE"
  PASS="$CLEARPHONE_SIGN_STOREPASS_FILE"
else
  KEY="$W/key.p12"
  PASS="$W/key.pass"
  (umask 077; python3 -c 'import secrets;print(secrets.token_hex(24))' > "$PASS")
  keytool -genkeypair -noprompt -keystore "$KEY" -storetype PKCS12 -storepass:file "$PASS" -keyalg RSA -keysize 2048 -alias clearphonedev -validity 365 -dname "CN=ClearPhone Prototype" 2>&1
fi
DEST="$OUT/ClearPhone-Android-0.13.0-preview.apk"
"$BT/apksigner" sign --ks "$KEY" --ks-pass "file:$PASS" --ks-key-alias clearphonedev --v4-signing-enabled false --out "$DEST" "$W/aligned.apk"
"$BT/apksigner" verify --verbose --print-certs "$DEST"
"$BT/aapt2" dump badging "$DEST" | sed -n '1,10p'
