# User guide

## Getting around

![The menu](images/menu.png)

The top bar is always there: **play**, **tempo**, the **current track**, and the **menu**. Tap the menu key and then a page, or keep your finger down, slide to the page and let go.

A tap on a dial never changes it. It opens a panel with big −/+ keys; hold one to repeat. To change a dial in place, drag it.

## Pads

![Pads](images/pads.png)

Each pad is a step. Tap to turn it on or off, or drag across several. **Hold a pad** to edit it. The keys on the right are bars, for tracks longer than 16 steps.

### Editing a step

![Step editor](images/step.png)

Note, velocity, length, **chance** (how often it plays) and **repeat** (up to four quick hits).

## Notes

![Notes](images/notes.png)

Tap the grid to place notes. Drag the note names on the left to move up and down, or tap one to hear it. With a key set, the grid only shows notes in that key.

On a **chord** track, each step holds up to four notes. Set the type with the first key on the track page: drum, lead, chord.

![Key and scale](images/key.png)

The key itself is also set from the track page.

## Arp and rhythms

![Arp](images/arp.png)

Menu > **arp**, for lead and chord tracks. Your steps say which chord is held; this page says how it is played. The small **arp** beside the track name shows that it's on.

Put one chord on step 1, press play, then try things: every change is heard at once.

- **The box at the top** is the rhythm. Tap it for the library, or use the keys either side to go through one by one.
- **The eight keys** are the order of the notes:
  - **chord** (or **note** on a lead track): everything together
  - **up**, **down**, **up down**
  - **played:** the order you put the notes in
  - **pedal:** back to the lowest note every other time
  - **in out:** lowest, highest, and on towards the middle
  - **random**
- **speed**, **octaves** (how far it climbs) and **length** (of each note)
- **hold:** lit, a chord plays until the next one. Unlit, it plays for the step's own length.
- **restart:** lit, every chord starts the rhythm from its beginning. Unlit, the rhythm runs with the bar.

To turn it off, choose **chord** and the rhythm **none**.

![Rhythm library](images/rhythms.png)

There are 96 rhythms in eight groups. Taller bars are louder, and joined bars are held. In **riffs** and **bass**, the height is the note instead: each hit names its chord note, so the order keys have nothing to do. On a single note, riffs use the note and its fifth.

Arp settings belong to the track in this pattern, so a verse and a chorus can differ. Copy and undo include them. Repeats on a step don't apply while the arp is on.

## Velocity and automation

![Automation](images/automation.png)

Draw with a finger. The first lane is velocity; the other two send control changes, cutoff (CC 74) and resonance (CC 71) unless you change them in **setup**. Smooth lanes slide from point to point, stepped lanes jump. Drag below zero to remove a point.

Your synth has to listen to that control number. In Ableton Live, use MIDI Map and draw a little to teach it.

## Track

![Track page](images/track.png)

MIDI channel, program, root note, length, speed and swing. Swing applies to every track. **pgm** sends the program number to the synth now; it is also sent on play.

### Tools

![Tools](images/tools.png)

- **length, hits, rotate:** spread hits evenly over the track (a euclidean rhythm)
- **random:** new notes, in the key if one is set
- **double:** repeat the track to make it twice as long
- **shift:** move everything one step left or right

## Tracks

![Tracks](images/tracks.png)

Choose what a tap does along the bottom: **select**, **mute**, **solo** or **rename**. Holding a track mutes it in any of them. Tap **solo** twice to bring everyone back.

## Patterns and songs

![Song](images/song.png)

The 16 pads at the top are patterns. While playing, the one you tap starts when the current one ends. An **empty pattern** opens for editing but doesn't take over until you tap it again.

The strip below is the song. **add** puts the current pattern after the selected entry. Switch between **loop** and **song** with the first key.

## Undo

Every edit to a pattern can be undone, 40 steps back, from the menu, tools or song page. On the tools and song pages, **hold undo to redo**. Track settings such as channel and name aren't covered.

## Recording

1. Pick the track to record into.
2. **Hold play** until it turns into a red **rec** key.
3. Play your keyboard. Each note lands on the nearest step.
4. Tap **rec** to stop recording; playback goes on.

The keyboard has to reach the board: route it to the CYDSynth output in your DAW, or connect a Bluetooth MIDI keyboard. With a drum track selected, notes go to whichever drum track has that sound.

## Saving

The project saves itself two seconds after your last edit. While playing, it saves to the **TF card** instead, because writing to the board's own memory would disturb the timing. An orange **unsaved** means the last edits are only in memory; without a card it stays until you stop.

![Files](images/files.png)

The files page keeps 16 separate projects on the card.

## Setup

![Setup](images/setup.png)

- **clock source:** internal, or external to follow incoming MIDI clock and start/stop
- **send clock:** MIDI clock and start/stop to whatever is listening
- **theme:** glass, flat or studio
- **motion:** turns animations off
- **update:** puts the board in update mode, ready for [the website's installer](https://justynroberts.github.io/glasshopper/#install) or an upload

| Glass | Flat | Studio |
|---|---|---|
| ![Glass](images/pads.png) | ![Flat](images/theme-flat.png) | ![Studio](images/theme-studio.png) |

## Ableton Live

To play Live's instruments:

1. Settings > Link, Tempo & MIDI: turn on **Track** for the CYDSynth *input*.
2. On a MIDI track set MIDI From to CYDSynth and the channel of the track you want: 10 for drums, 2 for bass and so on. Set Monitor to **In**.

To make the board follow Live's tempo (not confirmed yet):

1. In the same settings turn on **Sync** for the CYDSynth *output*.
2. On the board set **clock source** to external, then press play in Live.

To make Live follow the board, turn on **Sync** for the CYDSynth *input* and keep the board's clock internal.

## Bluetooth

![Bluetooth](images/bluetooth.png)

For a synth with BLE MIDI, such as the M-VAVE FM-1:

1. Turn on Bluetooth on the synth, and make sure no phone or computer is connected to it.
2. Menu > setup > bluetooth, then **radio off** to turn it on. It searches for five seconds.
3. Tap the synth. The board remembers it and reconnects by itself.

USB and Bluetooth both send all the time. Notes played on the Bluetooth instrument can be recorded.

## No sound?

- **Is the track muted, or is another one soloed?** Look for a hollow circle on the tracks page.
- **Does the channel match?** The channel is under the track name; your DAW track must listen to it.
- **Is MIDI arriving?** The setup page counts messages sent. If the count rises and the DAW sees nothing, check its MIDI input settings.
- **Still nothing?** Unplug the board and plug it back in.
