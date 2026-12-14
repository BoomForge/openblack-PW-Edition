import pathlib
import struct
import tempfile
import unittest
import zlib
from unittest.mock import patch

import pw_capture_video as video


def png(path, color):
    def chunk(kind, payload):
        return (struct.pack(">I", len(payload)) + kind + payload +
                struct.pack(">I", zlib.crc32(kind + payload) & 0xffffffff))
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress((b"\0" + bytes(color)*16)*16)) + chunk(b"IEND", b""))
    path.write_bytes(data)


class CaptureVideoTests(unittest.TestCase):
    def test_showcase_quality(self):
        self.assertEqual(video.H264_QUALITY, ['-c:v', 'libx264', '-preset', 'slow', '-crf', '10'])
        self.assertEqual(video.MPEG4_QUALITY[-1], '1')

    def test_video_and_cleanup(self):
        with tempfile.TemporaryDirectory(prefix="PW video ") as directory:
            folder = pathlib.Path(directory)
            for i in range(3):
                png(folder / f"frame-{i:06d}.png", (i*80, 40, 100))
            png(folder / "photo-keep.png", (10, 20, 30))
            (folder / "camera.pwcam").write_text("keep")
            self.assertEqual(video.encode(folder, 30, 3), 0)
            self.assertGreater((folder / "video.mp4").stat().st_size, 0)
            self.assertFalse(list(folder.glob("frame-*.png")))
            self.assertTrue((folder / "photo-keep.png").exists())
            self.assertEqual((folder / "camera.pwcam").read_text(), "keep")

    def test_failed_encoder_preserves_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = pathlib.Path(directory)
            p = folder / "frame-000000.png"
            png(p, (0, 0, 0))
            with patch.object(video, "encoder", side_effect=RuntimeError("no encoder")):
                with self.assertRaises(RuntimeError):
                    video.encode(folder, 30, 1)
            self.assertTrue(p.exists())
            self.assertFalse((folder / "video.mp4").exists())

    def test_bad_sequence_and_existing_video(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = pathlib.Path(directory)
            p = folder / "frame-000001.png"
            png(p, (0, 0, 0))
            with self.assertRaises(RuntimeError):
                video.encode(folder, 30)
            p.rename(folder / "frame-000000.png")
            (folder / "video.mp4").write_bytes(b"existing")
            with self.assertRaises(RuntimeError):
                video.encode(folder, 30)
            self.assertTrue((folder / "frame-000000.png").exists())
            self.assertEqual((folder / "video.mp4").read_bytes(), b"existing")


if __name__ == "__main__":
    unittest.main()
