<!-- SPDX-License-Identifier: MPL-2.0 -->
# Compass · Changelog

This fork tracks its own [VERSION](VERSION). The development packages use [`tg-compass`](release/package.args) to keep catalog installations separate.

## 0.1.2 · December 22, 2026

- Widened the Boeing EXPANDED scale from [502 pixels](docs/boeing-0.1.1.png) to [998 pixels](docs/boeing.png) on the 1440 × 540 display. The three guides widened with it. The scale still covers 130°.
- Kept the heading marker centered and aligned the ticks at fractional headings, including the transition through north.
- Centered the control hints in all five styles, [settings](docs/settings.png), [details](docs/details.png) and [About](docs/about.png).

![Wide Boeing arc at 355 degrees with centered controller hints](docs/boeing.png)

[View all screenshots](README.md#screenshots) · Developer preview 0.1.2 · Sequence 1002

Desktop simulation. In-car testing is pending.

## 0.1.1 · December 22, 2026

- Added Horizontal, Airbus ROSE, Airbus ARC and Boeing EXPANDED alongside the north-up dial.
- Rebalanced the default arrow around a fixed pin. Added eight needle designs, five accent options, smooth and direct motion, and saved preferences.
- Moved technical information to a separate page. Added original and G30 credits to About and the package info.
- Refresh changed in-memory heading reports at intervals of at least 33 ms. Keep the disk fallback at five seconds and use a separate Dev report path.

Developer package sequence 1001. Screen and controller tests used simulated input. Cluster behavior on the G30 is still unverified.

## 0.1.0 · December 21, 2026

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
