<!-- SPDX-License-Identifier: MPL-2.0 -->
# Compass · Changelog

This fork tracks its own [VERSION](VERSION). The development packages use [`tg-compass`](release/package.args) to keep catalog installations separate.

## 0.1.0 · Unreleased

Development started December 21, 2026. Hardware validation is pending.

### Center display

- Added a north-up dial to the status screen. The ring and direction labels remain visible when the service has no bearing.
- Draw live and saved headings in different colors. Reject out-of-range values before drawing the pointer.
- Kept the cluster terminal and navigation arbitration separate. Updated the package description to explain both displays.

### Tests

- Added checks for north, east, south, west, northeast, all 360 valid bearings and both invalid boundaries.

### Fork history

- Started the independent preview series with a new [README](README.md), original banner, build steps and roadmap. The package build defaults to the version in VERSION and sequence `1000` for this preview.
- Based on [beyondblog/bmw-evo-compass · 0.5.1](https://github.com/beyondblog/bmw-evo-compass/tree/7f3b84f71fd9773329a3933fdd60915126265bb7) at [`7f3b84f7`](https://github.com/beyondblog/bmw-evo-compass/commit/7f3b84f71fd9773329a3933fdd60915126265bb7). [Earlier history](https://github.com/beyondblog/bmw-evo-compass/commits/7f3b84f71fd9773329a3933fdd60915126265bb7/) stays with the original project.
