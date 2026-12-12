# Built-in instruments and mixing

These are Ayaori's own processors, not wrappers for FL Studio. No licensed
instrument, image or preset from another DAW is distributed with the project.
The project's workflow reference is the **behavior** in the [FL Studio manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/).
This is a design brief, not a feature checklist:

* [SoundFont Player](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/SoundFont%20Player.htm): keep a bank loaded while changing
  its bank/program patch by name. Don't conflate a patch change with opening
  a different file.
* [Parametric EQ 2](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Parametric%20EQ%202.htm):
  seven draggable bands, wheel bandwidth, per-band reset and fine adjustment.
  Show the **calculated** response. Don't present it as a live FFT.
* [Delay 3](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Delay%203.htm):
  independent dry and wet output levels, note sync or milliseconds, feedback
  distinct from the first return, and alternating stereo repeats. Bound feedback
  below self-oscillation. When synced, follow song time, not just the starting BPM.
* [Limiter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Limiter.htm):
  distinguish compressor threshold/ratio and limiter ceiling. Show gain reduction
  independently of output peaks. A sample-peak guard is not a true-peak meter.
* [Balance](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Balance.htm):
  a small gain and balance stage, separate from the channel fader.

Use original typography, artwork, layout and lighting. Keep device controls
in the mixer's rack, never over the arrangement.
