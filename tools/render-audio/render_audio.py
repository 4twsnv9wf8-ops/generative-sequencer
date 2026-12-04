#!/usr/bin/env python3
"""Preview synthesiser: turns a genseq .mid file into audio you can play anywhere.

    python3 tools/render-audio/render_audio.py renders/reich_phase.mid -o reich_phase.m4a

A plain listening aid, not part of the instrument: each MIDI channel gets a simple
additive tone (struck and decaying for short notes, sustained for long ones), a
fixed stereo position and a shared room reverb. Writes .wav, or .m4a/.mp3 through
ffmpeg. Requires numpy.

--delay MS adds the external delay a scene describes (its "delay" block), so a
delay-aware scene can be heard as intended: --feedback and --level as in the scene,
--delay-channels lists the MIDI channels (1-16) sent to it (default: all).
"""
import argparse, os, struct, subprocess, sys, tempfile, wave
import numpy as np

SR = 44100


def read_varlen(data, i):
    v = 0
    while True:
        b = data[i]; i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i


def parse_midi(path):
    data = open(path, "rb").read()
    if data[:4] != b"MThd":
        sys.exit("not a MIDI file")
    _, ntracks, division = struct.unpack(">HHH", data[8:14])
    i = 8 + struct.unpack(">I", data[4:8])[0]
    events, tempos = [], [(0, 500000)]
    for _ in range(ntracks):
        assert data[i:i + 4] == b"MTrk"
        end = i + 8 + struct.unpack(">I", data[i + 4:i + 8])[0]
        i += 8; tick = 0; status = 0
        while i < end:
            d, i = read_varlen(data, i); tick += d
            b = data[i]
            if b == 0xFF:
                kind = data[i + 1]; ln, j = read_varlen(data, i + 2)
                if kind == 0x51:
                    tempos.append((tick, int.from_bytes(data[j:j + 3], "big")))
                i = j + ln; continue
            if b in (0xF0, 0xF7):
                ln, j = read_varlen(data, i + 1); i = j + ln; continue
            if b & 0x80:
                status = b; i += 1
            hi = status & 0xF0
            n = 1 if hi in (0xC0, 0xD0) else 2
            d1 = data[i]; d2 = data[i + 1] if n == 2 else 0
            i += n
            if hi in (0x80, 0x90):
                events.append((tick, status & 0x0F, d1, d2 if hi == 0x90 else 0))
        i = end
    tempos.sort(key=lambda x: x[0])   # stable: the default comes before a tempo at tick 0
    # tick → seconds through the tempo map
    marks, sec, last_tick, last_tempo = [], 0.0, 0, tempos[0][1]
    for t, tp in tempos:
        sec += (t - last_tick) * last_tempo / 1e6 / division
        marks.append((t, sec, tp)); last_tick, last_tempo = t, tp
    def secs(tick):
        k = max(j for j, m in enumerate(marks) if m[0] <= tick)
        t0, s0, tp = marks[k]
        return s0 + (tick - t0) * tp / 1e6 / division
    events.sort(key=lambda e: (e[0], e[3] > 0))
    notes, open_ = [], {}
    for tick, ch, pitch, vel in events:
        key = (ch, pitch)
        if vel > 0:
            if key in open_:
                notes.append((*open_.pop(key), secs(tick)))
            open_[key] = (ch, pitch, vel, secs(tick))
        elif key in open_:
            notes.append((*open_.pop(key), secs(tick)))
    end = max((n[4] for n in notes), default=0.0)
    for v in open_.values():
        notes.append((*v, end + 1.0))
    return notes


def tone(freq, dur, vel):
    sustained = dur > 1.5
    rel = 1.2 if sustained else 0.5
    n = int((dur + rel) * SR)
    t = np.arange(n, dtype=np.float32) / SR
    out = np.zeros(n, dtype=np.float32)
    for k in range(1, 7):
        f = freq * k * (1 + 0.0004 * (k - 1) ** 2)       # slight inharmonicity, piano-like
        if f > SR / 2.2:
            break
        decay = 0.6 + 0.9 * k if not sustained else 0.15 * k
        out += (1.0 / k ** 1.4) * np.exp(-t * decay) * np.sin(2 * np.pi * f * t)
    env = np.minimum(1.0, t / 0.004)                     # 4 ms attack
    off = int(dur * SR)
    env[off:] *= np.exp(-(t[off:] - dur) * (6.0 if not sustained else 3.0))
    amp = (vel / 127.0) ** 1.6 * (0.35 if sustained else 1.0)
    return out * env * amp


def reverb(x, seconds=2.2, mix=0.22):
    rng = np.random.default_rng(1)
    n = int(seconds * SR)
    ir = rng.standard_normal(n).astype(np.float32) * np.exp(-np.arange(n) / (SR * seconds / 6.9)).astype(np.float32)
    ir /= np.sqrt(np.sum(ir ** 2))
    size = 1 << int(np.ceil(np.log2(len(x) + n)))
    wet = np.fft.irfft(np.fft.rfft(x, size) * np.fft.rfft(ir, size), size)[: len(x)].astype(np.float32)
    return x * (1 - mix) + wet * mix


def echo(x, ms, feedback, level):
    d = int(ms / 1000 * SR)
    wet = np.zeros_like(x)
    g, k = level, 1
    while g > 0.01 and k * d < len(x):
        wet[k * d:] += x[: len(x) - k * d] * g
        g *= feedback; k += 1
    return wet


def render(notes, delay=None):
    length = int((max(n[4] for n in notes) + 3.0) * SR)
    left = np.zeros(length, dtype=np.float32)
    right = np.zeros(length, dtype=np.float32)
    sendL = np.zeros(length, dtype=np.float32)
    sendR = np.zeros(length, dtype=np.float32)
    channels = sorted({n[0] for n in notes})
    pans = {ch: (0.5 if len(channels) == 1 else 0.15 + 0.7 * i / (len(channels) - 1)) for i, ch in enumerate(channels)}
    cache = {}
    for ch, pitch, vel, on, off in notes:
        dur = max(0.03, off - on)
        key = (pitch, round(dur, 2), vel)
        if key not in cache:
            cache[key] = tone(440.0 * 2 ** ((pitch - 69) / 12), round(dur, 2), vel)
        s = cache[key]
        a = int(on * SR); b = min(length, a + len(s))
        p = pans[ch]
        left[a:b] += s[: b - a] * np.cos(p * np.pi / 2)
        right[a:b] += s[: b - a] * np.sin(p * np.pi / 2)
        if delay and (not delay["channels"] or ch + 1 in delay["channels"]):
            sendL[a:b] += s[: b - a] * np.cos(p * np.pi / 2)
            sendR[a:b] += s[: b - a] * np.sin(p * np.pi / 2)
    if delay:
        left += echo(sendL, delay["ms"], delay["feedback"], delay["level"])
        right += echo(sendR, delay["ms"], delay["feedback"], delay["level"])
    left, right = reverb(left), reverb(right)
    peak = max(np.max(np.abs(left)), np.max(np.abs(right)), 1e-9)
    return np.stack([left, right], axis=1) * (0.89 / peak)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("midi")
    ap.add_argument("-o", "--out", required=True, help=".wav, .m4a or .mp3")
    ap.add_argument("--delay", type=float, help="delay time in ms")
    ap.add_argument("--feedback", type=float, default=0.45)
    ap.add_argument("--level", type=float, default=0.6)
    ap.add_argument("--delay-channels", default="", help="e.g. 1,2")
    a = ap.parse_args()
    delay = None
    if a.delay:
        delay = {"ms": a.delay, "feedback": a.feedback, "level": a.level,
                 "channels": {int(c) for c in a.delay_channels.split(",") if c}}
    audio = render(parse_midi(a.midi), delay)
    pcm = (audio * 32767).astype("<i2")
    wav = a.out if a.out.endswith(".wav") else tempfile.mktemp(suffix=".wav")
    with wave.open(wav, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm.tobytes())
    if wav != a.out:
        codec = ["-c:a", "aac", "-b:a", "128k"] if a.out.endswith(".m4a") else ["-b:a", "192k"]
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav, *codec, a.out], check=True)
        os.remove(wav)


if __name__ == "__main__":
    main()
