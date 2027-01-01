"""Offline checks for CI reports, notice handling and macOS distribution."""

from contextlib import redirect_stderr, redirect_stdout
from datetime import datetime, timezone
from io import BytesIO, StringIO
import json
from pathlib import Path
import plistlib
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import ci_report
import distribute_macos
import upstream_notices


class ReportingTests(unittest.TestCase):
    def test_partial_and_all_skipped(self):
        def row(name, summary):
            return json.dumps(dict(name=name, stdout=summary, result="OK"))
        lines = list(ci_report.coverage([
            row("dma", "test cases: 4 | 4 skipped\nassertions: - none -"),
            row("fds", "test cases: 10 | 1 passed | 9 skipped"),
            row("other", "All tests passed (3 assertions in 1 test case)"),
        ]))
        self.assertIn("4/4 cases skipped (all skipped)", lines[0])
        self.assertIn("9/10 cases skipped", lines[1])
        self.assertEqual(lines[-1], "3 Meson targets reported, 13 Catch2 cases skipped")

    def test_link_skip_is_identified(self):
        separator = "-" * 79
        output = f"{separator}\nLinked paths\n{separator}\nfile.cpp:9: SKIPPED:\ntest cases: 1 | 1 skipped"
        lines = list(ci_report.coverage([json.dumps(dict(name="state", stdout=output, result="OK"))]))
        self.assertIn("  - Linked paths", lines)

    def test_upstreams_are_pinned(self):
        directory = Path(__file__).resolve().parents[1] / "subprojects"
        repos = {name: repo for name, repo, _, _ in ci_report.wraps(directory)}
        self.assertEqual(repos["nodalkit"], "kidoz/nodalkit")
        self.assertEqual(repos["sdl3"], "libsdl-org/SDL")
        self.assertEqual(len(repos), len(list(directory.glob("*.wrap"))))

    @patch("upstream_notices.urlopen")
    def test_public_notice_timestamp(self, fetch):
        fetch.return_value = BytesIO(b'[{"updated_at":"2026-03-01T10:15:00Z"}]')
        stamp = upstream_notices.last_update("example/project")
        self.assertEqual(stamp, datetime(2026, 3, 1, 10, 15, tzinfo=timezone.utc))
        self.assertIn("state=published", fetch.call_args.args[0].full_url)

    @patch("upstream_notices.last_update")
    def test_unavailable_or_recent_feed_requires_review(self, update):
        with redirect_stdout(StringIO()), redirect_stderr(StringIO()):
            update.return_value = None
            self.assertEqual(upstream_notices.main(), 0)
            update.return_value = datetime.now(timezone.utc)
            self.assertEqual(upstream_notices.main(), 1)
            update.side_effect = OSError("offline")
            self.assertEqual(upstream_notices.main(), 1)


class DistributionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.app = root / "MapperBus.app"
        self.output = root / "release.zip"
        contents = self.app / "Contents"
        (contents / "Frameworks").mkdir(parents=True)
        (contents / "Frameworks/fixture.dylib").touch()
        (contents / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundleIdentifier": "dev.mapperbus.gui",
            "CFBundleExecutable": "mapperbus",
        }))
        self.identity = "Developer ID Application: Example (1234567890)"
        self.status = "Accepted"
        self.commands = []

    def command(self, *args):
        self.commands.append(args)
        if args[0] == "ditto":
            args[-1].write_bytes(args[-1].name.encode())
        if args[1] == "notarytool":
            return json.dumps({"status": self.status, "id": "test"})

    def distribute(self):
        with patch("distribute_macos.run", side_effect=self.command):
            distribute_macos.distribute(self.app, self.output, self.identity, "test-profile")

    def test_stapled_archive_only(self):
        self.distribute()
        self.assertEqual(self.output.read_bytes(), b"distribution.zip")
        self.assertEqual([cmd[0] for cmd in self.commands], [
            "codesign", "codesign", "codesign", "codesign", "ditto",
            "xcrun", "xcrun", "xcrun", "spctl", "ditto",
        ])
        self.assertEqual(self.commands[1][-1].name, "fixture.dylib")
        self.assertIn("--entitlements", self.commands[2])
        self.assertNotEqual(self.commands[2][-1], self.app)
        self.assertEqual(self.commands[6][2], "staple")
        self.assertEqual(self.commands[7][2], "validate")
        with self.assertRaises(ValueError):
            self.distribute()

    def test_rejected_submission_emits_no_release(self):
        self.status = "Invalid"
        with self.assertRaises(RuntimeError):
            self.distribute()
        self.assertFalse(self.output.exists())
        self.assertEqual(self.commands[-1][1], "notarytool")

    def test_adhoc_identity_cannot_submit(self):
        self.identity = "-"
        with self.assertRaises(ValueError):
            self.distribute()
        self.assertEqual(self.commands, [])

    def test_failed_assessment_emits_no_release(self):
        original = self.command

        def reject(*args):
            if args[0] == "spctl":
                raise subprocess.CalledProcessError(1, args)
            return original(*args)

        self.command = reject
        with self.assertRaises(subprocess.CalledProcessError):
            self.distribute()
        self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
