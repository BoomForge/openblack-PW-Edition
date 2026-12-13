#!/usr/bin/env python3
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import pw_manager as m

class ManagerTest(unittest.TestCase):
    def test_select_release(self):
        def release(n, draft=False):
            return dict(tag_name=f"pw-editor-preview-{n}", prerelease=True, draft=draft,
                        assets=[{"name": m.ASSET}, {"name": "SHA256SUMS"}])
        self.assertEqual(m.select_release([release(3, True), release(2), release(1)], 1), (2, "pw-editor-preview-2"))
        self.assertIsNone(m.select_release([release(1)], 1))

    def test_traversal(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            archive = path / "bad.tar.gz"
            with tarfile.open(archive, "w:gz") as tar:
                bad = tarfile.TarInfo("BW-PW/../../escape")
                bad.size = 1
                tar.addfile(bad, io.BytesIO(b"x"))
            with self.assertRaises(RuntimeError):
                m.safe_unpack(archive, path)

    def test_install_upgrade_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            home = Path(temp)
            root = home / ".local/share/bw-pw/editor"
            game = home / "game"
            for name in ("Data", "Scripts", "Audio"):
                (game / name).mkdir(parents=True)
            with patch.object(Path, "home", return_value=home), patch.multiple(m, ROOT=root, RELEASES=root/"versions", CURRENT=root/"current", PREVIOUS=root/"previous"):
                def package(n):
                    p = home / str(n)
                    (p/"runtime/bin").mkdir(parents=True)
                    executable = p/"runtime/bin/openblack"
                    executable.write_text("#!/bin/sh\nexit 0\n")
                    executable.chmod(0o755)
                    (p/"pw_manager.py").write_text("# fixture\n")
                    (p/"build-info.json").write_text(json.dumps({"build":n, "commit":"a"*40}))
                    return p
                m.install(package(1), str(game))
                texture = root/"texture-overrides/meshes/0045.png"
                texture.write_bytes(b"keep")
                m.install(package(2))
                self.assertEqual(m.info(m.CURRENT)["build"], 2)
                self.assertEqual(texture.read_bytes(), b"keep")
                self.assertTrue((home/".local/share/applications/bw-pw-editor.desktop").is_file())
                self.assertTrue((home/".local/share/icons/hicolor/scalable/apps/bw-pw-editor.svg").is_file())
                self.assertIn("Icon=bw-pw-editor", (home/".local/share/applications/bw-pw-editor.desktop").read_text())
                m.rollback()
                self.assertEqual(m.info(m.CURRENT)["build"], 1)
                self.assertEqual(texture.read_bytes(), b"keep")

if __name__ == "__main__":
    unittest.main()
