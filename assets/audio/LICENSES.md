# Audio licences

Every file here is a real recording, not a synthesised one. Each line names the file, its author,
where it came from, and the licence that was read on that page before the download.

| file | author | source | licence |
|---|---|---|---|
| footsteps-grass.ogg | Fantozzi (via freesound pack 10338, uploaded by the OpenGameArt submitter) | https://opengameart.org/content/fantozzis-footsteps-grasssand-stone | CC0 1.0 (public domain) |
| ui-button-1.ogg | submitted to OpenGameArt as "UI Sounds" (author field on the page) | https://opengameart.org/content/ui-sounds (file sounds_2.zip) | CC0 1.0, per the page's License(s) block; the attribution field is empty |
| ui-button-2.ogg | same pack | same | CC0 1.0 |
| ui-on.ogg | same pack | same | CC0 1.0 |
| ui-off.ogg | same pack | same | CC0 1.0 |
| ui-complete.ogg | same pack | same | CC0 1.0 |
| amb-cavern.ogg | "Loopable Dungeon Ambience", OpenGameArt | https://opengameart.org/content/loopable-dungeon-ambience | CC0 1.0 |
| amb-industrial.ogg | "Factory ambiance", OpenGameArt | https://opengameart.org/content/factory-ambiance | CC0 1.0 |
| amb-rooftops.ogg | "Busy but Calm Street", OpenGameArt | https://opengameart.org/content/busy-but-calm-street | CC0 1.0 |
| menu-loop.ogg | "Simple menu/background music loop", OpenGameArt | https://opengameart.org/content/simple-menubackground-music-loop | CC0 1.0 |
| sfx-jump.ogg, sfx-land.ogg, sfx-tag.ogg, sfx-tagged.ogg, sfx-frozen.ogg, sfx-countdown.ogg, sfx-round-start.ogg, sfx-round-end.ogg | "25 sounds from Avalanche minigame", OpenGameArt (Character/jump, Character/step_solid, Character/hit0, Character/hit1, Misc/spell0, Menu/menu_change, Misc/jingle, Menu/menu_select) | https://opengameart.org/content/25-sounds-from-avalanche-minigame | CC0 1.0 |
| amb-forest.mp3 | "Forest Ambience", OpenGameArt | https://opengameart.org/content/forest-ambience | CC0 1.0 |

## Notes

- `footsteps-grass.ogg` is 4.19 s of 12 single footsteps, 44.1 kHz stereo Vorbis. It is a set of
  one-shots, not a loop: the game will pick a step at random for a footstep event rather than
  looping the file. No loop seam applies to it.
- `wav/` holds the same recordings converted for the mixer: 44.1 kHz, mono, 16-bit PCM, which is
  the format a simple SDL audio callback can mix without a decoder. The `.ogg` originals are kept
  beside them as the source of truth.
- The five `ui-*.ogg` files are single UI clicks (0.86 s to 3.43 s). They are one-shots for menu
  clicks, countdown ticks and the round start / round end sting. No loop seam applies.
## Loop seams, measured not assumed

Decoded to 44.1 kHz mono 16-bit and measured on the samples (seam step is the jump between the
last and first sample as a fraction of that file's peak; trailing silence is anything below 1% of
peak at the end):

| file | length | seam step | trailing silence | action |
|---|---|---|---|---|
| amb-forest | 44.74 s | 0.018 of peak | 0 ms | loops as it is, smallest bed of the four |
| amb-cavern | 94.31 s | 0.003 of peak | 0 ms | loops as it is |
| amb-industrial | 123.00 s | 0.029 of peak | 0 ms | 20 ms crossfade applied -> `wav/amb-industrial-faded.wav`, seam step 0.0234 of peak |
| amb-rooftops | 119.30 s | 0.000 but 3.94 s of silence at the end and 59 ms at the start | 3944 ms | trimmed to `wav/amb-rooftops-trimmed.wav`, 115.30 s, seam step now 0.021 |
| menu-loop | 119.78 s | 0.000 but 1.51 s of silence at the end | 1506 ms | trimmed to `wav/menu-loop-trimmed.wav`, 118.28 s, seam step now 0.022 |

Nothing is looping yet because nothing plays yet. These numbers are the seam measurements the
mixer will have to respect, and the two trimmed files are the ones to loop.

- Files still to source for phase 8: jump, land, tag, tagged, frozen. Countdown ticks, round
  start and round end can come from the UI pack already here (on/off/button/complete).
- All four map beds (forest, industrial, rooftops, cavern) and the menu loop are sourced and their
  seams measured.
