<!-- SPDX-License-Identifier: MPL-2.0 -->
<p align="center"><img src="release/icon.svg" alt="" height="96"></p>

<h1 align="center">Compass for NBT Manager</h1>

> **Warning: installing or modifying this software can brick your head unit. Recovery may require professional service or replacement, at your expense. Provided AS IS; use at your own risk, subject to applicable law.** [Read the risk and liability disclaimer](DISCLAIMER.md).

The car's heading as a compass **on the instrument cluster** of a BMW with an
NBT Evo (iDrive 6) head unit, built on the [NBT App SDK](https://github.com/NBTFoundry/sdk)
and installed through [NBT Manager](https://github.com/NBTFoundry/manager).

**Status: 0.4.0.** Seen on one car: a BMW F30 with the 6WB cluster (layout
`plane`, buffer 221x158): the needle, the Chinese direction name and the
degrees show. Other clusters are untested.
![The dial in Chinese and English](docs/assets/labels.png)

**Install:** once released, from the NBT Manager phone app's Apps tab. A
developer build signed with your own key: [docs/car-test.zh.md](docs/car-test.zh.md) (Chinese).

Not affiliated with or endorsed by BMW AG. BMW, iDrive and NBT are trademarks
of BMW AG.

## How it works

The cluster draws its own middle display. The head unit only tells it what to
draw, over MOST, on the terminal the car's navigation uses for its turn arrows
(FBlock 0x82 instance 00, "HUDTerminal"). NBT Manager's MOST bridge lets a
package send there (`--bridge-most` in `release/package.args`).

- `src/hudterm.*`: the terminal's calls (visibility, text, polygons, sizes).
- `src/dial.*`: the dial (the default style), after the 221x158 artwork: the ring and 32 ticks as one line
  of 97 points, 北 东 南 西 and the name in the middle as filled polygons (`src/glyphs.inc`, from Noto Sans CJK SC by
  `tools/make_glyphs.py`), the pointer; at most 16 polygons a picture.
- `src/rose.*`: the needle style, and the shared angle helpers.
- `src/cluster.*`: the engine. It asks the picture buffers' sizes to find the
  layout, draws into the hidden buffer and swaps, keeps at most six calls
  unanswered, and stays silent for 12 s after another client (the car's
  navigation) draws.
- `src/most_port.*`: NBT Manager's MOST channel (`NBT_MOST_FD`); the heading
  comes from MOST CD/01 function 0x203.
- `src/main.cpp`: the background service draws; the screen shows its report.
- `release/icon.svg`: the app's icon (`release/icon.png`, 256x256).

| Layout | Panel | Texts (name, degrees, short) | Picture buffers | Chosen when |
| --- | --- | --- | --- | --- |
| `classic` | 1 | 2, 3, 4 | 5, 6 | handle 5 or 6 reports a size (176x126 cluster field, 126x77 windscreen field) |
| `plane` | 0x17 | 0x1A, 0x1B, 0x1C | 0x1F, 0x20 | handle 0x1F reports 221x158 |

The cluster's bitmap call is not used: on the layouts known so far bitmaps are
accepted and not shown in the picture fields, polygons are. The dial redraws
the author's 221x158 artwork with polygons (`docs/assets/dial-vs-artwork.png`: the artwork above,
the dial below).
On a 6WB, lines (the ring) are always the cluster's grey; filled shapes take the colour index.

## Languages

The screen's texts are in `text/` (English and Chinese; French, German,
Italian, Spanish and Japanese are English for now). `make text` regenerates
`src/text.*` and the Chinese characters' fonts in `src/fonts`; `make test`
fails while they are stale. The dial's characters are polygons from
`tools/make_glyphs.py` (`make glyphs`).

## Settings

| Setting | Values | |
| --- | --- | --- |
| Compass in the cluster | on, off | off takes it off the cluster |
| Cluster layout | auto, classic, plane | when auto finds nothing |
| Labels | auto, zh, en | the dial's 北 东 南 西 or N E S W; auto follows NBT Manager's language |
| Colour index | 4, 11, 7, 5, 3 | the cluster's palette: on a 6WB 4 is white by day and orange at night, 11 orange and dark orange |
| Compass style | dial, needle | dial: the artwork's look; needle: the look of 0.2.0 |
| Ring letters colour | 4, 11, 3, 7 | the ring's 东 南 西; 北 and the rest take Colour index |
| Picture size | large, small | large fills the 221x158 field; small when its edges are cut off |
| Ring line width | 4, 2, 3, 6, 8, off | the ring and its ticks as one line; off draws single ticks |
| Demo: turn by itself | off, on | a full turn in 36 s, to see it move while parked |
| Scan handles at start | on, off | asks the size of handles 01-40 once (read only), for the log |
| Debug log | off, on | every message on the terminal |

## Credits

The terminal's protocol and the clusters' layouts were worked out and published
by [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) (nanaisu),
[nbtevo-carplay-advanced](https://github.com/st1ng/nbtevo-carplay-advanced)
(st1ng and contributors), [nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto)
(JayJay3071) and [ahead-hud](https://github.com/boringmods/ahead-hud). This
application uses the facts they documented; its code is its own.

## Build

Coding agents: [AGENTS.md](AGENTS.md).

Needs the NBT App SDK next to this repository (`../sdk`, or `NBT_SDK_DIR`),
gcc, Python 3, and the X11, EGL and GLESv2 development files; Xvfb for the
tests.

```sh
make -j"$(nproc)" host test test-asan check-static-init   # host binary and tests
./build/nbt-compass-host                                    # on the desktop (X11); Escape closes it
```

The tests start the desktop build as NBT Manager does: a health check without
a window, then a launch under Xvfb. The package test needs NBT Manager's
checkout (`../manager`, or `NBT_MGR_DIR`) with `nbt-verify` built
(`make -C ../manager host`); it is skipped without.

Head unit, with the NBT toolchain (`make -C ../sdk toolchain` once):

```sh
make -j"$(nproc)" native native-check                 # build/nbt-compass-native
make APP_KEY=/path/to/apps-signing-key.pem package    # build/compass-<version>.nbt
```

`release/package.args` describes the package: the id, the capabilities and
the settings. `release/sdk.ref` is the SDK commit CI and releases build
against. `make notice` writes `legal/NOTICE.txt`; `make test` fails when it
lags.

## Your own key

Without NBTFoundry's apps key, sign with a key of your own and add it to your
car once (an NBT Manager with developer keys):

```sh
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out ~/.nbt/compass-key.pem  # keep it private
openssl pkey -in ~/.nbt/compass-key.pem -pubout -out release/developer-public.pem
make APP_KEY=~/.nbt/compass-key.pem package
```

- **On the car:** copy `release/developer-public.pem` to the phone; in the
  NBT Manager app, Car › Manage › Developer keys › Pick a key file, then
  confirm the same fingerprint on the car. Packages signed with that key then
  install from the phone.
- **Releases from CI:** the private key, base64, as `APPS_SIGNING_KEY` in the
  `release` environment, and `public-key: release/developer-public.pem` under
  `with:` in `.github/workflows/release.yml`.

## The form

A native program (`FORM := native`): it reads the MOST bridge's socket, which
a module or guest cannot. `release/sdk.ref` pins the SDK; the manager's
checkout is only needed for packaging and its `nbt-verify` for the package test.

## Releases

`.github/workflows/ci.yml` runs the host tests, the same under ASan/UBSan and
the head-unit builds on every push and pull request. A `vX.Y.Z` tag runs
`.github/workflows/release.yml`: NBT Manager's application release workflow
builds the payload, signs it with the apps key after a maintainer approves
the run (the `release` environment, secret `APPS_SIGNING_KEY`) and publishes
`compass-X.Y.Z.nbt`, sequence `X*1000000 + Y*1000 + Z`. Before the tag, write
`release/notes/X.Y.Z.md`: what the release changes for a car owner (headings
`### New`, `### Improved`, `### Fixed`, `### Changed`, `### Good to know`). The
build fails without it, and it tops the release's page.

## License

Copyright (c) 2026 beyondblog. Original code, tests, build scripts,
documentation and the icon are licensed under **MPL-2.0**; see [LICENSE](LICENSE).
The build files and tests start from the [NBTFoundry application template](https://github.com/NBTFoundry/template)
(MPL-2.0).

The screen's Chinese and Japanese fonts (`src/fonts`) and the dial's character
outlines (`src/glyphs.inc`) come from Noto Sans CJK, licensed under the SIL Open
Font License 1.1. `legal/NOTICE.txt` carries every notice the package needs
(the NBT App SDK's, LVGL's, the fonts', picolibc's).

Not affiliated with or endorsed by BMW AG or NBTFoundry. BMW, iDrive and NBT
are trademarks of BMW AG.
