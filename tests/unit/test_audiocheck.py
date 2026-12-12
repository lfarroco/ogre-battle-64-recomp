"""tools/audiocheck.py on synthetic captures (no ROM, standard library only).

Each fixture writes a 16-bit stereo WAV and the `.wav.idx` file the way
app/src/audio_capture.cpp does: 552-frame buffers 17 ms apart at 32 kHz, with a
scene id per buffer.
"""

from __future__ import annotations

import array
import importlib.util
import io
import math
import struct
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("audiocheck", ROOT / "tools" / "audiocheck.py")
audiocheck = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audiocheck)

RATE = 32000
BUFFER = 552


def sine(frames: int, amp: float = 8000.0, hz: float = 440.0, start: int = 0) -> list[tuple[int, int]]:
    out = []
    for n in range(start, start + frames):
        v = int(amp * math.sin(2 * math.pi * hz * n / RATE))
        out.append((v, v // 2))
    return out


def write_capture(path: Path, frames: list[tuple[int, int]], scenes: list[str],
                  ms_per_buffer: float = BUFFER * 1000.0 / RATE, gap_at: int | None = None) -> None:
    samples = array.array("h")
    for left, right in frames:
        samples.append(left)
        samples.append(right)
    data = samples.tobytes()
    header = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack(
        "<IHHIIHH", 16, 1, 2, RATE, RATE * 4, 4, 16) + b"data" + struct.pack("<I", len(data))
    path.write_bytes(header + data)
    lines = ["# ogre audio capture v1: frame_offset frames t_ms scene", f"rate {RATE}"]
    t = 0.0
    nbuf = (len(frames) + BUFFER - 1) // BUFFER
    for i in range(nbuf):
        off = i * BUFFER
        n = min(BUFFER, len(frames) - off)
        if gap_at is not None and i == gap_at:
            t += 400
        lines.append(f"{off} {n} {int(t)} {scenes[min(i, len(scenes) - 1)]}")
        t += ms_per_buffer
    Path(str(path) + ".idx").write_text("\n".join(lines) + "\n", encoding="utf-8")


def run(argv: list[str]) -> int:
    with redirect_stdout(io.StringIO()):
        return audiocheck.main(argv)


class AudioCheck(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def wav(self, name: str) -> Path:
        return self.dir / name

    def test_clean_tone_passes(self) -> None:
        p = self.wav("clean.wav")
        write_capture(p, sine(BUFFER * 100), ["04"])
        r = audiocheck.analyse(p)
        self.assertEqual(r["rate"], RATE)
        self.assertEqual(r["frames"], BUFFER * 100)
        self.assertEqual(r["clip_runs"], 0)
        self.assertEqual(r["boundary_clicks"], 0)
        self.assertAlmostEqual(r["production"], 1.0, delta=0.01)
        self.assertGreater(r["scenes"]["04"]["rms_dbfs"], -20)
        same = sum(1 for a, b in sine(BUFFER * 100) if a == b)
        self.assertAlmostEqual(r["stereo"], 1.0 - same / (BUFFER * 100), delta=0.001)
        self.assertEqual(run([str(p), "--check", "--expect-sound", "04", "--rate-tolerance", "0.02"]), 0)

    def test_overproduction_fails_rate_check(self) -> None:
        p = self.wav("fast.wav")
        # Buffers arrive 3.5% faster than they play: the no-device capture.
        write_capture(p, sine(BUFFER * 100), ["04"], ms_per_buffer=BUFFER * 1000.0 / RATE / 1.035)
        r = audiocheck.analyse(p)
        self.assertAlmostEqual(r["production"], 1.035, delta=0.005)
        self.assertEqual(run([str(p), "--check", "--rate-tolerance", "0.02"]), 1)
        self.assertEqual(run([str(p), "--check"]), 0)

    def test_clipping_is_counted(self) -> None:
        p = self.wav("clip.wav")
        frames = sine(BUFFER * 20)
        for i in range(1000, 1010):
            frames[i] = (32767, frames[i][1])
        write_capture(p, frames, ["04"])
        self.assertEqual(audiocheck.analyse(p)["clip_runs"], 1)
        self.assertEqual(run([str(p), "--check"]), 1)

    def test_repeated_buffer_is_a_boundary_click(self) -> None:
        p = self.wav("click.wav")
        frames = sine(BUFFER * 20, hz=100.0)
        # Buffer 10 starts half a period (160 frames) away from where the tone
        # was: the step a dropped or repeated buffer makes. At frame 5520 the
        # 320-frame period is at phase 80, so start 240 is the opposite peak.
        frames[BUFFER * 10:BUFFER * 11] = sine(BUFFER, hz=100.0, start=240)
        write_capture(p, frames, ["04"])
        r = audiocheck.analyse(p)
        self.assertGreaterEqual(r["boundary_clicks"], 1)
        self.assertEqual(r["click_list"][0]["frame"], BUFFER * 10)

    def test_silent_scene_fails_expect_sound(self) -> None:
        p = self.wav("silent.wav")
        frames = [(0, 0)] * (BUFFER * 10) + sine(BUFFER * 10)
        write_capture(p, frames, ["09"] * 10 + ["04"] * 10)
        r = audiocheck.analyse(p)
        self.assertEqual(r["scenes"]["09"]["rms_dbfs"], -120.0)
        self.assertEqual(r["scenes"]["09"]["silence"], 1.0)
        self.assertEqual(run([str(p), "--check", "--expect-sound", "04"]), 0)
        self.assertEqual(run([str(p), "--check", "--expect-sound", "09,04"]), 1)
        self.assertEqual(run([str(p), "--check", "--expect-silence", "0x09"]), 0)
        self.assertEqual(run([str(p), "--check", "--expect-sound", "12"]), 1)

    def test_gap_between_buffers(self) -> None:
        p = self.wav("gap.wav")
        write_capture(p, sine(BUFFER * 20), ["04"], gap_at=5)
        r = audiocheck.analyse(p)
        self.assertGreaterEqual(r["max_gap_ms"], 400)
        self.assertEqual(run([str(p), "--check"]), 1)
        self.assertEqual(run([str(p), "--check", "--max-gap-ms", "1000"]), 0)

    def test_missing_index_reports_but_fails_check(self) -> None:
        p = self.wav("noidx.wav")
        write_capture(p, sine(BUFFER * 4), ["04"])
        Path(str(p) + ".idx").unlink()
        r = audiocheck.analyse(p)
        self.assertNotIn("buffers", r)
        self.assertEqual(run([str(p)]), 0)
        self.assertEqual(run([str(p), "--check"]), 1)

    def test_unreadable_capture_exits_2(self) -> None:
        p = self.wav("bad.wav")
        p.write_bytes(b"not a wav")
        self.assertEqual(run([str(p)]), 2)
        self.assertEqual(run([str(self.dir / "absent.wav")]), 2)


if __name__ == "__main__":
    unittest.main()
