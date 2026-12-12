# SPDX-License-Identifier: GPL-3.0-only
# The ARM emulator binary has no PulseAudio backend. Use its host-side
# virtual sound card recorder, not any file created by Android or the VST.
audio_setup() {
    AYAORI_AUDIO_CHECK=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/measure.py
    AYAORI_AUDIO_EVIDENCE=$PWD/evidence
    mkdir -p "$AYAORI_AUDIO_EVIDENCE"
    export QEMU_AUDIO_DRV=wav QEMU_WAV_FREQUENCY=48000 QEMU_WAV_DAC_FIXED_CHANNELS=2
    export QEMU_WAV_PATH="$RUNNER_TEMP/ayaori-device.wav"
    test ! -e "$QEMU_WAV_PATH"
}
audio_begin() {
    # Host-side starting point: exclude the boot sequence from the analysis.
    ls -l "$QEMU_WAV_PATH" || true
    adb shell 'cat /proc/asound/cards; getprop ro.hardware.audio.primary' \
        > "$AYAORI_AUDIO_EVIDENCE/cards.log" || true
    cat "$AYAORI_AUDIO_EVIDENCE/cards.log"
    export AYAORI_START=$(stat -c %s "$QEMU_WAV_PATH" 2>/dev/null || echo 0)
}
audio_end() {
    sleep 2
    timeout 30 adb shell dumpsys media.audio_flinger \
        > "$AYAORI_AUDIO_EVIDENCE/audio-flinger.log" || true
    grep -iE 'audio.*driver|audio.*backend|wav.*fail|virtio.*snd|audio.*init' emulator.log \
        | tail -30 | tee "$AYAORI_AUDIO_EVIDENCE/audio-drivers.log" || true
    python3 "$AYAORI_AUDIO_CHECK" "$QEMU_WAV_PATH" "$AYAORI_AUDIO_EVIDENCE"
}
audio_cleanup() {
    # RUNNER_TEMP is discarded by the VM; do not upload minutes of idle PCM.
    :
}
