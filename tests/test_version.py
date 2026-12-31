"""Exercise cmake/AlienVersion.cmake against throwaway repositories."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "cmake/AlienVersion.cmake"


class VersionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.repo = self.root / "repo"
        self.repo.mkdir()
        (self.repo / "CMakeLists.txt").write_text("project(AlienStudio VERSION 1.0.0 LANGUAGES CXX)\n")
        self.header = self.root / "out/AlienVersion.h"

    def git(self, *args, cwd=None):
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid",
                        "-c", "commit.gpgsign=false", *args],
                       cwd=cwd or self.repo, check=True, capture_output=True)

    def commits(self, count):
        if not (self.repo / ".git").exists():
            self.git("init", "-q")
            self.git("add", "CMakeLists.txt")
        for _ in range(count):
            self.git("commit", "-q", "--allow-empty", "-m", "c")

    def version(self, source=None, number=None):
        env = {k: v for k, v in os.environ.items() if k != "ALIEN_BUILD_NUMBER"}
        if number is not None:
            env["ALIEN_BUILD_NUMBER"] = number
        run = subprocess.run([shutil.which("cmake"), f"-DSOURCE_DIR={source or self.repo}",
                              f"-DOUTPUT={self.header}", "-DPRINT=ON", "-P", str(SCRIPT)],
                             env=env, check=True, capture_output=True, text=True)
        return run.stdout.strip()

    def define(self, name):
        for line in self.header.read_text().splitlines():
            parts = line.split(maxsplit=2)
            if parts[:2] == ["#define", name]:
                return parts[2].strip('"')
        self.fail(f"{name} is not in the header")

    def test_commit_count_is_the_build_number(self):
        self.commits(3)
        self.assertEqual(self.version(), "1.0.3")
        self.assertEqual(self.define("ALIEN_VERSION_STRING"), "1.0.3")
        self.assertEqual(self.define("ALIEN_VERSION_RC"), "1,0,3,0")
        self.assertRegex(self.define("ALIEN_VERSION_COMMIT"), r"^[0-9a-f]{8,}$")
        self.commits(1)
        self.assertEqual(self.version(), "1.0.4")

    def test_header_is_left_alone_when_nothing_changed(self):
        self.commits(1)
        self.version()
        os.utime(self.header, (1, 1))
        self.version()
        self.assertEqual(self.header.stat().st_mtime, 1)

    def test_uncommitted_change_is_marked(self):
        self.commits(1)
        (self.repo / "untracked.txt").write_text("ignored")
        self.version()
        self.assertFalse(self.define("ALIEN_VERSION_COMMIT").endswith("+"))
        (self.repo / "CMakeLists.txt").write_text("project(AlienStudio VERSION 1.0.0 LANGUAGES CXX)\n#\n")
        self.version()
        self.assertTrue(self.define("ALIEN_VERSION_COMMIT").endswith("+"))

    def test_shallow_clone_is_not_counted(self):
        self.commits(3)
        clone = self.root / "shallow"
        self.git("clone", "-q", "--depth", "1", self.repo.as_uri(), str(clone), cwd=self.root)
        self.assertEqual(self.version(source=clone), "1.0.0")
        self.assertEqual(self.version(source=clone, number="77"), "1.0.77")

    def test_source_without_git(self):
        env_ceiling = os.environ.get("GIT_CEILING_DIRECTORIES")
        os.environ["GIT_CEILING_DIRECTORIES"] = str(self.root)
        self.addCleanup(lambda: os.environ.__setitem__("GIT_CEILING_DIRECTORIES", env_ceiling)
                        if env_ceiling else os.environ.pop("GIT_CEILING_DIRECTORIES"))
        self.assertEqual(self.version(), "1.0.0")
        self.assertEqual(self.define("ALIEN_VERSION_COMMIT"), "unknown")


if __name__ == "__main__":
    unittest.main()
