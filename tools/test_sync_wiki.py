import re
import tempfile
import unittest
from pathlib import Path

from sync_wiki import PAGES, sync


class WikiTests(unittest.TestCase):
    def test_repeat_publish(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp)
            home = dest / "Home.md"
            home.write_text("Handwritten")
            sync(dest)
            before = {p: p.read_bytes() for p in dest.glob("*.md")}
            self.assertEqual(len(before), 20)
            self.assertEqual(home.read_text(), "Handwritten")
            for slug in PAGES:
                content = (dest / (slug + ".md")).read_text(encoding="utf8")
                for link in re.findall(r"\]\(([^)]+)\)", content):
                    self.assertTrue(link.startswith("https://"), link)
            sync(dest)
            self.assertEqual(before, {p: p.read_bytes() for p in dest.glob("*.md")})
            page = dest / "Mixer.md"
            page.write_text("Handwritten")
            with self.assertRaises(ValueError):
                sync(dest)
            self.assertEqual(page.read_text(), "Handwritten")


if __name__ == "__main__":
    unittest.main()
