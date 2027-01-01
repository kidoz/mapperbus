# Security and maintenance

## Reporting a concern

Use **Security → Report a vulnerability** on the repository if private
reporting is enabled. Otherwise contact a maintainer privately through their
published profile. If no private channel is listed, request one in a public
issue without posting sensitive details.

Include the MapperBus version or commit, operating system, frontend, packaging
source, and observed behavior. Remove personal paths and account information
from logs. Use synthetic fixtures when possible. Keep commercial ROMs, BIOS
images, saves and credentials out of public reports.

## Scope

Reports should identify whether the issue occurs on the latest release or
the current main branch. This repository does not specify a backport schedule
for older versions.

MapperBus runs locally with the user's file permissions. Use a dedicated,
user-owned save directory. Keep backups before importing old states. Current
snapshots check the loaded media identity, but this does not authenticate
the author of a file. Legacy v3 snapshots lack a media digest. Microphone
capture and monitoring are opt-in settings.

## Dependencies and releases

- CI records pinned fallback sources separately from detected libraries and
  configured subprojects. On macOS it lists the dylibs actually packaged.
  Run `python3 tools/ci_report.py inventory buildDir` after building.
- A weekly workflow checks the latest public notice from each wrap publisher
  through [GitHub's repository advisory feed](https://docs.github.com/en/rest/security-advisories/repository-advisories).
  The job requests review if a notice changed in the previous nine days or a
  feed could not be checked. Match the notice against the version and features
  actually shipped. Review system libraries and upstream channels outside
  GitHub separately. A quiet feed does not certify a build.
- The default macOS bundle is locally signed. For external distribution
  follow the [Developer ID and notarization procedure](docs/how-to/update-branding.md#prepare-a-macos-distribution-archive).
