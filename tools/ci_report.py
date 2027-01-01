#!/usr/bin/env python3
"""Summarize Catch2 coverage and configured dependencies from local Meson files."""

import argparse
import configparser
import html
import json
import os
from pathlib import Path
import re


def wraps(directory):
    for path in sorted(directory.glob("*.wrap")):
        config = configparser.ConfigParser(interpolation=None)
        config.read_string(path.read_text(encoding="utf-8"))
        if "wrap-git" in config:
            entry = config["wrap-git"]
            url, pin = entry["url"], entry["revision"]
        else:
            entry = config["wrap-file"]
            url, pin = entry["source_url"], entry["source_hash"]
        repo = re.fullmatch(r"https://github\.com/([\w.-]+/[\w.-]+)(?:/.*)?", url)
        if not repo or not re.fullmatch(r"[a-f0-9]{40}|[a-f0-9]{64}", pin):
            raise ValueError(f"Check upstream and pin for {path.name}")
        yield path.stem, repo[1].removesuffix(".git"), entry.get("directory", ""), pin


def inventory(build):
    yield "Configured source pins (including unused fallbacks)"
    for name, repo, directory, pin in wraps(Path(__file__).resolve().parents[1] / "subprojects"):
        yield f"  {name}  {repo}  {directory}  {pin}"
    info = build / "meson-info"

    def read(name):
        return json.loads((info / f"intro-{name}.json").read_text(encoding="utf-8"))

    for label, entries in [("Subprojects", read("projectinfo")["subprojects"]),
                           ("Detected dependencies", read("dependencies"))]:
        yield label
        for item in sorted(entries, key=lambda x: x["name"]):
            yield f"  {item['name']}  {item['version']}"
    frameworks = build / "MapperBus.app/Contents/Frameworks"
    if frameworks.is_dir():
        yield "Packaged libraries"
        for path in sorted(frameworks.iterdir()):
            yield f"  {path.name}"


def coverage(log):
    skipped = 0
    targets = 0
    for line in log:
        entry = json.loads(line)
        targets += 1
        output = entry.get("stdout", "")
        match = re.search(r"^test cases:\s+(\d+).*?\b(\d+) skipped", output, re.MULTILINE)
        if match:
            total, count = map(int, match.groups())
            skipped += count
            detail = " (all skipped)" if total == count else ""
            yield f"{entry['name']}  {count}/{total} cases skipped{detail}"
            # Catch2's console reporter surrounds each test name with dashed
            # lines. Preserve counts even when a different reporter omits names.
            sections = re.split(r"^-{20,}\s*$", output, flags=re.MULTILINE)
            for name, body in zip(sections[1::2], sections[2::2]):
                if "SKIPPED:" in body:
                    yield "  - " + " ".join(name.split())[:180]
        elif entry["result"] == "SKIP":
            yield f"{entry['name']}  Meson skipped the target"
    if not targets:
        raise ValueError("Meson test log is empty")
    yield f"{targets} Meson targets reported, {skipped} Catch2 cases skipped"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", choices=("inventory", "coverage"))
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    if args.report == "coverage":
        with (args.build / "meson-logs/testlog.json").open(encoding="utf-8") as log:
            lines = list(coverage(log))
    else:
        lines = list(inventory(args.build))
    report = "\n".join(lines)
    print(report)
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8") as output:
            print(f"### {args.report.title()}\n\n<pre>{html.escape(report)}</pre>", file=output)


if __name__ == "__main__":
    main()
