# Interaction decisions

The reference is the task, not the skin. No external icons, samples or UI assets.

| Source | Decision for this prototype |
| --- | --- |
| [FL Studio: Playlist](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm) and [Piano roll](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm) | Keep a split view for context; F7 expands just the roll. A meter marker changes counting, never the positions of notes. |
| [FL Studio: Automation clips](https://www.image-line.com/fl-studio-learning-content/fl-studio-online-manual/html/playlist_automationclip.htm) | Tempo, gain and mute use one clip and detail editor per parameter. Make the automated state visible at the control. No competing tempo window. |
| [Bitwig: Common Browser Elements](https://www.bitwig.com/userguide/latest/common_browser_elements/) | Browsing, previewing and committing must be distinct operations. A preview must not change playback position, dirty the project or consume Undo. |
| [Live: Managing files and sets](https://www.ableton.com/en/manual/managing-files-and-sets/) | Separate application preferences from song state. Put render range and source in File → Export. |
| [Cubase: Audio mixdown](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/export_audio_mixdown/export_audio_mixdown_to_audio_files_mixing_down_t.html) | Make aligned stems a single operation, not a series of manual solos and bounces. |

Keep depth on tactile controls and leave the browser, timeline and note grid flat.
No wordmark in the editor. Track headers are names and level states, not instrument cards.
F9 has its own mixer surface. Compact touch mode prioritizes one editor at a time.
These are design constraints; see the verified workflow in the README for shipped scope.
