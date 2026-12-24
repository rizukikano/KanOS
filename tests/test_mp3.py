"""Host tests for src/media/mp3.c: decode MP3 files made by LAME (via soundfile) and compare the
samples with the mpg123 decoder (also via soundfile).

    ..\\toolchains\\.venv\\Scripts\\python.exe tests\\test_mp3.py
"""
import io
import random
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "build" / "mp3_tool.exe"
MAX_SHIFT = 2600
TOLERANCE = 2.0


def compile_tool():
    TOOL.parent.mkdir(exist_ok=True)
    subprocess.run([sys.executable, "-m", "ziglang", "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    "-fno-sanitize-trap=all", "-o", str(TOOL), str(ROOT / "tests" / "mp3_tool.c"),
                    str(ROOT / "src" / "media" / "mp3.c"),
                    str(ROOT / "src" / "media" / "mp3_tables.c"),
                    str(ROOT / "src" / "media" / "aac_tables.c")], check=True)


def music(seconds, rate, channels, seed=1, clicks=False, wide=False):
    generator = np.random.default_rng(seed)
    t = np.arange(int(seconds * rate)) / rate
    top = min(3000.0, rate * 0.2)
    base = (0.35 * np.sin(2 * np.pi * 440 * t) + 0.2 * np.sin(2 * np.pi * top * t + 1) +
            0.03 * generator.standard_normal(len(t)))
    if clicks:
        for start in range(rate // 5, len(t) - 400, rate // 4):
            base[start:start + 300] += 0.4 * generator.standard_normal(300) * np.linspace(1, 0, 300)
    if channels == 1:
        return base[:, None]
    other = (0.3 * np.sin(2 * np.pi * 700 * t) + 0.1 * generator.standard_normal(len(t)) if wide
             else base * 0.8 + 0.01 * generator.standard_normal(len(t)))
    return np.stack([base, other], axis=1)


def encode(samples, rate, **options):
    buffer = io.BytesIO()
    soundfile.write(buffer, samples, rate, format="MP3", subtype="MPEG_LAYER_III", **options)
    return buffer.getvalue()


def reference(data):
    samples, rate = soundfile.read(io.BytesIO(data), dtype="float32", always_2d=True)
    return np.clip(samples.astype(np.float64) * 32768.0, -32768, 32767), rate


def best_shift(ours, wanted):
    length = min(len(wanted), len(ours) - MAX_SHIFT, 6000)
    probe = wanted[len(wanted) // 2 - length // 4:len(wanted) // 2 + length // 4, 0]
    origin = len(wanted) // 2 - length // 4
    best = (None, float("inf"))
    for shift in range(0, MAX_SHIFT):
        if origin + shift + len(probe) > len(ours):
            break
        error = np.abs(ours[origin + shift:origin + shift + len(probe), 0] - probe).mean()
        if error < best[1]:
            best = (shift, error)
    return best[0]


class Mp3Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compile_tool()
        cls.directory = tempfile.TemporaryDirectory()
        cls.counter = 0

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def save(self, data):
        type(self).counter += 1
        path = Path(self.directory.name) / f"clip{self.counter}.mp3"
        path.write_bytes(data)
        return path

    def decode(self, path, *arguments):
        result = subprocess.run([str(TOOL), *arguments, str(path)], capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        header, _, rest = result.stdout.partition(b"\n")
        fields = dict(item.split("=") for item in header.decode().split())
        tail = rest.rfind(b"end=")
        pcm = np.frombuffer(rest[:tail], dtype="<i4").reshape(-1, 2)
        return fields, pcm.astype(np.float64), rest[tail:].strip()

    def check(self, samples, rate, channels, **options):
        data = encode(samples, rate, **options)
        wanted, _ = reference(data)
        fields, ours, end = self.decode(self.save(data))
        self.assertEqual(fields["open"], "1")
        self.assertEqual((int(fields["rate"]), int(fields["channels"]), int(fields["bits"])),
                         (rate, channels, 16))
        self.assertEqual(end, b"end=0")
        shift = best_shift(ours, wanted)
        count = min(len(wanted), len(ours) - shift)
        self.assertGreater(count, len(samples) * 0.9)
        for channel in range(2):
            source = wanted[:count, channel if channels == 2 else 0]
            difference = np.abs(ours[shift:shift + count, channel] - source)
            self.assertLessEqual(difference.max(), TOLERANCE, f"channel {channel}, shift {shift}")
        return data

    def test_every_mpeg1_sample_rate_in_stereo(self):
        for rate in (44100, 48000, 32000):
            with self.subTest(rate=rate):
                self.check(music(1.5, rate, 2), rate, 2)

    def test_mpeg2_and_mpeg25_sample_rates(self):
        for rate in (22050, 24000, 16000, 11025, 12000, 8000):
            with self.subTest(rate=rate):
                self.check(music(1.5, rate, 2), rate, 2)

    def test_mono_at_full_and_half_rates(self):
        for rate in (44100, 22050):
            with self.subTest(rate=rate):
                self.check(music(1.5, rate, 1), rate, 1)

    def test_transients_that_use_short_blocks(self):
        for rate in (44100, 48000, 22050):
            with self.subTest(rate=rate):
                self.check(music(2.0, rate, 2, clicks=True), rate, 2)

    def test_constant_and_variable_bit_rates_at_several_qualities(self):
        for mode in ("CONSTANT", "VARIABLE", "AVERAGE"):
            for level in (0.0, 0.5, 0.99):
                with self.subTest(mode=mode, level=level):
                    self.check(music(1.5, 44100, 2, clicks=True), 44100, 2, bitrate_mode=mode,
                               compression_level=level)

    def test_wide_stereo_and_loud_material(self):
        self.check(music(1.5, 44100, 2, seed=3, wide=True), 44100, 2)
        loud = np.clip(music(1.5, 44100, 2, seed=4, clicks=True) * 2.2, -0.99, 0.99)
        self.check(loud, 44100, 2)

    def lame(self, samples, rate, *options):
        path = Path(self.directory.name) / "source.mp3"
        pcm = (np.clip(samples, -1, 1) * 32767).astype("<i2")
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "s16le", "-ar", str(rate), "-ac",
                        str(pcm.shape[1]), "-i", "-", "-c:a", "libmp3lame", *options, str(path)],
                       input=pcm.tobytes(), check=True)
        return path.read_bytes()

    def padding_field(self, data):
        """Where the LAME header keeps its 3 bytes of delay and padding."""
        info = max(data.find(b"Xing", 0, 400), data.find(b"Info", 0, 400))
        self.assertEqual(data[info + 4:info + 8], b"\x00\x00\x00\x0f")
        return info + 8 + 4 + 4 + 100 + 4 + 21

    def declared_length(self, data, frame_samples):
        """The song's length according to its own header."""
        field = self.padding_field(data)
        frames = int.from_bytes(data[field - 133:field - 129], "big")
        delay = data[field] << 4 | data[field + 1] >> 4
        return frames * frame_samples - delay - ((data[field + 1] & 0xF) << 8 | data[field + 2])

    def test_songs_cut_from_one_recording_join_without_a_gap(self):
        checked = 0
        for rate, channels, options in ((44100, 2, ("-b:a", "320k")), (48000, 2, ("-q:a", "0")),
                                        (44100, 1, ("-b:a", "192k")), (22050, 2, ("-b:a", "160k"))):
            whole = music(4.0, rate, channels)
            for cuts in ((34860, 82592), (1152 * 20, 1152 * 40), (700, 30000)):
                with self.subTest(rate=rate, channels=channels, cuts=cuts):
                    for part in np.split(whole, cuts):
                        data = self.lame(part, rate, *options)
                        _, pcm, _ = self.decode(self.save(data))
                        self.assertEqual(len(pcm), self.declared_length(data, 1152 if rate > 24000
                                                                        else 576))
                        for tag in (b"TAG" + bytes(125), b"APETAGEX" + bytes(300), bytes(5000)):
                            _, tagged, _ = self.decode(self.save(data + tag))
                            self.assertTrue(np.array_equal(pcm, tagged))
                        field = self.padding_field(data)
                        if ((data[field + 1] & 0xF) << 8 | data[field + 2]) % 576 == 529:
                            continue  # ffmpeg rounds small paddings down to whole granules
                        checked += 1
                        self.assertEqual(len(pcm), len(part))
                        wanted = part[:, 0] * 32767
                        errors = [np.abs(np.roll(pcm[:, 0], shift) - wanted)[2:-2].mean()
                                  for shift in (-1, 0, 1)]
                        self.assertEqual(int(np.argmin(errors)), 1, errors)
        self.assertGreater(checked, 25)

    def test_every_padding_length_ends_on_the_last_sample(self):
        data = bytearray(self.lame(music(1.0, 44100, 2), 44100, "-b:a", "128k"))
        field = self.padding_field(data)
        delay = data[field] << 4 | data[field + 1] >> 4
        lengths = {}
        for padding in (0, 1, 528, 529, 530, 1681, 1682, 2833, 4095):
            data[field + 1] = (delay & 0xF) << 4 | padding >> 8
            data[field + 2] = padding & 0xFF
            lengths[padding] = len(self.decode(self.save(bytes(data)))[1])
        for padding in (1, 528, 530, 1681, 1682, 2833, 4095):
            self.assertEqual(lengths[padding], lengths[529] + 529 - padding)
        self.assertEqual(lengths[0], lengths[529])

    def test_unknown_delay_from_old_ffmpeg_copies(self):
        data = bytearray(self.lame(music(1.0, 44100, 2), 44100, "-b:a", "128k"))
        field = self.padding_field(data)
        _, trimmed, _ = self.decode(self.save(bytes(data)))
        for marker in (bytes([0xDE, 0xF0 | data[field + 1] & 0xF, data[field + 2]]), bytes(3)):
            data[field:field + 3] = marker
            _, untouched, _ = self.decode(self.save(bytes(data)))
            self.assertEqual(len(untouched) % 1152, 0)
            self.assertTrue(np.array_equal(untouched[1105:1105 + len(trimmed)], trimmed))

    def test_the_end_is_trimmed_after_a_seek_too(self):
        data = self.lame(music(3.0, 44100, 2, clicks=True), 44100, "-q:a", "4")
        path = self.save(data)
        _, whole, _ = self.decode(path)
        _, tail, _ = self.decode(path, "seek", str(len(data) * 2 // 3))
        settled = tail[6 * 1152:]
        self.assertGreater(len(settled), 10000)
        self.assertLessEqual(np.abs(settled - whole[len(whole) - len(settled):]).max(), 1.0)

    def test_leading_id3_tag_is_skipped(self):
        data = encode(music(1.0, 44100, 2), 44100)
        body = b"\xff\xfb\x90\x00" * 300
        size = len(body)
        tag = b"ID3\x04\x00\x00" + bytes([(size >> 21) & 127, (size >> 14) & 127,
                                          (size >> 7) & 127, size & 127]) + body
        plain, pcm_plain, _ = self.decode(self.save(data))
        tagged, pcm_tagged, _ = self.decode(self.save(tag + data))
        self.assertEqual(int(tagged["audio"]), int(plain["audio"]) + len(tag))
        self.assertTrue(np.array_equal(pcm_plain, pcm_tagged))

    def test_seeking_into_the_middle_resumes_with_correct_audio(self):
        data = encode(music(3.0, 44100, 2, clicks=True), 44100, bitrate_mode="CONSTANT")
        path = self.save(data)
        _, whole, _ = self.decode(path)
        _, tail, end = self.decode(path, "seek", str(len(data) // 2 + 137))
        self.assertEqual(end, b"end=0")
        self.assertGreater(len(tail), 44100)
        settled = tail[4 * 1152:]
        aligned = whole[len(whole) - len(settled):]
        self.assertLessEqual(np.abs(settled - aligned).max(), 1.0)

    def test_truncated_and_garbage_files_end_cleanly(self):
        data = encode(music(1.0, 44100, 2), 44100)
        for cut in (0, 3, 100, 417, len(data) // 2, len(data) - 1):
            fields, _, _ = self.decode(self.save(data[:cut]))
            self.assertIn(fields["open"], ("0", "1"))
        fields, pcm, _ = self.decode(self.save(bytes(range(256)) * 40))
        self.assertEqual(len(pcm) if fields["open"] == "1" else 0, 0)

    def test_corrupted_streams_never_crash_or_read_out_of_range(self):
        generator = random.Random(7)
        sources = [encode(music(0.6, rate, 2, clicks=True), rate) for rate in (44100, 22050, 8000)]
        paths = []
        for round_number in range(240):
            data = bytearray(sources[round_number % len(sources)])
            for _ in range(generator.randrange(1, 30)):
                data[generator.randrange(len(data))] = generator.randrange(256)
            paths.append(str(self.save(bytes(data))))
        for start in range(0, len(paths), 40):
            result = subprocess.run([str(TOOL), "fuzz", *paths[start:start + 40]],
                                    capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr[-600:])


if __name__ == "__main__":
    unittest.main()
