# python3 -m unittest discover -s tools/release
import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import release

PACKAGE = 'substitutions:\n  smartsovol_version: "0.2.0"\n'
CONFIG_H = "#define SMARTSOVOL_FW_MAJOR 1\n#define SMARTSOVOL_FW_MINOR 2\n"
CHANGELOG = "# Changelog\n\n## 0.2.0, dryer firmware 1.2\n\nNew.\n\n## 0.1.0, dryer firmware 1.1\n\nOld.\n"


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.files = {}
        self.addCleanup(mock.patch.stopall)
        mock.patch.object(release, "ROOT", self.dir).start()
        for name, text in (("PACKAGE", PACKAGE), ("CONFIG_H", CONFIG_H), ("CHANGELOG", CHANGELOG)):
            self.files[name] = self.dir / name
            self.files[name].write_text(text)
            mock.patch.object(release, name, self.files[name]).start()

    def test_versions_must_agree(self):
        cases = [
            # (file to change, old, new, tag, error or None)
            (None, "", "", "v0.2.0", None),
            (None, "", "", None, None),
            (None, "", "", "v0.1.0", "doesn't match"),
            ("CHANGELOG", "## 0.2.0, dryer firmware 1.2", "## 0.2.0, dryer firmware 1.1", None, "config.h builds 1.2"),
            ("CHANGELOG", "## 0.2.0", "## 0.3.0", None, "newest entry is 0.3.0"),
            ("CHANGELOG", "## 0.2.0, dryer", "## 0.2.0 dryer", None, "newest entry is 0.1.0"),
            ("PACKAGE", '"0.2.0"', "0.2.0", None, "no smartsovol_version"),
        ]
        for name, old, new, tag, error in cases:
            with self.subTest(name=name, new=new, tag=tag):
                originals = {n: p.read_text() for n, p in self.files.items()}
                if name:
                    self.files[name].write_text(originals[name].replace(old, new))
                try:
                    if error is None:
                        self.assertEqual(release.check(tag), "0.2.0")
                    else:
                        with self.assertRaisesRegex(release.ReleaseError, error):
                            release.check(tag)
                finally:
                    for n, text in originals.items():
                        self.files[n].write_text(text)

    def test_manifest_serves_web_installer_and_update_check(self):
        factory, ota = self.dir / "f.bin", self.dir / "o.bin"
        factory.write_bytes(b"factory")
        ota.write_bytes(b"ota image")
        out = self.dir / "site"
        release.site(out, [("ESP32-C3", factory, ota)], "0.2.0")

        manifest = json.loads((out / "manifest.json").read_text())
        # Fields ESPHome's http_request update requires (http_request_update.cpp)
        # and ESP Web Tools reads; paths resolve against the manifest's directory.
        self.assertEqual((manifest["name"], manifest["version"]), ("SmartSovol", "0.2.0"))
        (build,) = manifest["builds"]
        self.assertEqual(build["chipFamily"], "ESP32-C3")
        self.assertEqual((out / build["parts"][0]["path"]).read_bytes(), b"factory")
        self.assertEqual(build["parts"][0]["offset"], 0)
        self.assertEqual((out / build["ota"]["path"]).read_bytes(), b"ota image")
        self.assertEqual(build["ota"]["md5"], hashlib.md5(b"ota image").hexdigest())
        self.assertEqual(build["ota"]["summary"], "SmartSovol 0.2.0, dryer firmware 1.2")
        self.assertTrue(build["ota"]["release_url"].endswith("/releases/tag/v0.2.0"))


if __name__ == "__main__":
    unittest.main()
