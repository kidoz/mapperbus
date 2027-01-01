#!/usr/bin/env python3
"""Notify maintainers of newly updated public notices from wrap publishers."""

from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import sys
from urllib.request import Request, urlopen

from ci_report import wraps


def last_update(repo):
    url = (f"https://api.github.com/repos/{repo}/security-advisories"
           "?state=published&sort=updated&direction=desc&per_page=1")
    request = Request(url, headers={"Accept": "application/vnd.github+json"})
    with urlopen(request, timeout=20) as response:
        entries = json.load(response)
    if entries:
        return datetime.fromisoformat(entries[0]["updated_at"].replace("Z", "+00:00"))
    return None


def main():
    # Overlap weekly runs so scheduling jitter does not create a gap.
    cutoff = datetime.now(timezone.utc) - timedelta(days=9)
    attention = False
    directory = Path(__file__).resolve().parents[1] / "subprojects"
    for _, repo, _, _ in wraps(directory):
        try:
            updated = last_update(repo)
        except (OSError, ValueError, KeyError, TypeError) as error:
            print(f"Could not check {repo}: {error}", file=sys.stderr)
            attention = True
            continue
        if updated and updated >= cutoff:
            print(f"Review recent notices at https://github.com/{repo}/security/advisories")
            attention = True
        else:
            print(f"{repo} has no recent updates")
    return int(attention)


if __name__ == "__main__":
    sys.exit(main())
