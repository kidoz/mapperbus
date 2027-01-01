#!/usr/bin/env python3
"""Sign and notarize a private copy of MapperBus.app for external distribution."""

import argparse
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile


def run(*args):
    return subprocess.run(args, check=True, text=True, stdout=subprocess.PIPE).stdout


def archive(app, path):
    run("ditto", "-c", "-k", "--keepParent", app, path)


def distribute(source, destination, identity, profile):
    if not re.fullmatch(r"Developer ID Application: .+ \([A-Z0-9]{10}\)", identity):
        raise ValueError("Provide the full Developer ID Application certificate name")
    if not profile.strip():
        raise ValueError("A notarytool keychain profile is required")
    if source.name != "MapperBus.app" or source.is_symlink() or not source.is_dir():
        raise ValueError("Expected a locally built MapperBus.app")
    if destination.suffix != ".zip" or os.path.lexists(destination):
        raise ValueError("Choose a new .zip file")
    if destination.resolve().is_relative_to(source.resolve()):
        raise ValueError("The output must be outside the application")
    if any(item.is_symlink() for item in source.rglob("*")):
        raise ValueError("The local MapperBus bundle should not contain symlinks")
    with (source / "Contents/Info.plist").open("rb") as stream:
        metadata = plistlib.load(stream)
    if (metadata.get("CFBundleIdentifier") != "dev.mapperbus.gui"
            or metadata.get("CFBundleExecutable") != "mapperbus"):
        raise ValueError("Unexpected application identity")
    run("codesign", "--verify", "--deep", "--strict", source)
    destination.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        app = Path(tmp) / source.name
        shutil.copytree(source, app, symlinks=True)
        sign = ("codesign", "--force", "--options", "runtime", "--timestamp", "--sign", identity)
        for library in sorted((app / "Contents/Frameworks").iterdir()):
            if not library.is_file() or library.suffix != ".dylib":
                raise ValueError(f"Unexpected library entry {library.name}")
            run(*sign, library)
        entitlements = Path(tmp) / "entitlements.plist"
        entitlements.write_bytes(plistlib.dumps({"com.apple.security.device.audio-input": True}))
        run(*sign, "--entitlements", entitlements, app)
        run("codesign", "--verify", "--deep", "--strict", app)
        submission = Path(tmp) / "submission.zip"
        archive(app, submission)
        response = json.loads(run("xcrun", "notarytool", "submit", submission,
                                  "--keychain-profile", profile, "--wait", "--output-format", "json"))
        if response.get("status") != "Accepted":
            raise RuntimeError(f"Notarization was not accepted, submission {response.get('id')}")
        run("xcrun", "stapler", "staple", app)
        run("xcrun", "stapler", "validate", app)
        run("spctl", "--assess", "--type", "execute", app)
        final = Path(tmp) / "distribution.zip"
        archive(app, final)
        # Same filesystem, atomic publication, no clobbering an earlier release.
        os.link(final, destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--identity", required=True)
    parser.add_argument("--keychain-profile", required=True)
    args = parser.parse_args()
    if sys.platform != "darwin":
        parser.error("Distribution requires macOS and Xcode")
    distribute(args.app.absolute(), args.output.absolute(), args.identity, args.keychain_profile)
    print(f"Created {args.output}")


if __name__ == "__main__":
    main()
