"""Exercise the uploader in a temporary asset directory without contacting GitHub."""
from pathlib import Path
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "packaging/publish.sh"


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.log = self.root / "calls"
        mock = self.root / "gh"
        mock.write_text("""#!/bin/bash
echo "$@" >>calls
if [[ "$*" == *"--json assets"* ]]; then
    echo AlienStudio-Setup-0.1.0.12.exe
    echo other.txt
fi
if [[ "$*" == "release upload"* && -n "$FAIL_UPLOAD" ]]; then exit 1; fi
""")
        mock.chmod(0o755)
        self.env = dict(PATH=f"{self.root}:/usr/bin:/bin", GH_REPO="owner/repo",
                        VERSION="0.1.0.13", GITHUB_REF_TYPE="branch", GITHUB_SHA="123")
        for name in ("Setup-0.1.0.13.exe", "DJ-Setup-0.1.0.13.exe", "0.1.0.13-macos-universal.dmg",
                     "0.1.0.13-linux-x86_64.deb", "0.1.0.13-linux-x86_64.rpm",
                     "0.1.0.13-linux-x86_64.AppImage"):
            (self.root / ("AlienStudio-" + name)).write_text(name)

    def publish(self, **env):
        return subprocess.run(["bash", SCRIPT], cwd=self.root, env={**self.env, **env}).returncode

    def test_missing_asset(self):
        next(self.root.glob("*.deb")).unlink()
        self.assertNotEqual(self.publish(), 0)
        self.assertFalse(self.log.exists())

    def test_failed_upload_keeps_previous_release(self):
        self.assertNotEqual(self.publish(FAIL_UPLOAD="yes"), 0)
        self.assertNotIn("delete-asset", self.log.read_text())
        self.assertNotIn("PATCH", self.log.read_text())

    def test_nightly(self):
        self.assertEqual(self.publish(), 0)
        calls = self.log.read_text()
        self.assertLess(calls.index("release upload"), calls.index("delete-asset"))
        self.assertNotIn("other.txt", calls)
        self.assertEqual(len((self.root / "SHA256SUMS.txt").read_text().splitlines()), 6)
        subprocess.run(["sha256sum", "-c", "SHA256SUMS.txt"], cwd=self.root, check=True)

    def test_only_matching_tag_creates_draft(self):
        self.assertNotEqual(self.publish(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.2.0"), 0)
        self.assertFalse(self.log.exists())
        self.assertEqual(self.publish(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.1.0"), 0)
        self.assertIn("release create v0.1.0 --verify-tag --draft", self.log.read_text())


if __name__ == "__main__":
    unittest.main()
