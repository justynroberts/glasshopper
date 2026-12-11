#!/usr/bin/env python3
# MIT License - Copyright (c) fintonlabs.com
"""Plays the board through its test commands and checks the MIDI it sends.

Needs a TF card: the project on the board is saved to slot 16 first and loaded
back at the end. Uses pattern 15 and the FX track. Takes about two minutes.

    .venv/bin/python tools/hwtest.py
"""
import math
import statistics
import sys
import time

import rtmidi

from touch import sysex

HEAD = [0xF0, 0x7D, 0x43, 0x59, 0x44]
CH = 7  # the FX track
results = []


def port(m):
    return next(i for i, p in enumerate(m.get_ports()) if "CYDSynth" in p)


out = rtmidi.MidiOut()
out.open_port(port(out))
inp = rtmidi.MidiIn(queue_size_limit=20000)
inp.open_port(port(inp))
inp.ignore_types(True, False, True)


def tap(x, y, hold=0.06, gap=0.35):
    out.send_message(sysex(x, y, True))
    time.sleep(hold)
    out.send_message(sysex(x, y, False))
    time.sleep(gap)


def view(v, track=14):
    out.send_message(HEAD + [4, v, track, 0xF7])
    time.sleep(0.7)


def listen(seconds):
    """[(time, bytes)] for everything but clock; clock times separately."""
    while inp.get_message():
        pass
    t = None
    events, clocks, end = [], [], time.time() + seconds
    while time.time() < end:
        m = inp.get_message()
        if not m:
            time.sleep(0.0003)
            continue
        t = 0.0 if t is None else t + m[1]
        (clocks if m[0][0] == 0xF8 else events).append(t if m[0][0] == 0xF8 else (t, m[0]))
    return events, clocks


def ons(events, ch=CH):
    return [(t, m[1], m[2]) for t, m in events if m[0] == 0x90 | (ch - 1) and m[2]]


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("PASS  " if ok else "FAIL  ") + name + (f"  ({detail})" if detail else ""), flush=True)


pad = lambda i: (54 + (i % 4) * 104, 89 + (i // 4) * 66)
pat = lambda i: (33 + (i % 8) * 59, 87 + (i // 8) * 60)
act = lambda i: (33 + i * 59, 282)
slot = lambda i: (45 + (i % 4) * 87, 89 + (i // 4) * 66)
cell = lambda i: (61 + (i % 4) * 119, 83 + (i // 4) * 51)
mode = lambda i: (61 + i * 119, 291)
order = lambda i: (61 + (i % 4) * 119, 151 + (i // 4) * 50)
group = lambda i: (33 + i * 59, 83)
rhythm = lambda i: (61 + (i % 4) * 119, 136 + (i // 4) * 52)
PLAY = (36, 29)


def play():
    tap(*PLAY)


def files(side):
    view(5)
    tap(*slot(15))
    tap(414, 89 + side * 66, gap=1.5)
    if side == 1:
        tap(414, 89 + side * 66, gap=1.5)  # "replace?" when the slot is in use


def clear_pattern():
    view(4)
    tap(*act(6), gap=0.3)
    tap(*act(6), gap=0.5)


def main():
    if listen(1)[1]:
        sys.exit("The board is playing. Stop it first.")
    files(1)
    print("project saved to slot 16")
    view(4)
    tap(*pat(14))
    clear_pattern()

    # Straight sixteenths, whatever swing the project has (the card puts it back)
    view(3)
    tap(440, 108)
    for _ in range(5):
        tap(62, 250)
    tap(300, 250)
    view(0)
    for i in range(4):
        tap(*pad(i))
    play()
    ev, clk = listen(8)
    bpm = 60 / (24 * (clk[-1] - clk[0]) / (len(clk) - 1))
    step = 15 / bpm
    n = ons(ev)
    gaps = [b[0] - a[0] for a, b in zip(n, n[1:]) if b[0] - a[0] < step * 1.5]
    check("sixteenths", abs(statistics.mean(gaps) - step) < 0.001 and max(gaps) - min(gaps) < 0.006,
          f"{bpm:.2f} bpm, step {step*1000:.1f} ms, got {statistics.mean(gaps)*1000:.1f}, "
          f"range {min(gaps)*1000:.1f}-{max(gaps)*1000:.1f}")
    on_now = {}
    for t, m in ev:
        if m[0] & 0xF0 == 0x90 and m[2]:
            on_now[(m[0] & 15, m[1])] = t
        elif m[0] & 0xE0 == 0x80:
            on_now.pop((m[0] & 15, m[1]), None)
    check("every note ends", len(on_now) <= 4, f"{len(on_now)} still sounding when the capture stopped")

    # Swing 50% -> 60%: odd steps a fifth of a step late
    view(3)
    tap(440, 108)
    tap(*(418, 250))
    tap(*(418, 250))
    ev, _ = listen(8)
    n = ons(ev)
    gaps = [b[0] - a[0] for a, b in zip(n, n[1:]) if b[0] - a[0] < step * 1.5]
    long_, short = [g for g in gaps if g > step], [g for g in gaps if g <= step]
    check("swing 60%", long_ and short and abs(statistics.mean(long_) - step * 1.2) < 0.0025
          and abs(statistics.mean(short) - step * 0.8) < 0.0025,
          f"long {statistics.mean(long_)*1000:.1f} (want {step*1200:.1f}), short {statistics.mean(short)*1000:.1f} (want {step*800:.1f})"
          if long_ and short else f"gaps {len(gaps)}")
    tap(62, 250)
    tap(62, 250)

    # Repeats and chance, in the step editor
    play()
    view(0)
    for i in range(1, 4):
        tap(*pad(i))
    tap(*pad(0))  # off; the hold below turns it back on and opens the editor
    tap(*pad(0), hold=0.7)
    tap(432, 108)  # repeat -> value panel
    for _ in range(3):
        tap(418, 120)
    tap(355, 250)
    play()
    ev, _ = listen(6)
    n = ons(ev)
    gaps = [b[0] - a[0] for a, b in zip(n, n[1:]) if b[0] - a[0] < step]
    check("4 repeats", len(gaps) > 6 and abs(statistics.mean(gaps) - step / 4) < 0.001,
          f"{len(n)} notes, {statistics.mean(gaps)*1000:.1f} ms apart (want {step*250:.1f})" if gaps else f"{len(n)} notes")
    play()
    tap(432, 108)
    for _ in range(3):
        tap(62, 120)
    tap(355, 250)
    tap(336, 108)  # chance
    for _ in range(4):
        tap(62, 120)
    tap(355, 250, gap=0.6)
    play()
    ev, clk = listen(60)
    bars = len(clk) / 96
    got = len(ons(ev)) / bars
    check("50% chance", 0.25 < got < 0.75, f"played in {got*100:.0f}% of {bars:.0f} bars")
    play()
    clear_pattern()

    # Chords
    view(3)
    tap(43, 250)  # lead -> chord
    view(1)
    for row in (1, 3, 5):
        tap(46 + 11, 76 + row * 32)
    play()
    ev, _ = listen(5)
    n = ons(ev)
    groups = []
    for t, note, _ in n:
        if groups and t - groups[-1][0] < 0.02:
            groups[-1][1].append(note)
        else:
            groups.append((t, [note]))
    check("chord", len(groups) > 1 and all(len(g[1]) == 3 for g in groups), f"{groups[0][1] if groups else 'nothing'}")

    # Arp and rhythms on that chord (step 1, held to the end of the bar)
    chord_notes = sorted(groups[0][1])
    view(16)
    tap(*order(1))  # up
    ev, _ = listen(6)
    n = ons(ev)
    gaps = [b[0] - a[0] for a, b in zip(n, n[1:])]
    seq = [x[1] for x in n]
    rises = sum(chord_notes.index(b) == (chord_notes.index(a) + 1) % 3 for a, b in zip(seq, seq[1:]) if a in chord_notes and b in chord_notes)
    check("arp up", set(seq) == set(chord_notes) and rises >= len(seq) * 0.85 and abs(statistics.mean(gaps) - step) < 0.001
          and max(gaps) - min(gaps) < 0.006, f"{seq[:8]}, range {min(gaps)*1000:.1f}-{max(gaps)*1000:.1f} ms")
    tap(*order(0))
    tap(240, 90)  # library
    tap(*group(4))
    tap(*rhythm(0))  # son 3-2, whole chords
    ev, _ = listen(8)
    n = ons(ev)
    hits = []
    for t, note, _ in n:
        if not hits or t - hits[-1][0] > 0.02:
            hits.append((t, set()))
        hits[-1][1].add(note)
    g = [round((b[0] - a[0]) / step) for a, b in zip(hits, hits[1:])]
    son = [3, 3, 4, 2, 4]
    check("son clave on the chord", all(len(h[1]) == 3 for h in hits[1:-1]) and
          any(all(x == son[(i + r) % 5] for i, x in enumerate(g)) for r in range(5)), f"gaps in sixteenths {g[:10]}")
    tap(*group(6))
    tap(*rhythm(0))  # climb
    seq = [x[1] for x in ons(listen(4)[0])]
    check("climb riff", set(seq) == set(chord_notes + [chord_notes[0] + 12]), f"{seq[:8]}")
    tap(62, 293)  # none
    waits = []
    for _ in range(4):  # switched on at any point in the bar, it joins the chord already playing
        tap(62, 293, gap=0.53)
        out.send_message(sysex(*rhythm(0), True))
        t0 = time.time()
        while inp.get_message():
            pass
        while time.time() - t0 < 3:
            m = inp.get_message()
            if m and m[0][0] == 0x90 | (CH - 1) and m[0][2]:
                break
        waits.append(time.time() - t0)
        out.send_message(sysex(*rhythm(0), False))
        time.sleep(0.2)
        tap(62, 293)
    check("arp joins in mid-bar", max(waits) < step * 2 + 0.1, "waited " + ", ".join(f"{w*1000:.0f}" for w in waits) + " ms")
    tap(418, 293)  # done
    ev, _ = listen(4)
    check("arp off again", len(ons(ev)) <= 9, f"{len(ons(ev))} notes")
    for _ in range(17):  # seventeen changes back to before the arp
        view(10)
        tap(298, 281, gap=0.4)

    # Undo twice, redo once
    view(10)
    tap(298, 281, gap=0.5)
    tap(298, 281, gap=0.5)
    n = {x[1] for x in ons(listen(3)[0])}
    tap(298, 281, hold=0.7, gap=0.5)
    n2 = {x[1] for x in ons(listen(3)[0])}
    check("undo twice, redo once", len(n) == 1 and len(n2) == 2, f"{len(n)} then {len(n2)} notes")

    # Solo
    view(6)
    tap(*mode(2))
    tap(*cell(0))
    n = ons(listen(3)[0])
    tap(*mode(2))
    n2 = ons(listen(3)[0])
    check("solo another track, then clear", not n and n2)

    # An empty pattern must not take over
    view(4)
    tap(*pat(13))
    n = ons(listen(5)[0])
    check("empty pattern tapped while playing", bool(n), f"{len(n)} notes still playing")
    tap(*pat(14))

    # Recording: hold play, send a note on the beat
    tap(*PLAY, hold=0.7, gap=0.3)
    inp_note = 95
    ticks = 0
    while ticks < 97:  # line up with the bar roughly, then play
        m = inp.get_message()
        if m and m[0][0] == 0xF8:
            ticks += 1
    out.send_message([0x90, inp_note, 111])
    time.sleep(step * 2)
    out.send_message([0x80, inp_note, 0])
    time.sleep(0.3)
    tap(*PLAY, gap=0.3)  # recording off, still playing
    ev, _ = listen(5)
    hits = [x for x in ons(ev) if x[1] == inp_note]
    offs = [t for t, m in ev if m[0] == 0x80 | (CH - 1) and m[1] == inp_note]
    length = next((o for o in offs if hits and o > hits[0][0]), 0) - (hits[0][0] if hits else 0)
    check("recorded note plays back", len(hits) >= 2 and hits[0][2] == 111, f"{len(hits)} times, velocity {hits[0][2] if hits else '-'}")
    check("recorded length", abs(length - step * 2) < step * 0.35, f"{length*1000:.0f} ms (played {step*2000:.0f})")
    play()

    # Card round trip: the project comes back, the test pattern is gone
    files(2)
    view(4)
    tap(*pat(14))
    play()
    n = ons(listen(3)[0])
    play()
    check("project loaded back from the card", not n)
    tap(*pat(0))
    view(0, 0)
    print(f"{sum(results)} of {len(results)} passed")
    sys.exit(not all(results))


if __name__ == "__main__":
    main()
