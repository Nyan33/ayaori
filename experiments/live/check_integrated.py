# SPDX-License-Identifier: GPL-3.0-only
"""Cross-check a live Android editor gesture against the audio worker and device."""
import argparse
import json
from pathlib import Path
import re

from gui_status import read, stages, ANR_LINE
from measure import CHANNELS, MIN_QUIET, MIN_TONE_WINDOWS, RATE, WINDOW
from runtime_evidence import audit, one, require


def verify(editor, launch):
    dexed = "AyaoriProof: DEXED_WINDOW real JUCE controller" in launch
    if dexed:
        mono = one(editor, r"^DEXED_CONTROLLER params=[1-9]\d* mono_id=(\d+)$")[1]
        trim = one(launch, r"AyaoriProof: TRACK_TRIM gain=3 peak=(\d+) sha256=([a-f0-9]{64})$")
        require(0<int(trim[1])<32767, "silent or clipped monitor trim")
    switch="mono" if dexed else "bypass"
    one(launch, r"AyaoriProof: INTEGRATED same UI-enabled VST3 instance$")
    one(launch, r"AyaoriProof: TRACK_READY stream rate=48000 frames=\d+ ")
    one(editor, r"^IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames$")
    require("AUDIO_FAILED" not in launch and "DUPLEX_ABORT" not in editor, "duplex worker failed")
    arm = one(launch, r"AyaoriProof: TRACK_ARMED seq=(\d+) played=(\d+)$")
    frame = one(launch, r"AyaoriProof: FRAME_BEFORE x=\d+ y=\d+$")
    edit = one(launch, rf"AyaoriProof: TRACK_EDIT seq=(\d+) played=(\d+) {switch}=1$")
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
    if dexed:
        events = re.findall(r"^CHORD cmd=(.) batch=(\d+) pitches=(60,67|off) mono=([01])$", editor, re.M)
        require([(cmd,int(batch),keys,int(value)) for cmd,batch,keys,value in events] ==
                [(cmd,i,"60,67" if cmd=="N" else "off",int(i>=at)) for cmd,i in expected],
                "different dyad, missing release, or wrong Mono Mode value")
        prefix, name, count, parameter = "CHORD", "Dexed", 8, mono
    else:
        events = re.findall(r"^LIVE cmd=(.) batch=(\d+) pitch=(\d+) bypass=(\d+)$", editor, re.M)
        require([(cmd,int(batch),int(key),int(value)) for cmd,batch,key,value in events] ==
                [(cmd,i,67 if cmd=="N" else 0,int(i>=at)) for cmd,i in expected],
                "host input or applied parameter disagrees with Android")
        prefix, name, count, parameter = "LIVE", "Note Expression Synth", 6, "5"
    stream = one(editor, rf"^STREAM_END batches={batches} process={batches*16} events={count}$")
    window = one(editor, rf"^EDITOR_READY name={name} ")
    armed = one(editor, r"^DUPLEX_ARMED batches=(\d+)$")
    gesture = one(editor, rf"^endEdit id={parameter}$")
    second = one(editor, rf"^{prefix} cmd=N batch={next_note} ")
    finish = one(editor, rf"^DUPLEX_END batches={batches}$")
    close = one(editor, r"^VST_VIEW_REMOVED cycle=1$")
    require(window.start() < armed.start() < gesture.start() < second.start() < stream.start()
            < finish.start() < close.start(), "editor not active during live audio")
    require(14 <= int(armed[1]) <= at, "gesture preceded host warmup")
    musical_input = ({"input_pitches":[60,67], "mono_id":int(mono), "monitor_gain":3,
                      "monitor_peak":int(trim[1]), "device_input_sha256":trim[2]}
                     if dexed else {"input_pitch":67, "tuning_semitones":-7})
    return {**musical_input, "edit_batch": at, "second_note_batch": next_note,
            "processor_calls": batches*16, "played_frames": int(stop[1]), "underruns": int(stop[2]),
            "android_device_type": int(stop[3]), "pcm_sha256": stop[4]}


def verify_contact(editor,launch):
    def frame(side):
        return one(launch,rf"AyaoriProof: FRAME_{side} x=(\d+) y=(\d+)$")
    before,after=frame("BEFORE"),frame("AFTER")
    touch=one(launch,r"AyaoriProof: TAP_CONTACT screenX=(\d+) screenY=(\d+) x=(\d+) y=(\d+)$")
    sent=one(launch,r"AyaoriProof: TAP_SENT x=(\d+) y=(\d+)$")
    target=one(editor,r"^EDITOR_READY .* desktopX=(\d+) desktopY=(\d+) ")
    require(before.start()<touch.start()<after.start() and touch.start()<sent.start()
            and before.groups()==after.groups()==touch.groups()[:2]
            and sent.groups()==touch.groups()[2:]
            and all(abs(int(sent[i])-int(target[i]))<=1 for i in [1,2]),
            "input did not land on the displayed control")
    return dict(android_tap=list(map(int,before.groups())),x11_tap=list(map(int,sent.groups())))


def verify_recall(editor,launch,profile_text,report):
    profile="DEXED_LIVE" if "mono_id" in report else "SYNTH_LIVE"
    require(profile_text.strip()==profile,"profile mismatch")
    one(launch,rf"AyaoriProof: LAUNCH_PROFILE {profile}$")
    stored=one(editor,r"^STATE_CAPTURED processor_bytes=(\d+) controller_bytes=(\d+)$")
    recalled=one(editor,r"^STATE_RECALLED id=(\d+) before=0 after=1 changed=(\d+) drift=(\d+)$")
    original=one(editor,r"^VST_SESSION_CLOSED original$")
    restored=one(editor,r"^VST_SESSION_CLOSED restored$")
    module=one(editor,r"^VST_MODULE_RELEASED$")
    closed=one(editor,r"^VST_HOST_CLOSED$")
    require(one(editor,r"^VST_VIEW_REMOVED cycle=1$").start()
            < one(editor,r"^VST_VIEW_REMOVED cycle=2$").start() < stored.start() < original.start()
            < recalled.start() < restored.start() < module.start() < closed.start()
            and 0<int(stored[1])<=2097152 and 0<=int(stored[2])<=2097152
            and int(recalled[1])==report.get("mono_id",5)
            and int(recalled[2])>=6 and int(recalled[3])<int(recalled[2]),
            "invalid state recall")
    return dict(profile=profile,processor_bytes=int(stored[1]),controller_bytes=int(stored[2]),
                  fresh_instance_switch=1)


def verify_recall_audio(editor, launch, report):
    """Distinguish a checked UI from actual DSP state in the replacement."""
    dexed = "mono_id" in report
    configured = one(editor, r"^RECALL_CONFIGURED 48000 Hz, 256 frames$")
    recalled = one(editor, r"^STATE_RECALLED id=")
    begin = one(editor, r"^VST_SESSION_CLOSED original$")
    end = one(editor, r"^VST_SESSION_CLOSED restored$")
    commands = list(re.finditer(r"^RECALL cmd=.*$", editor, re.M))
    expected = [f"RECALL cmd={cmd} batch={batch} paired={int(dexed)} parameterWrites=0"
                for cmd, batch in [("N",8), ("-",20)]]
    require([m[0] for m in commands]==expected, "unexpected fresh input or parameter")
    done = one(editor, rf"^RECALL_END batches=28 process=448 events={4 if dexed else 3}$")
    require(begin.start() < configured.start() < recalled.start() < commands[0].start()
            < commands[1].start() < done.start() < end.start(), "fresh DSP not run after recall")
    require(not re.search(r"^(beginEdit|performEdit|endEdit|CHORD cmd=|LIVE cmd=)",
                          editor[begin.end():], re.M), "new gesture during recall")
    expected_note = "C4" if dexed else "G4"
    track = one(launch, r"AyaoriProof: TRACK_END ")
    pcm = one(launch, rf"AyaoriProof: STATE_PCM_OK note={expected_note} windows=(\d+) parameterWrites=0$")
    ok = one(launch, r"AyaoriProof: TEST_OK$")
    require(track.start() < pcm.start() < ok.start() and (6 if dexed else 20)<=int(pcm[1])<=24,
            "short or out-of-order state audio check")
    return {"fresh_pcm": {"note": expected_note, "windows": int(pcm[1]),
                          "parameter_writes": 0, "route": "in-memory only"}}


def verify_monitor(compositor, monitor, report):
    x,y=report["android_tap"]
    pixels=one(compositor,rf"^ANDROID_COMPOSITOR_OK x={x} y={y} changedPixels=(\d+)$")
    require(int(pixels[1])>=3,"no compositor repaint")
    expected = ["C4+G4","C4"] if "mono_id" in report else ["C4","G4"]
    notes = monitor.get("notes",[])
    spans = monitor.get("longest_quiet_spans_ms",[])
    require(monitor.get("verified") is True and monitor.get("sample_rate_hz")==RATE and
            monitor.get("channels")==CHANNELS and monitor.get("window_frames")==WINDOW and
            [n["note"] for n in notes]==expected and
            all(n["recognized_windows"]>=MIN_TONE_WINDOWS for n in notes) and
            notes[0]["end_s"]<notes[1]["start_s"] and len(spans)==3 and
            min(spans)>=round(MIN_QUIET*WINDOW*1000/RATE),"incomplete independent device check")
    return {"output": " then ".join(expected)+", verified on QEMU virtual sound card",
            "android_changed_pixels":int(pixels[1]), "quiet_spans_ms":spans,
            "note_windows":[n["recognized_windows"] for n in notes]}


def verify_avd(events, readiness, inputs, point):
    require(re.search(r"(?:^|\s)am_proc_start\s*:", events) and not re.search(ANR_LINE, events, re.M),
            "missing boot events or Android ANR")
    require("AVD_HEALTH_BLOCKED" not in readiness and "AVD_INPUT_BLOCKED" not in inputs,
            "AVD observer blocked")
    for phase, minimum in (("preinstall",90),("prelaunch",30)):
        stable = re.findall(rf"^HOME_READY {phase} stable=(\d+)s$",readiness,re.M)
        require(stable and min(map(int,stable))>=minimum, "missing stable Home "+phase)
    tap = one(inputs,r"^AVD_INPUT_SENT x=(\d+) y=(\d+)$")
    before = one(inputs,r"^AVD_VISIBLE before x=(\d+) y=(\d+) colors=\d+$")
    after = one(inputs,r"^AVD_VISIBLE after x=(\d+) y=(\d+) colors=\d+$")
    require(before.start()<tap.start()<after.start() and before.groups()==tap.groups()==after.groups()
            and list(map(int,tap.groups()))==point and "AVD_SYSTEM_UI_WAIT" not in inputs,
            "unexpected compositor routing")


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
    # Older evidence lacks a signed profile. Retain the ability to audit
    # it, but never label it as a new-instance or launcher test.
    if (folder/"profile.txt").is_file():
        launch=read(folder,"launch.log")
        editor=read(folder,"editor.log")
        require(gates["fresh_state"],"missing fresh instance state proof")
        report.update(verify_contact(editor,launch))
        report.update(verify_recall(editor,launch,read(folder,"profile.txt"),report))
        # Pre-extension evidence only exercises visual state recall. Keep it
        # auditable without letting it satisfy today's device verdict.
        if args.monitor or "RECALL_CONFIGURED" in editor or "STATE_PCM_OK" in launch:
            report.update(verify_recall_audio(editor,launch,report))
    elif args.monitor:
        raise ValueError("device verdict requires signed profile and fresh state")
    if args.monitor:
        verify_avd(read(folder,"anr.log"),read(folder,"readiness.log"),read(folder,"input.log"),
                   report["android_tap"])
        monitor = json.loads(read(folder,"android-audio.json"))
        report["runtime"]=audit(folder,True,launcher=True)
        report.update(verify_monitor(read(folder,"compositor.log"),monitor,report))
        (folder/"duplex.json").write_text(json.dumps(report,indent=2)+"\n")
    print("DUPLEX_AUDIO_OK" if args.monitor else "DUPLEX_PIPE_OK", json.dumps(report))


if __name__ == "__main__":
    main()
