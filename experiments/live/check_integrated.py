# SPDX-License-Identifier: GPL-3.0-only
"""Cross-check a live Android editor gesture against the audio worker and device."""
import argparse
import json
from pathlib import Path
import re
from gui_status import read, stages


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def one(log, pattern):
    hits = list(re.finditer(pattern, log, re.M))
    require(len(hits) == 1, f"expected one {pattern}, got {len(hits)}")
    return hits[0]


def verify(editor, launch):
    one(launch, r"AyaoriProof: INTEGRATED same UI-enabled VST3 instance$")
    one(launch, r"AyaoriProof: TRACK_READY stream rate=48000 frames=\d+ ")
    one(editor, r"^IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames$")
    require("AUDIO_FAILED" not in launch and "DUPLEX_ABORT" not in editor, "duplex worker failed")
    arm = one(launch, r"AyaoriProof: TRACK_ARMED seq=(\d+) played=(\d+)$")
    frame = one(launch, r"AyaoriProof: FRAME_BEFORE x=\d+ y=\d+$")
    edit = one(launch, r"AyaoriProof: TRACK_EDIT seq=(\d+) played=(\d+) bypass=1$")
    stop = one(launch, r"AyaoriProof: TRACK_END played=(\d+) underruns=(\d+) route=(\d+) sha256=([a-f0-9]{64})$")
    require(arm.start() < frame.start() < edit.start() < stop.start(), "edit was outside playback")
    start, at = int(arm[1]), int(edit[1])
    require(13 <= start < at <= 4067, "unexpected edit timing")
    next_note = max(28, at+8)
    batches = next_note+20
    require(8*4096 < int(arm[2]) < int(edit[2]) < int(stop[1]) == batches*4096,
            "audio head stalled or incomplete playback")
    expected = [("N",8), ("-",20), ("N",next_note), ("-",next_note+12)]
    sent = re.findall(r"AyaoriProof: SEND (.) seq=(\d+) played=(\d+)$", launch, re.M)
    require([(cmd,int(batch)) for cmd,batch,_ in sent] == expected, "different MIDI sequence")
    heads = [int(head) for _,_,head in sent]
    require(0 < heads[0] < heads[1] < heads[2] < heads[3] < int(stop[1]), "stalled AudioTrack")
    events = re.findall(r"^LIVE cmd=(.) batch=(\d+) pitch=(\d+) bypass=(\d+)$", editor, re.M)
    require([(cmd,int(batch),int(key),int(value)) for cmd,batch,key,value in events] ==
            [(cmd,i,67 if cmd=="N" else 0,int(i>=at)) for cmd,i in expected],
            "host input or applied parameter disagrees with Android")
    stream = one(editor, rf"^STREAM_END batches={batches} process={batches*16} events=6$")
    window = one(editor, r"^EDITOR_READY name=Note Expression Synth ")
    armed = one(editor, r"^DUPLEX_ARMED batches=(\d+)$")
    gesture = one(editor, r"^endEdit id=5$")
    second = one(editor, rf"^LIVE cmd=N batch={next_note} ")
    finish = one(editor, rf"^DUPLEX_END batches={batches}$")
    close = one(editor, r"^VST_VIEW_REMOVED cycle=1$")
    require(window.start() < armed.start() < gesture.start() < second.start() < stream.start()
            < finish.start() < close.start(), "editor not active during live audio")
    require(14 <= int(armed[1]) <= at, "gesture preceded host warmup")
    return {"input_pitch": 67, "tuning_semitones": -7, "edit_batch": at, "second_note_batch": next_note,
            "processor_calls": batches*16, "played_frames": int(stop[1]), "underruns": int(stop[2]),
            "android_device_type": int(stop[3]), "pcm_sha256": stop[4]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--monitor", action="store_true")
    args = parser.parse_args()
    folder = args.folder
    gates = stages(folder)["gates"]
    for key in ("sandbox","x11","ui_module","attached","editor_ready","android_tap","parameter_changed",
                "capture_files","surface_before","surface_after","reopened","clean_exit"):
        require(gates[key], "unconfirmed " + key)
    report = verify(read(folder, "editor.log"), read(folder, "launch.log"))
    if args.monitor:
        monitor = json.loads(read(folder,"android-audio.json"))
        require(monitor.get("verified") is True and [n["note"] for n in monitor["notes"]] == ["C4","G4"],
                "missing independent virtual device output")
        report["output"] = "C4 then G4, verified on QEMU virtual sound card"
        (folder/"duplex.json").write_text(json.dumps(report,indent=2)+"\n")
    print("DUPLEX_AUDIO_OK" if args.monitor else "DUPLEX_PIPE_OK", json.dumps(report))


if __name__ == "__main__":
    main()
