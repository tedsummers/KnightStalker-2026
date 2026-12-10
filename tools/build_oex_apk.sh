#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OEX_MAIN="$ROOT_DIR/android-oex/app/src/main"
OUT_APK="${1:-$ROOT_DIR/knightstalker2026-android-oex.apk}"

MIN_SDK="21"
TARGET_SDK="35"
VERSION_CODE="202600"
VERSION_NAME="2026.0"

ARM64_BIN="$ROOT_DIR/knightstalker2026-android-arm64"
ARMV7_BIN="$ROOT_DIR/knightstalker2026-android-armv7"
X86_64_BIN="$ROOT_DIR/knightstalker2026-android-x86_64"
X86_BIN="$ROOT_DIR/knightstalker2026-android-x86"

for bin in "$ARM64_BIN" "$ARMV7_BIN" "$X86_64_BIN" "$X86_BIN"; do
    if [[ ! -f "$bin" ]]; then
        echo "Error: missing Android binary $bin. Run 'make android' first." >&2
        exit 1
    fi
done

# Locate Android SDK
SDK_DIR="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/.cache/android-sdk}}"
ANDROID_JAR="$(find "$SDK_DIR/platforms" -maxdepth 2 -name android.jar 2>/dev/null | sort -V | tail -n 1 || true)"
AAPT2="$(find "$SDK_DIR/build-tools" -maxdepth 2 -name aapt2 2>/dev/null | sort -V | tail -n 1 || true)"

if [[ -z "$ANDROID_JAR" || -z "$AAPT2" ]]; then
    echo "Error: Android SDK build-tools and platform android.jar not found under $SDK_DIR" >&2
    exit 1
fi

BUILD_TOOLS_DIR="$(dirname "$AAPT2")"
D8="$BUILD_TOOLS_DIR/d8"
ZIPALIGN="$BUILD_TOOLS_DIR/zipalign"
APKSIGNER="$BUILD_TOOLS_DIR/apksigner"

KEYSTORE="${OEX_KEYSTORE:-$HOME/.cache/android-sdk/knightstalker2026-oex.keystore}"
if [[ ! -f "$KEYSTORE" && ! -w "$(dirname "$KEYSTORE")" ]]; then
    mkdir -p "$ROOT_DIR/build"
    KEYSTORE="$ROOT_DIR/build/knightstalker2026-oex.keystore"
fi
KEY_ALIAS="${OEX_KEY_ALIAS:-knightstalker2026}"
KEY_PASS="${OEX_KEY_PASS:-knightstalker2026}"

if [[ ! -f "$KEYSTORE" ]]; then
    keytool -genkeypair -v \
        -keystore "$KEYSTORE" \
        -storetype PKCS12 \
        -alias "$KEY_ALIAS" \
        -keyalg RSA -keysize 2048 -validity 10000 \
        -storepass "$KEY_PASS" -keypass "$KEY_PASS" \
        -dname "CN=KnightStalker 2026, O=Project KS, C=US" >/dev/null 2>&1
fi

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

mkdir -p "$WORK_DIR/res_flat" "$WORK_DIR/gen" "$WORK_DIR/classes" "$WORK_DIR/dex" \
         "$WORK_DIR/apk_stage/lib/arm64-v8a" \
         "$WORK_DIR/apk_stage/lib/armeabi-v7a" \
         "$WORK_DIR/apk_stage/lib/x86_64" \
         "$WORK_DIR/apk_stage/lib/x86"

# 1. Compile resources (res/xml/enginelist.xml)
"$AAPT2" compile --dir "$OEX_MAIN/res" -o "$WORK_DIR/res_flat/resources.zip"

# 2. Link resources + AndroidManifest.xml into base APK
"$AAPT2" link \
    -o "$WORK_DIR/base.apk" \
    -I "$ANDROID_JAR" \
    --manifest "$OEX_MAIN/AndroidManifest.xml" \
    --min-sdk-version "$MIN_SDK" \
    --target-sdk-version "$TARGET_SDK" \
    --version-code "$VERSION_CODE" \
    --version-name "$VERSION_NAME" \
    --java "$WORK_DIR/gen" \
    -R "$WORK_DIR/res_flat/resources.zip" \
    --auto-add-overlay

# 3. Compile Java sources to Java 8 bytecode
javac -source 8 -target 8 -Xlint:-options \
    -bootclasspath "$ANDROID_JAR" \
    -classpath "$ANDROID_JAR" \
    -d "$WORK_DIR/classes" \
    "$OEX_MAIN/java/com/knightstalker2026/uci/MainActivity.java" \
    "$OEX_MAIN/java/com/knightstalker2026/uci/KnightStalkerProvider.java" \
    "$WORK_DIR/gen/com/knightstalker2026/uci/R.java"

# 4. Convert .class files to classes.dex
CLASS_FILES=()
while IFS= read -r -d '' f; do
    CLASS_FILES+=("$f")
done < <(find "$WORK_DIR/classes" -name '*.class' -print0)

"$D8" --min-api "$MIN_SDK" --lib "$ANDROID_JAR" --output "$WORK_DIR/dex" "${CLASS_FILES[@]}"

# 5. Stage classes.dex and native static-PIE engine binaries (libknightstalker2026.so)
cp "$WORK_DIR/dex/classes.dex" "$WORK_DIR/apk_stage/classes.dex"
cp "$ARM64_BIN"  "$WORK_DIR/apk_stage/lib/arm64-v8a/libknightstalker2026.so"
cp "$ARMV7_BIN"  "$WORK_DIR/apk_stage/lib/armeabi-v7a/libknightstalker2026.so"
cp "$X86_64_BIN" "$WORK_DIR/apk_stage/lib/x86_64/libknightstalker2026.so"
cp "$X86_BIN"    "$WORK_DIR/apk_stage/lib/x86/libknightstalker2026.so"
chmod 755 "$WORK_DIR/apk_stage/lib/"*"/libknightstalker2026.so"

cp "$WORK_DIR/base.apk" "$WORK_DIR/unsigned.apk"
python3 - "$WORK_DIR/unsigned.apk" "$WORK_DIR/apk_stage" <<'PY'
import os, sys, zipfile
apk_path, stage_dir = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk_path, "a", compression=zipfile.ZIP_DEFLATED) as zf:
    for root, _, files in os.walk(stage_dir):
        for fn in sorted(files):
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, stage_dir)
            zf.write(full, rel)
PY

# 6. Align and sign APK (v1 + v2 + v3 schemes)
"$ZIPALIGN" -f -p 4 "$WORK_DIR/unsigned.apk" "$WORK_DIR/aligned.apk"
"$APKSIGNER" sign \
    --ks "$KEYSTORE" \
    --ks-key-alias "$KEY_ALIAS" \
    --ks-pass "pass:$KEY_PASS" \
    --key-pass "pass:$KEY_PASS" \
    --out "$OUT_APK" \
    "$WORK_DIR/aligned.apk"

echo "Built signed OEX APK: $OUT_APK"
