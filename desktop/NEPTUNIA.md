# Neptunia + MIDI Out

Neptunia is an optional download. This build supports the separately
released **Neptunia 1.0.0 ABI 2** as an explicit external effect on a track
or mixer bus. Add its downloaded `.ayplug` directory to a configured
plug-in folder and rescan. Select the track, group or Master, click any
empty numbered slot and choose **Neptunia**. You can also search via
**+ Plug-in**. It is not an instrument or a MIDI Out insert.

Check the package fingerprint against a trusted distribution before
authorizing the processor. Reusing the same installation reuses the
permission for this session. Choose **Remember this exact installation**
to keep it after restarting Studio. A changed package or folder needs
a new approval.

The stable slot keeps Mix, power, ordering, eight pitch/formant settings,
MIDI In port and the exact binary hash in the project. The installed
binary and the local trust grant do not travel with the project. Missing
or unapproved processors play the dry signal; an audio export refuses
to silently omit one. Reinstall that exact binary and choose **Replace**
on the same slot to approve and relink it without discarding parameters.
The name in the list has an `AyPlug` suffix for the external variant.

The 1.0.0 release has no independent editor binary. Clicking the external
slot opens Studio's modeless pitch/formant window for that slot. It
provides the same controls without launching a separate Qt install,
viewer or plugin host. The plug-in's own telemetry is not exposed by
the published release. The original built-in slot remains available
when reopening legacy projects; it is never used as a fallback for
a missing external plug-in.

To try an existing built-in project instead, download the **AyaoriStudio-FX-proof**
artifact from a successful Windows Studio run and open `proof-neptunia/`.

Use a **single, dry, pitched voice** as the sound source; draw the melody
on a separate, silent track. Neptunia follows one target note at a time.
It does not generate a voice or extract one from a mix. The demonstration
uses an original synthesized vowel, not a game sample.

## Hear it in under a minute

1. Open **Vocal-Routing.ayaori** from the proof folder. Play
   the two-second loop. You should hear four notes: E4, C4, G4 and D4.
2. **F9** → select the **Vowel** channel → click the **Neptunia** name
   in the FX list. Its own window opens; click the same name to bring it
   back to the front. The pitch pointer follows actual processing. The centre
   position of the editable Pitch dial remains your *manual* transpose.
3. Switch MIDI In from **17** to **18**. The take stays at A3 because there
   is no matching sender. Switch back to 17. Try Formant at +3.50 or −4.00
   semitones, then Pitch at +2.00. Double-click a knob to reset it.
4. Return to the arrangement and double-click the **MIDI Out** pattern.
   Move a note and replay. No separate synth doubles the melody. Use
   **Save As** for a variation.

## Hear a note override the key

Open **Auto-Scale.ayaori**. **Auto** is on and the insert is
set to **C Natural Minor**. The first MIDI note is E natural, even though
the key contains E flat. On beat two the notes leave a deliberate gap:
listen as the voice returns to B flat (shown as A#3). The remaining
targets are G and D.

Try **Harmonic Minor** for the gap to land on A flat, or **Major** for A.
Turn **Auto** off to hear the original A, 23 cents sharp, in the gap.
The MIDI notes still win. Adjust **Tonic** and **Scale** independently
per insert in the Neptunia window. They never
rewrite the MIDI pattern or change the piano roll's scale highlighting.

## Start with your own take

- Open a copy of the demo project. In **Browser → Files**, drag a short,
  clean WAV onto the existing **Vowel** track and confirm replacement.
  Clear the old trigger note before placing a new one. Right-click its empty A pattern and choose **Place WAV
  at original pitch in A**. This creates a single root-key note covering
  the recording, rounded up to the next grid step using the tempo map.
  It never replaces existing notes. If the take is longer than the source
  pattern, grow the source first or use a shorter excerpt. The default
  source is 16 quarter notes (8 seconds at 120 BPM), not a project
  limit. This is a sample trigger, not a
  time-stretching audio lane. You can also draw the root note by hand.
- Use the existing **MIDI Out** track or create one with **Add → MIDI Out**.
  Click the port number in that track's header. Internal ports are **1–256**,
  independent of MIDI channels and physical devices. Right-click →
  **MIDI Out port…** works too. Port 1 is the initial value at both ends.
- Double-click an empty pattern on MIDI Out and draw **plain notes**
  over the vocal. Return to the arrangement with **F7**.
- Select the **audio** track, press **F9** and click the existing
  **Neptunia** slot. Match MIDI In to the sender's port.
- Press Space. The input must be audible and a MIDI note must overlap it.
  If not, check the two ports, the mute and device switches, the loop and
  the insert's Mix. A MIDI Out track has no audible preview and exports a
  silent audio stem; the normal MIDI file export still contains its notes.
  Internal port assignments are saved in the project, not the MIDI file.

## How the controls interact

- **Correction** controls how far the detected fundamental is pulled
  towards the target. During a held MIDI note that note takes priority.
  With several held notes, the last attack wins; releasing it returns to
  the preceding held note. All matching senders share the target stack.
- **Auto** is optional. Off (default): between notes the natural melody
  returns. On: voiced input moves towards a nearby scale degree. Pick a
  **Tonic** (C through B) and **Major**, **Natural Minor** or **Harmonic
  Minor**. **Chromatic** uses all twelve notes, regardless of the stored
  tonic. MIDI targets override the key, even outside the scale. Unvoiced
  sections are not forced onto a note.
- **Speed** shapes correction response. **Glide** joins overlapping
  targets in semitones. Try 0–10 ms for a hard step and more for slurs.
- **Pitch** adds up to ±12 semitones after correction. **Formant** moves
  the spectral envelope independently of the fundamental. Try a modest
  positive shift on a bright vowel. Raising both controls to their limits
  can sound synthetic, particularly on very high or breathy material.
- Each active Neptunia adds about **24 ms** of analysis delay. Studio
  aligns paths and the dry/wet blend, primes the live sink after a seek,
  and compensates offline WAV exports. This is not a zero-latency monitor.
  Recordings, microphone input, chord generation, voice cloning and the
  separate polyphonic Voice Synth mode are outside this effect.

## Implementation and scope

The reference is the monophonic *MIDI To Pitch Adjust* workflow in the
[Reason 12 Neptune manual](https://docs.reasonstudios.com/reason12/neptune-pitch-adjuster-and-voice-synth).
This is an independent effect, not a replica of the device or a promise of
identical sound. The overlap policy, control ranges and DSP are Ayaori's.
The [standalone Neptunia source](https://github.com/Nyan33/ayaori-neptunia)
also builds an AyPlug 2 effect. In Studio the same engine and Qt panel are
compiled in; ABI 2 itself supplies neither this editor nor Studio's port
selector and latency handling. See [source provenance](../third_party/neptunia/SOURCE.md).

To smoke-test a build, run
`AyaoriStudio --smoke-neptunia <empty-output-folder>` under a Qt GUI or
offscreen platform. It creates its own recording and project in a
temporary library. The output folder receives both portable examples,
screenshots, an unprocessed reference and matching/mismatching-port WAVs.
No audio hardware or network connection is required.
