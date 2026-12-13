#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# First-party shell only. No runtime or instrument until pack.py append.
set -euo pipefail
tools=${AYAORI_ANDROID_TOOLS:-"$ANDROID_HOME/build-tools/35.0.0"}
jar=${AYAORI_ANDROID_JAR:-"$ANDROID_HOME/platforms/android-35/android.jar"}
out=${1:?supply a new shell output}
[[ ! -e "$out" && ! -L "$out" ]] || exit 1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
(
  cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
  javac -source 8 -target 8 -bootclasspath "$jar:$tools/core-lambda-stubs.jar" \
    -d "$work/classes" *.java ../enforcing/{PayloadCopy,WorkerGuard}.java
  java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --min-api 26 --lib "$jar" \
    --output "$work" "$work"/classes/dev/ayaoriqa/*.class
  "$tools/aapt" package -M AndroidManifest.xml -S ../enforcing/res -I "$jar" -F "$work/shell.apk"
  zip -qj "$work/shell.apk" "$work/classes.dex"
  "$tools/aapt" dump badging "$work/shell.apk" | tee "$work/badging"
  grep -Fq "package: name='dev.ayaorikeys'" "$work/badging"
  grep -Fq "launchable-activity: name='dev.ayaoriqa.LiveKeys'" "$work/badging"
  grep -Fq "application-label:'Ayaori Live Keys'" "$work/badging"
  ! grep -q '^uses-permission' "$work/badging" || exit 1
)
cp -n "$work/shell.apk" "$out"
