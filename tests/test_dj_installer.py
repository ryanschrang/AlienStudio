#!/usr/bin/env python3
"""The DJ Setup must install beside Alien Studio, whether that is a per-user or an all-users install."""
from pathlib import Path
import unittest

SCRIPT = (Path(__file__).resolve().parents[1] / "packaging" / "windows" / "AlienDJ.iss").read_text(encoding="utf-8")


class DjInstaller(unittest.TestCase):
    def test_finds_an_all_users_install(self):
        self.assertIn("HKLM64", SCRIPT)

    def test_uses_the_setup_loaders_own_elevation(self):
        # A self-relaunch with "runas" from [Code] failed with "Access is denied" on a real machine.
        self.assertIn("PrivilegesRequired=admin\n", SCRIPT)
        self.assertNotIn("runas", SCRIPT)

    def test_follows_alien_studio_not_an_earlier_dj_folder(self):
        self.assertIn("UsePreviousAppDir=no", SCRIPT)
        self.assertIn("UsePreviousPrivileges=no", SCRIPT)


if __name__ == "__main__":
    unittest.main()
