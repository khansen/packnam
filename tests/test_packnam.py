"""Exercise the packnam command and compare its binary output to NES records."""

from pathlib import Path
import subprocess
import tempfile
import unittest


PACKNAM = Path(__file__).resolve().parents[1] / "packnam"


class PacknamTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.workdir = Path(directory.name)
        self.source = self.workdir / "tiles.nam"
        self.output = self.workdir / "packnam.dat"

    def run_cli(self, *args, success=True):
        result = subprocess.run(
            [PACKNAM, *args], cwd=self.workdir, capture_output=True, timeout=5
        )
        if success:
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stderr, b"")
        else:
            # A crash (negative return code) is never an acceptable failure.
            self.assertGreater(result.returncode, 0, result.stderr)
            self.assertIn(b"packnam:", result.stderr)
        return result.stdout

    def encode(self, data, *options):
        self.source.write_bytes(data)
        self.run_cli(*options, self.source.name)
        return self.output.read_bytes()

    def test_manual_example(self):
        data = bytes([0, 0, 0, 1, 1, 2,
                      3, 4, 1, 1, 1, 1,
                      1, 3, 3, 0, 0, 0,
                      0, 1, 0, 1, 0, 4])
        self.assertEqual(self.encode(data, "--width=6"), bytes.fromhex(
            "20 03 03 01 01 02 "
            "20 20 02 03 04  20 22 44 01 "
            "20 40 06 01 03 03 00 00 00 "
            "20 61 05 01 00 01 00 04"
        ))

    def test_default_width_and_short_last_row(self):
        self.assertEqual(self.encode(b"\xff" * 35),
                         bytes.fromhex("20 00 60 ff  20 20 03 ff ff ff"))

    def test_custom_address_output_and_terminator(self):
        self.source.write_bytes(bytes([0, 1, 2, 3]))
        stdout = self.run_cli("--width=2", "--vram-address=0x21f0", "--verbose",
                              "--output=out.dat", "--zero-terminate", self.source.name)
        self.assertEqual((self.workdir / "out.dat").read_bytes(),
                         bytes.fromhex("21 f1 01 01  22 10 02 02 03  00"))
        self.assertFalse(self.output.exists())
        self.assertIn(b"compressed size: 250%", stdout)

    def test_zero_tiles_between_runs(self):
        data = bytes([1, 0, 0, 0, 0, 7, 7, 7, 7])
        self.assertEqual(self.encode(data, "--width=9"),
                         bytes.fromhex("20 00 01 01  20 05 44 07"))

    def test_all_zero_tiles(self):
        self.assertEqual(self.encode(bytes(1024)), b"")
        self.assertEqual(self.encode(bytes(1024), "--zero-terminate"), b"\0")

    def test_empty_input(self):
        self.source.write_bytes(b"")
        self.assertIn(b"empty input", self.run_cli("--verbose", self.source.name))
        self.assertEqual(self.output.read_bytes(), b"")
        self.assertEqual(self.encode(b"", "--zero-terminate"), b"\0")

    def test_six_bit_run_lengths(self):
        literals = bytes(range(1, 64))
        data = literals + b"\x80" * 67
        expected = bytes.fromhex("20 00 3f") + literals
        expected += bytes.fromhex("20 3f 7f 80  20 7e 44 80")
        self.assertEqual(self.encode(data, "--width=130"), expected)

    def test_partial_row_at_input_limit(self):
        data = bytes(1020) + b"\x05" * 4
        self.assertEqual(self.encode(data, "--width=30"), bytes.fromhex("24 40 44 05"))

    def test_largest_output(self):
        expected = b"".join((0x2000 + row * 32).to_bytes(2, "big") + b"\x01\xaa"
                            for row in range(1024))
        self.assertEqual(self.encode(b"\xaa" * 1024, "--width=1", "--zero-terminate"),
                         expected + b"\0")

    def test_address_limit(self):
        self.assertEqual(self.encode(b"\xaa", "--vram-address=0xffff"),
                         bytes.fromhex("ff ff 01 aa"))
        self.source.write_bytes(b"\xaa\xbb")
        self.run_cli("--vram-address=0xffe0", "--width=1", self.source.name, success=False)
        self.assertEqual(self.output.read_bytes(), bytes.fromhex("ff ff 01 aa"))

    def test_information_options(self):
        for option, text in [("--help", b"--width"), ("--usage", b"Usage:"),
                             ("--version", b"packnam ")]:
            with self.subTest(option=option):
                self.assertIn(text, self.run_cli(option))
        self.assertFalse(self.output.exists())

    def test_argument_errors(self):
        self.source.write_bytes(b"\x01")
        self.run_cli(success=False)
        self.run_cli(self.source.name, self.source.name, success=False)
        for option in ("--unknown", "--width=", "--width=0", "--width=-1",
                       "--width=6x", "--width=1025", "--width=999999999999999999999",
                       "--vram-address=", "--vram-address=-1",
                       "--vram-address=0x10000", "--vram-address=xyz"):
            with self.subTest(option=option):
                self.run_cli(option, self.source.name, success=False)
        self.assertFalse(self.output.exists())

    def test_oversized_input_is_not_truncated(self):
        self.source.write_bytes(bytes(1025))
        self.run_cli(self.source.name, success=False)
        self.assertFalse(self.output.exists())

    def test_file_errors(self):
        self.run_cli("missing.nam", success=False)
        self.run_cli(".", success=False)
        self.source.write_bytes(b"\x01")
        self.run_cli("--output=missing/out.dat", self.source.name, success=False)
        self.assertFalse(self.output.exists())

    @unittest.skipUnless(Path("/dev/full").exists(), "requires /dev/full")
    def test_write_error(self):
        self.source.write_bytes(b"\xff" * 32)
        self.run_cli("--output=/dev/full", self.source.name, success=False)


if __name__ == "__main__":
    unittest.main()
