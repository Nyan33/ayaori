# Android Live Keys · physical acceptance

This is a private lab, not a distributable APK or an Android Studio port.

## Tested configuration

- One physical ARM64 device running Android 14, SELinux Enforcing, ordinary
  app UID with no effective capabilities, target API 35, separate installation.
- Windows worker SHA-256 `642565e16be07935b10f421b5121d104367252e1b4a7d6347771cffacb407ba6`.
  Dexed 1.1.1 Windows x64 SHA-256
  `1bba6da0ed613c990d2233b62afea93de5c46f197a78c3bbaf01d881a5508378`.
  See `pack.py` for the exact Box64/Wine hashes.
- PCM float stereo, 48 kHz, 256-frame processing blocks. AudioTrack reported
  4,810 frames, performance mode 1, route type 2 (built-in speaker) and
  volume step 8. No microphone or loopback recording.

## What happened

Android input sent real touchscreen events to the foreground keyboard
through the device's test bridge. These were not physical fingers, a MIDI
controller, direct IPC injection or a built-in test melody. Each press and
release was matched to the same event in the order-confirmed worker reply.
The pre-output windows below each contain 4,096 returned frames. The meters
use the left channel for pitch magnitude and both channels for peak.

| Session / action | C4 magnitude | G4 magnitude | Stereo peak after release |
| --- | ---: | ---: | ---: |
| Cold / C4 | 0.11399145 | 0.00170582 | 2.94e-13 |
| Same worker / G4 | 0.00116514 | 0.11328540 | 7.32e-14 |
| Fresh worker / C4 | 0.11399145 | 0.00170582 | 3.70e-13 |

The first Stop closed the original worker cleanly after 11,659 packets
and four input edges. The playback head had advanced 2,979,840 frames
(62.08 s including idle silence). Start reused the private runtime files,
not the old worker. Its new process handled two more edges and also closed
cleanly after 937 packets, with 235,008 frames of output progress (4.896 s).
Both sessions reported **zero AudioTrack underruns**.

## Limits

A reported output route and advancing playback head do not prove what
a listener heard. Across the six input edges, the event-to-worker-reply
interval was 1.419–9.777 ms. At the corresponding completed writes, the
number of frames submitted minus the reported playback head was
4,672–4,736 frames (about 97–99 ms). The latter is approximate queue
occupancy including the new block, not an acoustic measurement. These
figures must not be presented as end-to-end latency or a guarantee of
low-latency performance. A smaller queue with measured headroom is a
separate experiment.

Only this fixture and single sequential phone gestures are covered by
the physical pass. Polyphony and slides passed the separate host-side
tests. External MIDI, a physical finger, effect chains, recording, other
VST3s, project integration, screen rotation and headphone changes were
not verified on the phone.
