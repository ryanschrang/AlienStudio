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
    echo AlienStudio-Setup-1.0.12.exe
    echo AlienStudio-Setup-1.0.13.exe
    echo AlienStudio-Setup.exe
    echo AlienStudio-linux-x86_64.deb
    echo other.txt
fi
if [[ "$*" == "release upload"* && -n "$FAIL_UPLOAD" ]]; then exit 1; fi
""")
        mock.chmod(0o755)
        self.env = dict(PATH=f"{self.root}:/usr/bin:/bin", GH_REPO="owner/repo",
                        VERSION="1.0.13", GITHUB_REF_TYPE="branch", GITHUB_SHA="123")
        for name in ("Setup-1.0.13.exe", "DJ-Setup-1.0.13.exe", "1.0.13-macos-universal.dmg",
                     "1.0.13-linux-x86_64.deb", "1.0.13-linux-x86_64.rpm",
                     "1.0.13-linux-x86_64.AppImage"):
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
        deleted = [line.split()[3] for line in calls.splitlines() if "delete-asset" in line]
        self.assertEqual(deleted, ["AlienStudio-Setup-1.0.12.exe"])
        self.assertEqual(len((self.root / "SHA256SUMS.txt").read_text().splitlines()), 12)
        subprocess.run(["sha256sum", "-c", "SHA256SUMS.txt"], cwd=self.root, check=True)

    def test_download_links_have_fixed_names(self):
        """The wiki and docs link to these names, so every release must carry them."""
        fixed = {"AlienStudio-Setup.exe": "Setup-1.0.13.exe", "AlienStudio-DJ-Setup.exe": "DJ-Setup-1.0.13.exe",
                 "AlienStudio-macos-universal.dmg": "1.0.13-macos-universal.dmg",
                 "AlienStudio-linux-x86_64.deb": "1.0.13-linux-x86_64.deb",
                 "AlienStudio-linux-x86_64.rpm": "1.0.13-linux-x86_64.rpm",
                 "AlienStudio-linux-x86_64.AppImage": "1.0.13-linux-x86_64.AppImage"}
        for env, command in ((dict(), "release upload"),
                             (dict(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v1.0.13"), "release create")):
            self.log.unlink(missing_ok=True)
            self.assertEqual(self.publish(**env), 0)
            sent = next(l for l in self.log.read_text().splitlines() if l.startswith(command)).split()
            for name, content in fixed.items():
                self.assertIn(name, sent)
                self.assertEqual((self.root / name).read_text(), content)

    def test_only_matching_tag_creates_draft(self):
        self.assertNotEqual(self.publish(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v1.0.12"), 0)
        self.assertFalse(self.log.exists())
        self.assertEqual(self.publish(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v1.0.13"), 0)
        self.assertIn("release create v1.0.13 --verify-tag --draft", self.log.read_text())


if __name__ == "__main__":
    unittest.main()
