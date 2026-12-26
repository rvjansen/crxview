import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import crexx_sdk


class TestSDK(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.home = Path(temp.name, "toolchain")
        self.platform = "macos-arm64"
        self.revision = Path("crexx/revision.txt").read_text().strip()
        self.name = f"CREXX-sdk-{self.revision}-{self.platform}.zip"
        self.archive = Path(temp.name, "test.zip")
        self.assets = []
        mock = patch.object(crexx_sdk, "download", self.download)
        mock.start()
        self.addCleanup(mock.stop)

    def download(self, url, path):
        if url.endswith("/tags/dev-snapshot"):
            path.write_text(json.dumps({"assets": self.assets}))
        else:
            self.assertTrue(url.endswith("/" + self.name))
            path.write_bytes(self.archive.read_bytes())

    def fixture(self, forge=True):
        files = "rxc rxas rxlink rxvm library.rxbin classlib.rxbin librxvm_jit_orc.so"
        files += " rxcstream_static.a rxvm_mc_decimal_manual.a librxstdlib_forge.a"
        if forge:
            files += " rxforge"
        with zipfile.ZipFile(self.archive, "w") as archive:
            root = "CREXX-sdk-macos-arm64/"
            archive.writestr(root + "include/crexx_version.h", "version")
            for name in files.split() + [f"lib{x}.a" for x in crexx_sdk.RUNTIME.split()]:
                archive.writestr(root + "bin/" + name, "")
        digest = hashlib.sha256(self.archive.read_bytes()).hexdigest()
        self.assets.append({"name": self.name, "digest": "sha256:" + digest})

    def test_install(self):
        self.fixture()
        self.assertTrue(crexx_sdk.install(self.platform, self.home))
        self.assertEqual((self.home / "generated/crexx_version.h").read_text(), "version")

    def test_wrong_revision(self):
        self.assets.append({"name": self.name.replace(self.revision, "other"), "digest": "x"})
        self.assertFalse(crexx_sdk.install(self.platform, self.home))
        self.assertFalse(self.home.exists())

    def test_without_forge(self):
        self.fixture(False)
        self.assertFalse(crexx_sdk.install(self.platform, self.home))
        self.assertFalse(self.home.exists())

    def test_tampering(self):
        self.fixture()
        self.archive.write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Checksum mismatch"):
            crexx_sdk.install(self.platform, self.home)
        self.assertFalse(self.home.exists())


if __name__ == "__main__":
    unittest.main()
