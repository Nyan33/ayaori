# SPDX-License-Identifier: GPL-3.0-only
"""Cross-check a Dexed DSP or fault-recovery run from its live-evidence files."""
import argparse
import json
from pathlib import Path
import re

from runtime_evidence import audit, one, require
from dexed import IDENTITY, MODULE, MODULE_HASH
from gui_status import read


def verify(folder, recovery=False):
    launch, app = read(folder, "launch.log"), read(folder, "app.log")
    device = read(folder, "device.log").splitlines()
    package = read(folder, "package.log")
    require("arm64-v8a" in device and "Enforcing" in device, "expected enforcing ARM64")
    uid = one(package, r"^\s*userId=(1\d{4})\s*$")[1]
    require("targetSdk=35" in package, "unexpected target SDK")
    hashes = read(folder, "workers.sha256").splitlines()
    require(len(hashes)==2 and re.fullmatch(r"[a-f0-9]{64}  stream\.exe", hashes[0]) and
            hashes[1]==f"{MODULE_HASH}  {MODULE}", "unexpected PE hash or worker inventory")

    def worker(log, error=False):
        for line in hashes:
            one(log, "^"+re.escape(line)+"$")
        one(log, r"^SELinux context: u:r:untrusted_app:s0:[^\n]+$")
        pids = []
        for role in ("app", "launcher", "box"):
            process = one(log, rf"^{role} PID=(\d+)\nUid:\s*([0-9 \t]+)\n"
                               r"Gid:\s*([0-9 \t]+)\nCapEff:\s*([a-fA-F0-9]+)$")
            require(process[2].split()==[uid]*4 and int(process[4],16)==0,
                    f"unexpected {role} UID or capabilities")
            pids.append(int(process[1]))
        require(len(set(pids))==3, "missing distinct worker")
        if recovery:
            end = one(log, r"^STREAM_EXIT pid=(\d+) status=(\d+)$")
            require(int(end[1])==pids[-1] and (int(end[2])!=0)==error, "wrong worker exit")
        return pids

    running = worker(app)
    one(launch, r"AyaoriProof: DEXED_DSP_ONLY no plugin window requested$")
    ready = one(launch, r"AyaoriProof: TRACK_READY stream rate=48000 frames=(\d+) ")
    stop = one(launch, r"AyaoriProof: TRACK_END played=(\d+) underruns=(\d+) route=(\d+) sha256=([a-f0-9]{64})$")
    done = one(launch, r"AyaoriProof: TEST_OK$")
    require(ready.start()<stop.start()<done.start() and "TEST_FAILED" not in launch and
            "AUDIO_FAILED" not in launch, "incomplete playback")
    one(app, "^"+re.escape(IDENTITY)+"$")
    one(app, r"^IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames$")
    one(app, r"^STREAM_END batches=48 process=768 events=4$")
    cmds = re.findall(r"AyaoriProof: SEND (.) seq=(\d+) played=(\d+)$", launch, re.M)
    events = re.findall(r"^LIVE cmd=(.) batch=(\d+) pitch=(\d+) bypass=([01])$", app, re.M)
    wanted = [("C","8","60","0"),("-","20","0","0"),("G","28","67","0"),("-","40","0","0")]
    require(events==wanted and [c[:2] for c in cmds]==[w[:2] for w in wanted], "wrong MIDI")
    positions = [0]+[int(c[2]) for c in cmds]+[int(stop[1])]
    require(all(a<b for a,b in zip(positions,positions[1:])) and positions[-1]==196608,
            "stalled AudioTrack")
    reference = json.loads(read(folder,"dexed-windows.json"))
    require(reference["fixture"]==IDENTITY and reference["silence"]["peak"]==0 and
            100<reference["notes"]["peak"]<32767, "invalid Windows control")
    monitor = json.loads(read(folder,"android-audio.json"))
    require(monitor.get("verified") is True and monitor["sample_rate_hz"]==48000 and
            [n["note"] for n in monitor["notes"]]==["C4","G4"] and
            min(monitor["longest_quiet_spans_ms"])>=128, "no independent sound card proof")
    report = {"uid":int(uid), "processes":running, "module_sha256":MODULE_HASH, "played_frames":int(stop[1]),
              "buffer_frames":int(ready[1]), "underruns":int(stop[2]), "device_type":int(stop[3]),
              "android_pcm_sha256":stop[4], "matches_windows_pcm":stop[4]==reference["notes"]["sha256"],
              "monitor":"C4, quiet, G4 on the virtual sound card", "recovery_verified":False}
    if recovery or "TRACK_TRIM" in launch:
        trim = one(launch, r"AyaoriProof: TRACK_TRIM gain=4 peak=(\d+) sha256=([a-f0-9]{64})$")
        require(0<int(trim[1])<32767, "silent or clipped trim")
        if report["matches_windows_pcm"]:
            require(trim[2]==reference["notes"]["trimmed_sha256"] and
                    int(trim[1])==4*reference["notes"]["peak"], "unexpected device input")
        report.update(monitor_gain=4, monitor_peak=int(trim[1]), device_input_sha256=trim[2])
    if recovery:
        missing, idle = read(folder,"missing.log"), read(folder,"idle.log")
        first, second = worker(missing,True), worker(idle,True)
        require(first[0]==second[0]==running[0] and len({first[2],second[2],running[2]})==3,
                "same app and three different Box64 processes required")
        one(missing,r"^FAIL: VST3 module load:")
        require("IAudioProcessor ready" not in missing, "missing plug-in initialized")
        one(idle, "^"+re.escape(IDENTITY)+"$")
        one(idle, r"^IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames$")
        rejected = one(launch, r"AyaoriProof: MISSING_REJECTED$")
        guarded = one(launch, r"AyaoriProof: BLOCKED_PIPE_STOPPED$")
        require(rejected.start()<guarded.start()<ready.start(), "invalid recovery order")
        report.update(recovery_verified=True, previous_workers=[first[2],second[2]])
    return report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--recovery", action="store_true")
    args=parser.parse_args()
    result=verify(args.folder, args.recovery)
    if (args.folder/"profile.txt").is_file():
        result["runtime"]=audit(args.folder,False,recovery=args.recovery,launcher=True)
    print("DEXED_DEVICE_OK", json.dumps(result))
    (args.folder/"dexed-device.json").write_text(json.dumps(result,indent=2)+"\n")
