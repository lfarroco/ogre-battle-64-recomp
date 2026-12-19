#!/usr/bin/env python3
"""Measure an OGRE_AUDIO_CAPTURE WAV and check it against simple expectations.

The capture is the game's AI output (see app/src/audio_capture.hpp): 16-bit
stereo, left first, plus `<file>.wav.idx` with one line per AI buffer
(`frame_offset frames t_ms scene`). This tool needs only the standard library.

    python3 tools/audiocheck.py run.wav                 # report
    python3 tools/audiocheck.py run.wav --json          # report as JSON
    python3 tools/audiocheck.py run.wav --check \\
        --expect-sound 04 --rate-tolerance 0.02         # exit 1 on a failed check

What it measures:

- production: seconds of audio divided by wall-clock seconds covered by the
  buffers. A real output device drains at the AI rate, so the game produces
  about 1.0. A run with no device and no device model reads about 1.035
  (2026-12-12, forced title, 30 s).
- max_gap_ms: the longest wall-clock interval between two consecutive buffers.
  One buffer is about 17 ms at 32 kHz.
- clip_runs: runs of 3 or more consecutive samples at full scale in one channel.
- boundary_clicks: buffer boundaries where the step from the last frame of one
  buffer to the first frame of the next is above 4000 and more than 8 times the
  median step of the 32 frames on each side. A dropped, repeated or reordered
  buffer shows up here.
- silence: the fraction of 10 ms windows below -60 dBFS RMS (both channels).
- stereo: the fraction of frames where left and right differ.
- per scene: seconds, RMS in dBFS, peak and silence, from the index's scene ids.

Exit codes: 0 pass (or report only), 1 a check failed, 2 the capture cannot be
read.
"""

from __future__ import annotations

import argparse
import array
import json
import math
import statistics
import struct
import sys
from pathlib import Path

FULL_SCALE = 32768.0
WINDOW_MS = 10
SILENCE_DBFS = -60.0
CLICK_MIN_STEP = 4000
CLICK_FACTOR = 8.0
CLICK_CONTEXT = 32


class CaptureError(Exception):
    pass


def dbfs(rms: float) -> float:
    return -120.0 if rms <= 0 else max(-120.0, 20.0 * math.log10(rms / FULL_SCALE))


def read_wav(path: Path) -> tuple[int, array.array]:
    """(rate, interleaved int16 samples) of a 16-bit stereo PCM WAV."""
    data = path.read_bytes()
    if len(data) < 12 or data[0:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise CaptureError(f"{path}: not a RIFF/WAVE file")
    pos = 12
    rate = None
    pcm = None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        size = struct.unpack_from("<I", data, pos + 4)[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", body, 0)
            if fmt != 1 or channels != 2 or bits != 16:
                raise CaptureError(f"{path}: want 16-bit stereo PCM, got format {fmt}, "
                                   f"{channels} channels, {bits} bits")
        elif cid == b"data":
            pcm = body
        pos += 8 + size + (size & 1)
    if rate is None or pcm is None:
        raise CaptureError(f"{path}: missing fmt or data chunk")
    if rate == 0:
        raise CaptureError(f"{path}: sample rate is 0")
    samples = array.array("h")
    samples.frombytes(pcm[: len(pcm) & ~3])
    if sys.byteorder != "little":
        samples.byteswap()
    return rate, samples


def read_index(path: Path) -> tuple[list[tuple[int, int, int, str]], list[int]]:
    """([(frame_offset, frames, t_ms, scene)], [rate changes]) or ([], []) if absent."""
    if not path.exists():
        return [], []
    buffers: list[tuple[int, int, int, str]] = []
    rates: list[int] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if parts[0] == "rate":
            rates.append(int(parts[1]))
            continue
        if len(parts) != 4:
            raise CaptureError(f"{path}: bad index line {line!r}")
        buffers.append((int(parts[0]), int(parts[1]), int(parts[2]), parts[3].upper()))
    return buffers, rates


def window_stats(samples: array.array, start: int, end: int) -> tuple[float, int]:
    """(sum of squares, peak abs) over interleaved samples [start, end)."""
    chunk = samples[start:end]
    if not chunk:
        return 0.0, 0
    sq = math.fsum(s * s for s in chunk)
    peak = max(max(chunk), -min(chunk))
    return sq, peak


def clip_runs(samples: array.array) -> int:
    runs = 0
    for ch in (0, 1):
        run = 0
        for s in samples[ch::2]:
            if s >= 32767 or s <= -32768:
                run += 1
                if run == 3:
                    runs += 1
            else:
                run = 0
    return runs


def boundary_clicks(samples: array.array, buffers: list[tuple[int, int, int, str]]) -> list[dict]:
    clicks = []
    nframes = len(samples) // 2
    for off, _, t_ms, scene in buffers[1:]:
        if off < CLICK_CONTEXT + 1 or off + CLICK_CONTEXT >= nframes:
            continue
        for ch in (0, 1):
            step = abs(samples[off * 2 + ch] - samples[(off - 1) * 2 + ch])
            if step <= CLICK_MIN_STEP:
                continue
            around = [abs(samples[(f + 1) * 2 + ch] - samples[f * 2 + ch])
                      for f in range(off - CLICK_CONTEXT - 1, off + CLICK_CONTEXT)
                      if f != off - 1]
            typical = statistics.median(around)
            if step > CLICK_FACTOR * max(typical, 1.0):
                clicks.append({"frame": off, "t_ms": t_ms, "scene": scene, "channel": "LR"[ch],
                               "step": step, "typical": typical})
                break
    return clicks


def analyse(wav: Path) -> dict:
    rate, samples = read_wav(wav)
    buffers, rates = read_index(Path(str(wav) + ".idx"))
    nframes = len(samples) // 2
    seconds = nframes / rate if rate else 0.0
    window = max(1, rate * WINDOW_MS // 1000) * 2

    sq_total = 0.0
    peak = 0
    silent_windows = 0
    windows = 0
    longest_silence = 0
    current_silence = 0
    silent_by_window: list[bool] = []
    for start in range(0, len(samples), window):
        end = min(start + window, len(samples))
        sq, pk = window_stats(samples, start, end)
        sq_total += sq
        peak = max(peak, pk)
        rms = math.sqrt(sq / (end - start))
        silent = dbfs(rms) < SILENCE_DBFS
        silent_by_window.append(silent)
        windows += 1
        if silent:
            silent_windows += 1
            current_silence += 1
            longest_silence = max(longest_silence, current_silence)
        else:
            current_silence = 0
    rms_total = math.sqrt(sq_total / len(samples)) if samples else 0.0

    left = samples[0::2]
    right = samples[1::2]
    differ = sum(1 for a, b in zip(left, right) if a != b)
    dc_left = (sum(left) / len(left)) if left else 0.0
    dc_right = (sum(right) / len(right)) if right else 0.0

    report: dict = {
        "file": str(wav),
        "rate": rate,
        "frames": nframes,
        "seconds": round(seconds, 3),
        "rms_dbfs": round(dbfs(rms_total), 1),
        "peak": peak,
        "dc": [round(dc_left, 1), round(dc_right, 1)],
        "clip_runs": clip_runs(samples),
        "silence": round(silent_windows / windows, 3) if windows else 1.0,
        "longest_silence_s": round(longest_silence * WINDOW_MS / 1000.0, 2),
        "stereo": round(differ / nframes, 3) if nframes else 0.0,
        "rate_changes": rates[1:],
    }

    if buffers:
        last_off, last_frames, last_t, _ = buffers[-1]
        wall_s = (last_t / 1000.0) + last_frames / rate
        gaps = [b[2] - a[2] for a, b in zip(buffers, buffers[1:])]
        sizes = [b[1] for b in buffers]
        report.update({
            "buffers": len(buffers),
            "buffer_frames": [min(sizes), int(statistics.median(sizes)), max(sizes)],
            "wall_s": round(wall_s, 3),
            "production": round(seconds / wall_s, 4) if wall_s > 0 else None,
            "max_gap_ms": max(gaps) if gaps else 0,
        })
        clicks = boundary_clicks(samples, buffers)
        report["boundary_clicks"] = len(clicks)
        report["click_list"] = clicks[:20]

        scenes: dict[str, dict] = {}
        order: list[str] = []
        ends = [b[0] for b in buffers[1:]] + [nframes]
        for (off, _, _, scene), end in zip(buffers, ends):
            end = min(end, nframes)
            if off >= end:
                continue
            if scene not in scenes:
                scenes[scene] = {"frames": 0, "sq": 0.0, "peak": 0, "silent": 0, "windows": 0}
                order.append(scene)
            s = scenes[scene]
            sq, pk = window_stats(samples, off * 2, end * 2)
            s["frames"] += end - off
            s["sq"] += sq
            s["peak"] = max(s["peak"], pk)
            w0 = (off * 2) // window
            w1 = max(w0 + 1, (end * 2) // window)
            s["windows"] += w1 - w0
            s["silent"] += sum(1 for w in silent_by_window[w0:w1] if w)
        report["scenes"] = {
            scene: {
                "seconds": round(s["frames"] / rate, 2),
                "rms_dbfs": round(dbfs(math.sqrt(s["sq"] / (2 * s["frames"]))) if s["frames"] else -120.0, 1),
                "peak": s["peak"],
                "silence": round(s["silent"] / s["windows"], 3) if s["windows"] else 1.0,
            }
            for scene, s in ((k, scenes[k]) for k in order)
        }
    return report


def scene_list(text: str | None) -> list[str]:
    if not text:
        return []
    out = []
    for part in text.split(","):
        part = part.strip().upper()
        if part.startswith("0X"):
            part = part[2:]
        if part:
            out.append(part.zfill(2))
    return out


def check(report: dict, args: argparse.Namespace) -> list[str]:
    failures: list[str] = []
    if report["seconds"] < args.min_seconds:
        failures.append(f"seconds {report['seconds']} < {args.min_seconds}")
    if report["clip_runs"] > args.max_clip_runs:
        failures.append(f"clip_runs {report['clip_runs']} > {args.max_clip_runs}")
    if "buffers" not in report:
        failures.append("no index file: rate, gap, click and scene checks need <file>.wav.idx")
        return failures
    if args.rate_tolerance is not None and report["production"] is not None:
        if abs(report["production"] - 1.0) > args.rate_tolerance:
            failures.append(f"production {report['production']} is outside 1 +- {args.rate_tolerance}")
    if report["max_gap_ms"] > args.max_gap_ms:
        failures.append(f"max_gap_ms {report['max_gap_ms']} > {args.max_gap_ms}")
    if report["boundary_clicks"] > args.max_clicks:
        failures.append(f"boundary_clicks {report['boundary_clicks']} > {args.max_clicks}")
    for scene in scene_list(args.expect_sound):
        s = report["scenes"].get(scene)
        if s is None:
            failures.append(f"scene {scene}: no audio buffers")
        elif s["rms_dbfs"] < args.min_dbfs:
            failures.append(f"scene {scene}: rms {s['rms_dbfs']} dBFS < {args.min_dbfs}")
    for scene in scene_list(args.expect_silence):
        s = report["scenes"].get(scene)
        if s is not None and s["rms_dbfs"] >= args.min_dbfs:
            failures.append(f"scene {scene}: rms {s['rms_dbfs']} dBFS, expected silence")
    return failures


def print_report(report: dict) -> None:
    keys = ["rate", "frames", "seconds", "wall_s", "production", "buffers", "buffer_frames",
            "max_gap_ms", "rms_dbfs", "peak", "dc", "clip_runs", "boundary_clicks", "silence",
            "longest_silence_s", "stereo", "rate_changes"]
    print(report["file"])
    for key in keys:
        if key in report:
            print(f"  {key:18} {report[key]}")
    for scene, s in report.get("scenes", {}).items():
        print(f"  scene {scene}: {s['seconds']:7.2f} s  rms {s['rms_dbfs']:6.1f} dBFS  "
              f"peak {s['peak']:5d}  silence {s['silence']:.3f}")
    for c in report.get("click_list", []):
        print(f"  click: frame {c['frame']} t={c['t_ms']}ms scene {c['scene']} {c['channel']} "
              f"step {c['step']} (typical {c['typical']})")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("wav", type=Path)
    ap.add_argument("--json", action="store_true", help="print the report as JSON")
    ap.add_argument("--check", action="store_true", help="apply the checks; exit 1 on a failure")
    ap.add_argument("--expect-sound", help="comma-separated scene ids that must be audible")
    ap.add_argument("--expect-silence", help="comma-separated scene ids that must be silent")
    ap.add_argument("--min-dbfs", type=float, default=-45.0,
                    help="RMS level that counts as audible (default -45)")
    ap.add_argument("--rate-tolerance", type=float, default=None,
                    help="allowed |production - 1| (off unless given)")
    ap.add_argument("--max-gap-ms", type=int, default=250)
    ap.add_argument("--max-clicks", type=int, default=0)
    ap.add_argument("--max-clip-runs", type=int, default=0)
    ap.add_argument("--min-seconds", type=float, default=0.0)
    args = ap.parse_args(argv)
    try:
        report = analyse(args.wav)
    except (OSError, CaptureError, ValueError, struct.error) as exc:
        print(f"audiocheck: {exc}", file=sys.stderr)
        return 2
    failures = check(report, args) if args.check else []
    report["failures"] = failures
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print_report(report)
        if args.check:
            print("PASS" if not failures else "FAIL: " + "; ".join(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
