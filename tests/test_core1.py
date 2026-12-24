"""Runs the built out/sdcard/kanofw.c1 on an emulated Cortex-M3, with a model of the chip's FLAC
predictor, and compares every sample with libFLAC. Run build.py first.

    ..\\toolchains\\.venv\\Scripts\\python.exe tests\\test_core1.py [song.flac seconds]
"""
import io
import subprocess
import struct
import sys
import unittest
from pathlib import Path

import numpy as np
import soundfile
from unicorn import (UC_ARCH_ARM, UC_HOOK_MEM_READ, UC_MODE_THUMB, Uc)
from unicorn.arm_const import UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M3

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_flac import music, quantize, write_int

ROOT = Path(__file__).resolve().parent.parent
IMAGE = ROOT / "out" / "sdcard" / "kanofw.c1"
BASE, CONTROL = 0x01059400, 0x0105FF00
LEFT, RIGHT, CAPACITY = 0x01040000, 0x01048000, 8192
FIELDS = ["ready", "command", "argument", "left", "right", "capacity", "posted", "finished",
          "result", "sample_rate", "total_low", "total_high", "audio_offset", "channels", "bits",
          "read_offset", "read_length", "read_buffer", "read_posted", "read_finished", "read_ok",
          "lpc", "frames_key", "info_offset", "frames_offset", "max_block"]
ADDRESS = {name: CONTROL + 4 * index for index, name in enumerate(FIELDS)}
OPEN, SEEK, BLOCK = 1, 2, 3
FRAMES_KEY = 0x46724D34
WORKS, FAILED = 1, 2


class Engine:
    """The predictor and its DMA, as registers. dies_after: jobs before it stops answering."""

    def __init__(self, uc, wrong=False, dies_after=None):
        self.uc, self.wrong, self.dies_after = uc, wrong, dies_after
        self.registers, self.jobs, self.done = {}, 0, False
        uc.mmio_map(0x01060000, 0x20000, self.read, None, self.write, None)

    def read(self, uc, offset, size, _):
        if offset == 0x08:
            return 0x8000 if self.done else 0
        if offset == 0x102C0:
            return 1 if self.done else 0
        return self.registers.get(offset, 0)

    def write(self, uc, offset, size, value, _):
        self.registers[offset] = value
        if offset == 0x0C:
            self.done = False
        if offset == 0x103A0 and value == 0x101:
            self.run()

    def run(self):
        if self.dies_after is not None and self.jobs >= self.dies_after:
            return
        r = self.registers
        order, shift = r[0x2C] >> 16 & 0xFF, r[0x2C] >> 8 & 0xFF
        length = r[0x0C] >> 15 & 0x3FFF
        source, target = r[0x10058], r[0x10008]
        assert source == target and r[0x1001C] == r[0x10074] == length <= 4088 and order <= 32
        raw = [value - (1 << 32) if value >> 31 else value
               for value in (r[0xB000 + 4 * index] for index in range(order))]
        samples = list(struct.unpack(f"<{length}i", self.uc.mem_read(source, 4 * length)))
        for index in range(order, length):
            total = sum(w * s for w, s in zip(raw, samples[index - order:index]))
            if self.wrong:
                total = (total + (1 << 31)) % (1 << 32) - (1 << 31)
            value = (samples[index] + (total >> shift)) & 0xFFFFFFFF
            samples[index] = value - (1 << 32) if value >> 31 else value
        self.uc.mem_write(target, struct.pack(f"<{length}i", *samples))
        self.jobs += 1
        self.done = True


class Player:
    def __init__(self, data, lpc=0, frames=None, **engine):
        """frames: (stream info offset, first frame offset, end) for FLAC inside another file."""
        self.data, self.queue, self.results, self.blocks, self.last = data, [], [], [], 0
        self.end = frames[2] if frames else len(data)
        uc = self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        uc.mem_map(0x01000000, 0x60000)
        uc.mem_map(0x40180000, 0x1000)
        uc.mem_map(0xE0000000, 0x100000)
        image = IMAGE.read_bytes()
        uc.mem_write(BASE, image)
        self.engine = Engine(uc, **engine)
        self.put("lpc", lpc)
        if frames:
            for name, value in zip(("frames_key", "info_offset", "frames_offset"),
                                   (FRAMES_KEY, *frames)):
                self.put(name, value)
        self.start = struct.unpack("<II", image[:8])
        uc.hook_add(UC_HOOK_MEM_READ, self.on_read, begin=CONTROL, end=CONTROL + 0xFF)

    def get(self, name):
        return struct.unpack("<I", self.uc.mem_read(ADDRESS[name], 4))[0]

    def put(self, name, value):
        self.uc.mem_write(ADDRESS[name], struct.pack("<I", value & 0xFFFFFFFF))

    def on_read(self, uc, access, address, size, value, _):
        if address == ADDRESS["read_finished"] and self.get("read_posted") != self.get("read_finished"):
            offset, length = self.get("read_offset"), self.get("read_length")
            chunk = self.data[offset:offset + length]
            uc.mem_write(self.get("read_buffer"), chunk)
            self.put("read_ok", len(chunk) == length)
            self.put("read_finished", self.get("read_posted"))
        elif address == ADDRESS["posted"] and self.get("ready") and self.get("posted") == self.get("finished"):
            if self.last:
                result = struct.unpack("<i", uc.mem_read(ADDRESS["result"], 4))[0]
                self.results.append(result)
                if self.last == BLOCK and result > 0:
                    self.blocks.append(np.stack([np.frombuffer(bytes(uc.mem_read(side, 4 * result)), "<i4")
                                                 for side in (LEFT, RIGHT)], 1))
            if not self.queue:
                uc.emu_stop()
                return
            self.last, argument = self.queue.pop(0)
            for name, item in (("command", self.last), ("argument", argument), ("left", LEFT),
                               ("right", RIGHT), ("capacity", CAPACITY)):
                self.put(name, item)
            self.put("posted", self.get("posted") + 1)

    def play(self, blocks, seek=None):
        self.queue = [(OPEN, self.end)] + ([(SEEK, seek)] if seek else []) + [(BLOCK, 0)] * blocks
        self.uc.reg_write(UC_ARM_REG_SP, self.start[0])
        self.uc.emu_start(self.start[1], 0)
        return np.concatenate(self.blocks) if self.blocks else np.zeros((0, 2), "<i4")


def hires(path, rate=96000, seconds=0.5):
    write_int(path, quantize(music(seconds, rate, 2) * 0.7, 24), rate, "PCM_24", 1.0)


def expected(data):
    samples, _ = soundfile.read(io.BytesIO(data), dtype="int32")
    return samples >> (32 - int(soundfile.info(io.BytesIO(data)).subtype[-2:]))


class Core1(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        path = ROOT / "build" / "core1_test.flac"
        hires(path)
        cls.data = path.read_bytes()
        cls.reference = expected(cls.data)

    def check(self, player, blocks=8, **options):
        decoded = player.play(blocks, **options)
        self.assertGreater(len(decoded), 0)
        self.assertTrue(np.array_equal(decoded, self.reference[:len(decoded)]))

    def test_hardware_decodes_every_sample(self):
        player = Player(self.data)
        self.check(player)
        self.assertEqual(player.get("lpc"), WORKS)
        self.assertGreater(player.engine.jobs, 12)

    def test_known_good_hardware_is_not_tested_again(self):
        player = Player(self.data, lpc=WORKS)
        self.check(player, blocks=1)
        self.assertLessEqual(player.engine.jobs, 4)

    def test_wrong_hardware_is_refused(self):
        player = Player(self.data, wrong=True)
        self.check(player)
        self.assertEqual(player.get("lpc"), FAILED)

    def test_silent_hardware_is_refused(self):
        player = Player(self.data, dies_after=0)
        self.check(player)
        self.assertEqual(player.get("lpc"), FAILED)

    def test_hardware_that_dies_loses_one_block(self):
        player = Player(self.data, lpc=WORKS, dies_after=9)
        decoded = player.play(6)
        self.assertEqual(player.get("lpc"), FAILED)
        size = len(player.blocks[0])
        rows = [int(np.flatnonzero((self.reference == block[0]).all(1))[0]) // size
                for block in player.blocks]
        self.assertEqual(len(set(rows)), 6)
        self.assertEqual(rows[-1], 6)
        for row, block in zip(rows, player.blocks):
            self.assertTrue(np.array_equal(block, self.reference[row * size:row * size + len(block)]))


class BigBlocksAndFrames(unittest.TestCase):
    def encode(self, *options):
        path = ROOT / "build" / "core1_big.flac"
        pcm = quantize(music(1.0, 96000, 2) * 0.7, 24)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s32le", "-ar", "96000", "-ac", "2",
                        "-i", "-", "-c:a", "flac", "-sample_fmt", "s32", *options, str(path)],
                       input=(pcm << 8).astype("<i4").tobytes(), check=True)
        return path.read_bytes(), pcm

    def test_blocks_of_8192_samples_through_the_hardware(self):
        data, wanted = self.encode("-frame_size", "8192", "-lpc_coeff_precision", "15",
                                   "-compression_level", "8")
        player = Player(data)
        decoded = player.play(8)
        self.assertEqual((player.get("lpc"), player.get("max_block")), (WORKS, 8192))
        self.assertEqual(len(player.blocks[0]), 8192)
        self.assertGreater(player.engine.jobs, 30)
        self.assertTrue(np.array_equal(decoded, wanted[:len(decoded)]))

    def test_frames_inside_another_file(self):
        data, wanted = self.encode()
        info = data.index(b"fLaC") + 8
        first = data.index(b"\xff\xf8", info + 34)
        wrapped = bytes(5000) + data + bytes(range(256)) * 40 + data[info:info + 34]
        for where in (5000 + info, len(wrapped) - 34):
            player = Player(wrapped, frames=(where, 5000 + first, 5000 + len(data)))
            decoded = player.play(60)
            self.assertEqual(player.results[-1], 0)
            self.assertTrue(np.array_equal(decoded, wanted))
        self.assertEqual(Player(wrapped).play(1).size, 0)


def compare_song(path, second):
    data = Path(path).read_bytes()
    info = soundfile.info(path)
    player = Player(data, lpc=WORKS)
    decoded = player.play(6, seek=int(len(data) * second / info.duration))
    window = 12 * info.samplerate
    first = max(0, int(second * info.samplerate) - window)
    with soundfile.SoundFile(path) as song:
        song.seek(first)
        reference = song.read(2 * window, dtype="int32") >> (32 - int(info.subtype[-2:]))
    starts = np.flatnonzero((reference[:len(reference) - len(decoded)] == decoded[0]).all(1))
    exact = any(np.array_equal(reference[at:at + len(decoded)], decoded) for at in starts)
    print(f"{len(decoded)} frames at {second:.0f} s, {player.engine.jobs} hardware jobs, bit-exact: {exact}")
    return exact


if __name__ == "__main__":
    if len(sys.argv) > 2:
        sys.exit(0 if all([compare_song(sys.argv[1], float(at)) for at in sys.argv[2:]]) else 1)
    unittest.main()
