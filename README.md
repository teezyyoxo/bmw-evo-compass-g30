<!-- SPDX-License-Identifier: MPL-2.0 -->
<p align="center">
  <img src="docs/hero.jpg" alt="Compass · G30 edition for NBT Evo" width="1200" />
</p>

<p align="center">
  <a href="CHANGELOG.md"><img src="docs/status.svg" alt="Preview 0.1.2 · NBT Evo · Bridge 1.10 · MPL-2.0" width="491" /></a>
</p>

<p align="center">
  <strong>Five ways to see your heading on the widescreen.</strong><br />
  See your heading on the center display even when the cluster has no drawing terminal.
</p>

<p align="center">
  <a href="#reading-the-dial">Reading the dial</a> &nbsp;·&nbsp;
  <a href="#screenshots">Screenshots</a> &nbsp;·&nbsp;
  <a href="#build">Build</a> &nbsp;·&nbsp;
  <a href="#roadmap">Roadmap</a> &nbsp;·&nbsp;
  <a href="CHANGELOG.md">Changelog</a>
</p>

> [!IMPORTANT]
> **Developer preview.** This fork uses [`tg-compass`](release/package.args) and appears as **Compass Dev**. No signed build has been published. Modifying the head unit can disable it and require professional recovery. Read the [disclaimer](DISCLAIMER.md) before testing. Use the controls only while parked.

## Screenshots

The **Boeing EXPANDED** scale now spans 998 pixels on the 1440 × 540 display. Compare the same simulated heading below. The 130° sector, center reference and aircraft symbol stay fixed. The controller hints now sit in the middle of the footer.

**Boeing EXPANDED · 0.1.2 · 998 px**

![Wide Boeing arc at 355 degrees with centered controller hints](docs/boeing.png)

**Boeing EXPANDED · 0.1.1 · 502 px**

![Previous narrow arc at 355 degrees with left-aligned hints](docs/boeing-0.1.1.png)

**Dial**

![North-up dial with the Dart needle just left of north](docs/dial.png)

**Horizontal**

![Heading tape crossing north below the fixed marker](docs/horizontal.png)

**Airbus ROSE**

![Full compass rose around the aircraft reference](docs/rose.png)

**Airbus ARC**

![Forward arc with dashed guide rings](docs/arc.png)

[Display settings](docs/settings.png) · [All eight needles](docs/needles.png) · [Heading details](docs/details.png) · [Credits](docs/about.png)

## Reading the dial

Turn the iDrive controller to switch styles. All five use the same heading. These examples show **355°**, five degrees west of north.

| Style | How to read it |
| --- | --- |
| [Dial](docs/dial.png) | North stays at the top. The needle turns around the center pin. |
| [Horizontal](docs/horizontal.png) | A 120° tape moves under a fixed center marker. |
| [Airbus ROSE](docs/rose.png) | A full circle turns around the aircraft symbol. |
| [Airbus ARC](docs/arc.png) | The upper arc shows the sector ahead of the car. |
| [Boeing EXPANDED](docs/boeing.png) | The dashed reference bisects the 130° sector. |

The aviation scales label tens of degrees, so **36** means north. The inner arcs are visual guides.

### Controls

| Action | Result |
| --- | --- |
| OPTION or long touch on the compass | Open display settings |
| Turn in settings | Highlight a row |
| Press, tap a row or nudge right or left | Change the highlighted value |
| Press or tap the compass | Show heading source and cluster details |
| BACK | Return to the previous screen |
| Hold BACK | Close and save your preferences |

![Display settings](docs/settings.png)

**Dial needle** changes only the north-up dial. In menu order, choose Dart, Diamond, Arrow, Twin V, Blade, Glider, Spear or Vector. The fixed center pin is the pivot for all eight. Accent colors apply to all five styles.

![The eight dial needles at 045 degrees, in menu order](docs/needles.png)

**Smooth** interpolates new readings over 120 ms, following the shortest turn through north. **Direct** displays every received heading immediately. A jump over 90° snaps to the new bearing in either mode. Redraws target about 30 per second during motion. The car determines when fresh headings arrive. A saved heading is muted and marked **Last known**. No heading means no needle. **Demo** shows simulated motion.

![Separate details page](docs/details.png)
![About the original and G30 versions](docs/about.png)

The individual screens use simulated input at 1440 × 540. The needle comparison combines eight dial crops.

## Center screen and cluster

Compass Dev has its own service report. Stop the catalog Compass service before testing to keep the cluster under one service’s control. **No drawing terminal found** describes the instrument cluster. It does not prevent the center dial from drawing.

On a compatible cluster, the optional second view shares the turn-arrow area with navigation. Choose **Auto**, **Classic** or **Plane** in the cluster settings. Orientation, palette and needle style apply to that cluster view. Use **Demo** while parked to check motion, then turn it off for live readings.

## Build

Use the [pinned SDK](https://github.com/NBTFoundry/sdk/tree/678b282871ecf3b0529ae881adecd964e2217e86) in `../sdk` with its submodules. The full Linux build needs Python 3, GCC and the X11, EGL and GLES development headers. The first command runs the focused regression tests without a car.

```sh
bash tests/preview.sh
make host test
```

For the head unit, run `make -C ../sdk toolchain` once, then `make native native-check`. Signing is a separate step. See the [original build and usage notes](https://github.com/beyondblog/bmw-evo-compass/blob/7f3b84f71fd9773329a3933fdd60915126265bb7/README.md) for additional dependencies and background.

## Roadmap

- [x] Show five compass styles with centered controls.
- [x] Check the expanded arc through north with simulated headings.
- [ ] Verify contrast, label spacing and the saved-heading state at 1440 × 540.
- [ ] Check cluster handoff when factory navigation starts and stops.

## Credits

This independent [NBT Manager](https://github.com/NBTFoundry/manager) fork starts from [beyondblog/bmw-evo-compass](https://github.com/beyondblog/bmw-evo-compass/tree/7f3b84f71fd9773329a3933fdd60915126265bb7) · [MPL-2.0](LICENSE). Original work by beyondblog. G30 modifications by [@teezyyoxo](https://github.com/teezyyoxo). Terminal research by [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto), [nbtevo-carplay-advanced](https://github.com/st1ng/nbtevo-carplay-advanced), [nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto) and [ahead-hud](https://github.com/boringmods/ahead-hud). See the [font and SDK notices](legal/NOTICE.txt).

---

<p align="center">
  <strong>G30 &nbsp; / &nbsp; NBT Evo</strong><br />
  <a href="https://github.com/teezyyoxo/mdeck-engine-codes-g30">MDeck Engine Codes</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/mdeck-gauges-g30">MDeck Gauges</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/mdeck-shift-g30">MDeck Shift</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nbt-manager-decks-g30">NBT Manager Decks</a><br />
  <strong>Compass</strong> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-gauges-g30">Gauges</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-diagnostics-g30">Diagnostics</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-aura-g30">Aura</a>
</p>
