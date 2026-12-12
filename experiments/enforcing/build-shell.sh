#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Produce only the first-party QA shell; no plug-in or native runtime.
set -euo pipefail
out=${1:?pass a new output file for the unsigned shell}
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
tools=${AYAORI_ANDROID_TOOLS:-"$ANDROID_HOME/build-tools/35.0.0"}
jar=${AYAORI_ANDROID_JAR:-"$ANDROID_HOME/platforms/android-35/android.jar"}
[[ ! -e $out && ! -L $out ]] || { echo "refusing to overwrite $out" >&2; exit 1; }
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
(
    cd "$src"
    javac -source 8 -target 8 -bootclasspath "$jar:$tools/core-lambda-stubs.jar" \
        -d "$scratch/classes" Proof.java XDisplay.java Xwd.java PullSequence.java \
        MonitorTrim.java WorkerGuard.java FaultCheck.java
    java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --min-api 26 --lib "$jar" \
        --output "$scratch" "$scratch"/classes/dev/ayaoriqa/*.class
    "$tools/aapt" package -M AndroidManifest.xml -I "$jar" -F "$scratch/shell.apk"
    zip -qj "$scratch/shell.apk" "$scratch/classes.dex"
    "$tools/aapt" dump badging "$scratch/shell.apk"
)
cp -n "$scratch/shell.apk" "$out"
