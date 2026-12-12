# SPDX-License-Identifier: GPL-3.0-only
"""Synthetic trace checks only, not a substitute for Android."""
import unittest
from check_integrated import verify, verify_recall, verify_recall_audio, verify_contact, verify_monitor, verify_avd

EDITOR = """EDITOR_READY name=Note Expression Synth width=380
IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames
LIVE cmd=N batch=8 pitch=67 bypass=0
DUPLEX_ARMED batches=14
LIVE cmd=- batch=20 pitch=0 bypass=0
endEdit id=5
LIVE cmd=N batch=308 pitch=67 bypass=1
LIVE cmd=- batch=320 pitch=0 bypass=1
STREAM_END batches=328 process=5248 events=6
DUPLEX_END batches=328
VST_VIEW_REMOVED cycle=1
"""
LAUNCH = """AyaoriProof: INTEGRATED same UI-enabled VST3 instance
AyaoriProof: TRACK_READY stream rate=48000 frames=8192 musicVol=9
AyaoriProof: SEND N seq=8 played=23000
AyaoriProof: TRACK_ARMED seq=13 played=49000
AyaoriProof: FRAME_BEFORE x=20 y=55
AyaoriProof: SEND - seq=20 played=78000
AyaoriProof: TRACK_EDIT seq=300 played=1210000 bypass=1
AyaoriProof: SEND N seq=308 played=1254000
AyaoriProof: SEND - seq=320 played=1300000
AyaoriProof: TRACK_END played=1343488 underruns=2 route=2 sha256=""" + "b"*64 + "\n"


class Traces(unittest.TestCase):
    def test_stock_input(self):
        events="I am_proc_start: [0,456,10126,dev.ayaoriqa]\n"
        ready="HOME_READY preinstall stable=103s\nHOME_READY prelaunch stable=42s\n"
        inputs=("AVD_VISIBLE before x=134 y=493 colors=19\nAVD_INPUT_SENT x=134 y=493\n"
                "AVD_VISIBLE after x=134 y=493 colors=21\n")
        verify_avd(events,ready,inputs,[134,493])
        for a,b,c in (("",ready,inputs),(events+"I am_anr  : [0,456,com.android.phone]",ready,inputs),
                      (events,ready.replace("103s","15s"),inputs),(events,ready,inputs.replace("134","135")),
                      (events,ready,inputs+"AVD_SYSTEM_UI_WAIT once x=208 y=493\n"),
                      (events,ready,inputs+"AVD_INPUT_SENT x=134 y=493\n")):
            with self.assertRaises(ValueError):
                verify_avd(a,b,c,[134,493])

    def test_valid(self):
        self.assertEqual(verify(EDITOR,LAUNCH)["second_note_batch"], 308)

    def test_dexed(self):
        controller="DEXED_CONTROLLER params=2264 mono_id=1823063846\n"
        editor = controller + (EDITOR.replace("Note Expression Synth","Dexed")
            .replace("pitch=67","pitches=60,67").replace("pitch=0","pitches=off")
            .replace("LIVE cmd=","CHORD cmd=").replace("events=6","events=8")
            .replace("bypass=","mono=").replace("endEdit id=5","endEdit id=1823063846"))
        launch = ("AyaoriProof: DEXED_WINDOW real JUCE controller\n" + LAUNCH.replace("bypass=","mono=")
                  +"AyaoriProof: TRACK_TRIM gain=3 peak=25824 sha256="+"9"*64+"\n")
        self.assertEqual(verify(editor,launch)["input_pitches"],[60,67])
        for old,new in (("60,67","60"),("events=8","events=6"),("mono=1","mono=0"),
                        ("endEdit id=1823063846","endEdit id=5")):
            with self.assertRaises(ValueError):
                verify(editor.replace(old,new),launch)
        for old,new in (("gain=3","gain=4"),("peak=25824","peak=32767"),("mono=1","bypass=1")):
            with self.assertRaises(ValueError):
                verify(editor,launch.replace(old,new))

    def test_rounded_touch_from_same_frame(self):
        editor="EDITOR_READY name=Dexed desktopX=286 desktopY=551 initial=0\n"
        launch=("AyaoriProof: FRAME_BEFORE x=134 y=512\n"
                "AyaoriProof: TAP_CONTACT screenX=134 screenY=512 x=285 y=552\n"
                "AyaoriProof: TAP_SENT x=285 y=552\n"
                "AyaoriProof: FRAME_AFTER x=134 y=512\n")
        self.assertEqual(verify_contact(editor,launch)["x11_tap"],[285,552])
        for old,new in (("x=285","x=284"),("screenY=512","screenY=513"),
                        ("TAP_SENT x=285","TAP_SENT x=286"),("AFTER x=134","AFTER x=135")):
            with self.assertRaises(ValueError):
                verify_contact(editor,launch.replace(old,new))
        with self.assertRaises(ValueError):
            verify_contact(editor,launch+launch.splitlines()[1])

    def test_new_instance(self):
        for profile,target,metadata in (("SYNTH_LIVE",5,{}), ("DEXED_LIVE",1823063846,{"mono_id":1823063846})):
            launch=f"AyaoriProof: LAUNCH_PROFILE {profile}\n"
            editor=(f"VST_VIEW_REMOVED cycle=1\nVST_VIEW_REMOVED cycle=2\n"
                    f"STATE_CAPTURED processor_bytes=115 controller_bytes=0\nVST_SESSION_CLOSED original\n"
                    f"STATE_RECALLED id={target} before=0 after=1 changed=112 drift=7\n"
                    "VST_SESSION_CLOSED restored\nVST_MODULE_RELEASED\nVST_HOST_CLOSED\n")
            self.assertEqual(verify_recall(editor,launch,profile,metadata)["processor_bytes"],115)
            for original,replacement in (("cycle=1","cycle=2"),("cycle=2","cycle=3"),
                                         ("VST_MODULE_RELEASED",""),("VST_HOST_CLOSED",""),
                                         ("VST_SESSION_CLOSED original",""),("bytes=115","bytes=0"),("bytes=115","bytes=2097153"),
                                         ("bytes=0","bytes=2097153"),("drift=7","drift=112"),
                                         ("after=1","after=0"),("changed=112","changed=5"),
                                         (f"id={target}","id=0")):
                with self.assertRaises(ValueError):
                    verify_recall(editor.replace(original,replacement),launch,profile,metadata)
            for invalid in (editor+editor, "\n".join(editor.splitlines()[::-1])):
                with self.assertRaises(ValueError):
                    verify_recall(invalid,launch,profile,metadata)
            with self.assertRaises(ValueError):
                verify_recall(editor,launch,"DEXED_DSP",metadata)
            with self.assertRaises(ValueError):
                verify_recall(editor,launch+launch,profile,metadata)

    def test_fresh_audio_is_not_the_switch(self):
        for dx in (False, True):
            windows, note, events = (9,"C4",4) if dx else (24,"G4",3)
            metadata = {"mono_id":1823063846} if dx else {}
            editor = ("VST_SESSION_CLOSED original\nRECALL_CONFIGURED 48000 Hz, 256 frames\n"
                      f"STATE_RECALLED id={metadata.get('mono_id',5)} before=0 after=1 changed=52 drift=0\n"
                      f"RECALL cmd=N batch=8 paired={int(dx)} parameterWrites=0\n"
                      f"RECALL cmd=- batch=20 paired={int(dx)} parameterWrites=0\n"
                      f"RECALL_END batches=28 process=448 events={events}\nVST_SESSION_CLOSED restored\n")
            launch = (LAUNCH+f"AyaoriProof: STATE_PCM_OK note={note} windows={windows} parameterWrites=0\n"
                      "AyaoriProof: TEST_OK\n")
            proof=verify_recall_audio(editor,launch,metadata)
            self.assertEqual(proof["fresh_pcm"],dict(note=note,windows=windows,parameter_writes=0,
                                                      route="in-memory only"))
            for old,new in (("parameterWrites=0","parameterWrites=1"),("batch=8","batch=7"),
                            ("process=448","process=447"),(f"events={events}","events=2"),
                            ("RECALL_CONFIGURED","beginEdit id=5\nRECALL_CONFIGURED"),
                            ("cmd=-","cmd=N"),(f"paired={int(dx)}",f"paired={int(not dx)}"),
                            ("STATE_RECALLED",""),("RECALL_END","RECALL cmd=.\nRECALL_END")):
                with self.assertRaises(ValueError):
                    verify_recall_audio(editor.replace(old,new),launch,metadata)
            for old,new in ((note,"G4" if dx else "C4"),("parameterWrites=0","parameterWrites=1"),
                            (f"windows={windows}", "windows=25"), (f"windows={windows}", "windows=5"),
                            ("TRACK_END",""),("TEST_OK","")):
                with self.assertRaises(ValueError):
                    verify_recall_audio(editor,launch.replace(old,new),metadata)
            for ed, log in ((editor, launch+launch), (editor+editor, launch),
                            ("\n".join(editor.splitlines()[::-1]), launch)):
                with self.assertRaises(ValueError):
                    verify_recall_audio(ed,log,metadata)

    def test_monitor_requires_same_contact_and_both_attacks(self):
        for dx in (False,True):
            report={"android_tap":[134,512]}
            if dx:
                report["mono_id"]=1823063846
            label1,label2=("C4+G4","C4") if dx else ("C4","G4")
            trace="ANDROID_COMPOSITOR_OK x=134 y=512 changedPixels=33\n"
            notes=[dict(note=label1,recognized_windows=9,end_s=1.2),
                   dict(note=label2,recognized_windows=8,start_s=3.0)]
            monitor=dict(verified=True,sample_rate_hz=48000,channels=2,window_frames=2048,
                         notes=notes,longest_quiet_spans_ms=[512,128,384])
            self.assertEqual(verify_monitor(trace,monitor,report)["note_windows"],[9,8])
            for bad in (trace+trace,trace.replace("134","135"),trace.replace("33","2")):
                with self.assertRaises(ValueError):
                    verify_monitor(bad,monitor,report)
            for change in (dict(verified=False),dict(sample_rate_hz=44100),dict(channels=1),
                           dict(window_frames=512),dict(longest_quiet_spans_ms=[512,85,384]),
                           dict(notes=list(reversed(notes))),dict(notes=notes[:1]),
                           dict(notes=[notes[0],dict(notes[1],recognized_windows=5)]),
                           dict(notes=[notes[0],dict(notes[1],start_s=.8)])):
                with self.assertRaises(ValueError):
                    verify_monitor(trace,dict(monitor,**change),report)

    def test_reject(self):
        for old,new in (("pitch=67","pitch=60"),("bypass=1","bypass=0"),("endEdit","beginEdit"),
                        ("5248","5247"),("batches=14","batches=13"),("cycle=1","cycle=2")):
            with self.assertRaises(ValueError):
                verify(EDITOR.replace(old,new),LAUNCH)
        for old,new in (("seq=300","seq=299"),("1210000","48000"),("1343488","1343487"),
                        ("route=2","route=none"),("SEND N","SEND C"),("FRAME_BEFORE","FRAME_AFTER")):
            with self.assertRaises(ValueError):
                verify(EDITOR,LAUNCH.replace(old,new))
        with self.assertRaises(ValueError):
            verify(EDITOR,LAUNCH+LAUNCH)


if __name__ == "__main__":
    unittest.main()
