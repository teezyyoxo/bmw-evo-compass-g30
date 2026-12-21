<!-- SPDX-License-Identifier: MPL-2.0 -->
<p align="center">
  <img src="docs/hero.jpg" alt="Compass · G30 edition for NBT Evo" width="1200" />
</p>

<p align="center">
  <a href="CHANGELOG.md"><img src="docs/status.svg" alt="Preview 0.1.0 · NBT Evo · Bridge 1.10 · MPL-2.0" width="491" /></a>
</p>

<p align="center">
  <strong>North stays up. The pointer follows the car.</strong><br />
  See your heading on the center display even when the cluster has no drawing terminal.
</p>

<p align="center">
  <a href="#reading-the-dial">Reading the dial</a> &nbsp;·&nbsp;
  <a href="#build">Build</a> &nbsp;·&nbsp;
  <a href="#roadmap">Roadmap</a> &nbsp;·&nbsp;
  <a href="CHANGELOG.md">Changelog</a>
</p>

> [!IMPORTANT]
> **Developer preview.** This fork uses [`tg-compass`](release/package.args) and appears as **Compass Dev**. No signed build has been published. Modifying the head unit can disable it and require professional recovery. Read the [disclaimer](DISCLAIMER.md) before testing. Use the controls only while parked.

## Reading the dial

| On screen | Meaning |
| --- | --- |
| **Blue pointer** | The service reports a current heading. With Demo off, the car supplies it. |
| **Muted pointer** | The service is showing a saved heading or running Demo. |
| **No pointer** | No valid heading has arrived. The dial stays visible. |

For example, **045° NE** puts the pointer halfway between north and east. The service details beside the dial report cluster availability separately. Hold **BACK** to close the foreground view.

## Center screen and cluster

The center dial uses the service’s heading directly. **No drawing terminal found** describes the instrument cluster. It does not prevent the center dial from drawing.

On a compatible cluster, the optional second view shares the turn-arrow area with navigation. Choose **Auto**, **Classic** or **Plane** in the cluster settings. Orientation, palette and needle style apply to that cluster view. Use **Demo** while parked to check motion, then turn it off for live readings.

## Build

Use the [pinned SDK](https://github.com/NBTFoundry/sdk/tree/678b282871ecf3b0529ae881adecd964e2217e86) in `../sdk` with its submodules. The full Linux build needs Python 3, GCC and the X11, EGL and GLES development headers. The first command runs the focused regression tests without a car.

```sh
bash tests/preview.sh
make host test
```

For the head unit, run `make -C ../sdk toolchain` once, then `make native native-check`. Signing is a separate step. See the [original build and usage notes](https://github.com/beyondblog/bmw-evo-compass/blob/7f3b84f71fd9773329a3933fdd60915126265bb7/README.md) for additional dependencies and background.

## Roadmap

- [x] Draw an eight-direction compass on the center screen.
- [ ] Verify contrast, label spacing and the saved-heading state at 1440 × 540.
- [ ] Check cluster handoff when factory navigation starts and stops.

## Credits

This independent [NBT Manager](https://github.com/NBTFoundry/manager) fork starts from [beyondblog/bmw-evo-compass](https://github.com/beyondblog/bmw-evo-compass/tree/7f3b84f71fd9773329a3933fdd60915126265bb7) · [MPL-2.0](LICENSE). Original work by beyondblog. Terminal research by [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto), [nbtevo-carplay-advanced](https://github.com/st1ng/nbtevo-carplay-advanced), [nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto) and [ahead-hud](https://github.com/boringmods/ahead-hud). See the [font and SDK notices](legal/NOTICE.txt).

---

<p align="center">
  <strong>G30 &nbsp; / &nbsp; NBT Evo</strong><br />
  <a href="https://github.com/teezyyoxo/mdeck-engine-codes-g30">MDeck Engine Codes</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/mdeck-gauges-g30">MDeck Gauges</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/mdeck-shift-g30">MDeck Shift</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nbt-manager-decks-g30">NBT Manager Decks</a><br />
  <strong>Compass</strong> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-gauges-g30">Gauges</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-diagnostics-g30">Diagnostics</a> &nbsp;·&nbsp; <a href="https://github.com/teezyyoxo/nf-aura-g30">Aura</a>
</p>
