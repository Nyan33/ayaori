# SPDX-License-Identifier: GPL-3.0-only
# Source this file in the emulator launcher; do not connect to a real device.
audio_setup() {
    local d script
    script=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
    AYAORI_AUDIO_CHECK=$script/measure.py
    AYAORI_AUDIO_EVIDENCE=$PWD/evidence
    mkdir -p "$AYAORI_AUDIO_EVIDENCE"
    if [[ -z "${AYAORI_AUDIO_TMP:-}" ]]; then
        AYAORI_AUDIO_TMP=$(mktemp -d /tmp/ayaori-pa.XXXXXXXX)
        AYAORI_AUDIO_OWN_TMP=1
    fi
    d=$AYAORI_AUDIO_TMP
    export PULSE_SERVER="unix:$d/socket" PULSE_SINK=ayaori_test PULSE_COOKIE="$d/cookie"
    # The Android emulator expects its Pulse backend name in this variable
    # (supported builds list pa with -audio-help or show it in startup logs).
    export QEMU_AUDIO_DRV=pa QEMU_AUDIO_OUT_DRV=pa QEMU_AUDIO_IN_DRV=none
    PULSE_RUNTIME_PATH="$d" pulseaudio -n --daemonize=no --exit-idle-time=-1 \
        --log-target=stderr -L "module-native-protocol-unix socket=$d/socket auth-cookie=$d/cookie" \
        -L 'module-null-sink sink_name=ayaori_test rate=48000 channels=2 format=s16le' \
        >"$AYAORI_AUDIO_EVIDENCE/pulse.log" 2>&1 &
    AYAORI_AUDIO_SERVER=$!
    for _ in {1..50}; do
        if pactl info >/dev/null 2>&1; then
            pactl set-default-sink ayaori_test
            pactl list short sinks | tee "$AYAORI_AUDIO_EVIDENCE/pulse-sinks.log"
            pactl list short sources | tee "$AYAORI_AUDIO_EVIDENCE/pulse-sources.log"
            return
        fi
        kill -0 "$AYAORI_AUDIO_SERVER" 2>/dev/null || break
        sleep 0.2
    done
    cat "$AYAORI_AUDIO_EVIDENCE/pulse.log" >&2
    return 1
}
audio_begin() {
    AYAORI_AUDIO_RAW=$AYAORI_AUDIO_TMP/monitor.pcm
    parec --device=ayaori_test.monitor --raw --format=s16le --rate=48000 --channels=2 \
        >"$AYAORI_AUDIO_RAW" 2>"$AYAORI_AUDIO_EVIDENCE/pulse-record.log" &
    AYAORI_AUDIO_REC=$!
    for _ in {1..30}; do
        if [[ -s "$AYAORI_AUDIO_RAW" ]]; then return; fi
        kill -0 "$AYAORI_AUDIO_REC" 2>/dev/null || break
        sleep 0.2
    done
    echo 'No PCM from the emulator host monitor' >&2
    return 1
}
audio_end() {
    # Keep a trailing quiet window so a stuck note is observable after NoteOff.
    sleep 1
    pactl list sink-inputs >"$AYAORI_AUDIO_EVIDENCE/pulse-streams.log" || true
    if [[ -n "${AYAORI_AUDIO_REC:-}" ]]; then
        kill -TERM "$AYAORI_AUDIO_REC" 2>/dev/null || true
        wait "$AYAORI_AUDIO_REC" 2>/dev/null || true
        unset AYAORI_AUDIO_REC
    fi
    python3 "$AYAORI_AUDIO_CHECK" "$AYAORI_AUDIO_RAW" "$AYAORI_AUDIO_EVIDENCE"
}
audio_cleanup() {
    if [[ -n "${AYAORI_AUDIO_REC:-}" ]]; then
        kill -TERM "$AYAORI_AUDIO_REC" 2>/dev/null || true
        wait "$AYAORI_AUDIO_REC" 2>/dev/null || true
    fi
    if [[ -n "${AYAORI_AUDIO_SERVER:-}" ]]; then
        kill -TERM "$AYAORI_AUDIO_SERVER" 2>/dev/null || true
        wait "$AYAORI_AUDIO_SERVER" 2>/dev/null || true
    fi
    if [[ "${AYAORI_AUDIO_OWN_TMP:-}" == 1 ]]; then
        # The untrimmed capture can be hundreds of MB of initial silence.
        [[ ! -f "$AYAORI_AUDIO_TMP/monitor.pcm" ]] || unlink "$AYAORI_AUDIO_TMP/monitor.pcm"
        # Preserve unexpected files instead of recursively removing a directory.
        [[ ! -f "$AYAORI_AUDIO_TMP/cookie" ]] || unlink "$AYAORI_AUDIO_TMP/cookie"
        rmdir "$AYAORI_AUDIO_TMP" 2>/dev/null || true
    fi
}
