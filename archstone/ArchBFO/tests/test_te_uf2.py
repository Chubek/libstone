"""Format-specific integration tests: python3 tests/test_te_uf2.py PATH_TO_ARCHBFO."""
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

CLI = pathlib.Path(sys.argv.pop(1)).resolve()
CATALOG = pathlib.Path(__file__).resolve().parents[1] / "formats"


def te_image():
    data = bytearray(84)
    struct.pack_into("<HHBBHIIQIIII", data, 0, 0x5A56, 0x8664, 1, 10,
                     0x100, 0x1200, 0x1000, 0x400000, 0x3000, 12,
                     0x4000, 28)
    data[40:45] = b".text"
    struct.pack_into("<IIIIIIHHI", data, 48, 8, 0x1000, 4, 0x128,
                     0, 0, 0, 0, 0x60000020)
    data[80:] = b"ABCD"
    return data


def uf2_block(flags=0, word=0, payload=4, block=0, total=1):
    data = bytearray(512)
    struct.pack_into("<IIIIIIII", data, 0, 0x0A324655, 0x9E5D5157,
                     flags, 0x1000, payload, block, total, word)
    data[32:36] = b"ABCD"
    struct.pack_into("<I", data, 508, 0x0AB16F30)
    return data


class FormatTests(unittest.TestCase):
    def run_image(self, image, fmt, command="inspect"):
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "image"
            path.write_bytes(image)
            return subprocess.run([str(CLI), "--catalog", str(CATALOG),
                                   command, str(path), "--format", fmt],
                                  text=True, capture_output=True)

    def test_te_metadata_and_stripped_section_offset(self):
        result = self.run_image(te_image(), "uefi_te")
        self.assertEqual(result.returncode, 0, result.stderr)
        for expected in ("subsystem=0xa", "base_of_code=0x1000",
                         "base_reloc_rva=0x3000", "base_reloc_size=0xc",
                         "debug_rva=0x4000", "debug_size=0x1c",
                         "name=.text", "index=0x1", "offset=0x50",
                         "file_size=0x4", "size=0x8"):
            self.assertIn(expected, result.stdout)

    def test_te_rejects_bad_section_extent(self):
        data = te_image()
        struct.pack_into("<I", data, 60, 0x10000)
        self.assertNotEqual(self.run_image(data, "uefi_te").returncode, 0)
        struct.pack_into("<I", data, 60, 1)
        self.assertNotEqual(self.run_image(data, "uefi_te").returncode, 0)

    def test_uf2_family_and_container_word(self):
        result = self.run_image(uf2_block(0x2000, 0x12345678), "uf2")
        self.assertEqual(result.returncode, 0, result.stderr)
        for expected in ("family=0x12345678", "family_present=0x1",
                         "file_container=0x0", "offset=0x20"):
            self.assertIn(expected, result.stdout)
        result = self.run_image(uf2_block(0x1001, 123), "uf2")
        self.assertEqual(result.returncode, 0, result.stderr)
        for expected in ("family_present=0x0", "file_container=0x1",
                         "container_size=0x7b", "not_main_flash=0x1"):
            self.assertIn(expected, result.stdout)

    def test_uf2_md5_extent_and_bad_magic(self):
        self.assertEqual(self.run_image(uf2_block(0x4000, payload=452),
                                        "uf2").returncode, 0)
        self.assertNotEqual(self.run_image(uf2_block(0x4000, payload=456),
                                           "uf2").returncode, 0)
        data = uf2_block()
        data[-1] = 0
        self.assertNotEqual(self.run_image(data, "uf2").returncode, 0)

    def test_uf2_concatenated_families(self):
        data = uf2_block(0x2000, 1) + uf2_block(0x2000, 2)
        result = self.run_image(data, "uf2")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("family=0x1", result.stdout)
        self.assertIn("family=0x2", result.stdout)


if __name__ == "__main__":
    unittest.main()
