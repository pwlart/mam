#!/usr/bin/env python3
"""Repository-boundary regressions; generated files only, no network or devices."""
import base64
import contextlib
import io
from pathlib import Path
import subprocess
import tempfile
import unittest

import check_repository


class RepositoryBoundaryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="mam docs boundary ")
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.root = self.base / "checkout with spaces"
        (self.root / "docs").mkdir(parents=True)
        self.document = self.root / "docs" / "guide.md"
        self.document.write_text("# Guide\n")
        (self.root / "README.md").write_text("# MAM\n")
        (self.root / "docs" / "space name.md").write_text("# Local\n")
        self.outside = self.base / "private.md"
        self.outside.write_text("# Must not become a dependency\n")

    def error(self, target):
        return check_repository.local_link_error(self.root, self.document, target)

    def test_local_links_and_encoded_spaces_remain_usable(self):
        for target in ("../README.md#start", "space%20name.md", "<space name.md>",
                       "../docs/./guide.md?view=1#part", "#local"):
            with self.subTest(target=target):
                self.assertIsNone(self.error(target))

    def test_external_urls_are_not_network_checked(self):
        for target in ("https://example.invalid/manual", "mailto:dev@example.invalid"):
            self.assertIsNone(self.error(target))

    def test_existing_parent_file_is_rejected(self):
        self.assertIn("escapes repository", self.error("../../private.md"))

    def test_encoded_escape_is_rejected(self):
        self.assertIn("escapes repository", self.error("%2e%2e/%2e%2e/private.md"))

    def test_sibling_with_same_prefix_is_not_within_checkout(self):
        sibling = self.base / (self.root.name + "-private")
        sibling.mkdir()
        (sibling / "guide.md").write_text("# Outside\n")
        self.assertIn("escapes repository", self.error("../../" + sibling.name + "/guide.md"))

    def test_symlink_to_existing_external_file_is_rejected(self):
        (self.root / "docs" / "alias.md").symlink_to(self.outside)
        self.assertIn("escapes repository", self.error("alias.md"))

    def test_absolute_and_file_uri_links_are_not_portable(self):
        for target in (str(self.outside), self.outside.as_uri(), str(self.document)):
            self.assertIn("nonportable", self.error(target))

    def test_missing_local_file_is_still_reported(self):
        self.assertIn("missing relative link", self.error("not-created.md"))

    def test_png_exception_is_scoped_to_documentation_screenshots(self):
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        screenshots = self.root / "docs" / "screenshots"
        screenshots.mkdir()
        # A single transparent pixel.
        pixel = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwC"
                                 "AAAAC0lEQVR42mNgYAAAAAMAASsJTYQAAAAASUVORK5CYII=")
        (screenshots / "play.png").write_bytes(pixel)
        (screenshots / "broken.png").write_bytes(pixel[:-12])
        (screenshots / "large.png").write_bytes(pixel + bytes(2 * 1024 * 1024))
        (self.root / "other.png").write_bytes(pixel)
        errors = io.StringIO()
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(errors):
            self.assertTrue(check_repository.check(self.root))
        self.assertCountEqual(errors.getvalue().splitlines(), [
            "docs/screenshots/broken.png: invalid PNG screenshot",
            "docs/screenshots/large.png: oversized or binary source",
            "other.png: oversized or binary source",
        ])

    def test_checker_rejects_reference_and_angle_links_to_parent(self):
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        self.document.write_text("[guide][private]\n[private]: ../../private.md\n"
                                 "[other](<../../private.md>)\n")
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            failed = check_repository.check(self.root)
        self.assertTrue(failed)
        self.assertEqual(output.getvalue().count("link escapes repository"), 2)


if __name__ == "__main__":
    unittest.main()
