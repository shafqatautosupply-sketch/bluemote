# Bluemote

Turn a jailbroken iPhone into a **Bluetooth trackpad, keyboard and TV remote**. The iPhone pairs with a TV, tablet or
computer as a Bluetooth Low Energy keyboard and mouse, so no companion app is needed on the other side.

* **Trackpad**: move, tap, right-click, two-finger scroll in any direction, tap-and-drag, plus an optional **scroll tab**
  along the left edge for one-finger scrolling.
* **Media remote**: D-pad with a real **OK / Select** key (tap = click, hold = long press), volume and channel rockers,
  Back / Home / Menu, transport keys, Mute, and a *Reels / Shorts* mode.
* **Keyboard**: the iOS keyboard plus Esc, Tab, arrows, F-keys, one-shot Ctrl / Shift / Alt / Win, and **Paste** (types
  your clipboard on the TV).
* **Pairing without a passcode** (BLE "Just Works").
* **Built-in BTstack 1.8.3**: the stack and daemon are compiled from source inside this project.
* **Python**: `python/bluemote.py` drives the daemon through `/usr/lib/libbluemote.dylib` (close the app first).

> **Status:** hobby project. It targets one specific old device (see below). Read [Compatibility](#compatibility)
> before you spend time on it.

## Two versions: BLE or classic

Both share the app UI and controls. Pick by what your devices support.

| | BLE | Classic |
| --- | --- | --- |
| Build | `make package install` | `make package install VARIANT=classic` |
| Package | `com.bluemote.app` 8.0.1 | `com.bluemote.classic` 8.0.0 |
| Name to choose on the TV | Bluemote BLE | Bluemote Classic |
| Needs | Bluetooth LE on phone and TV | classic Bluetooth keyboard / mouse support on the TV |
| PIN / passkey, device names, connecting from the phone | no | yes |

Only one can be installed: installing one removes the other, and you pair again. **Before switching builds run
`make clean && rm -rf .theos`.**

The sections below describe the BLE version unless they say otherwise. The classic 8.0.0 build has not yet been tested
on a device. Devices without BLE (such as iPad 1, iPad 2, iPod touch 4) need the classic one.

## Compatibility

**Phone (the app runs on):** a **jailbroken iPhone 4s on iOS 6.x**. This is what the project is built for: the Makefile
targets the iOS 6.1 SDK, `armv7`, minimum iOS 6.0, and the Bluetooth code drives the 4s's Broadcom chip directly.

* Other 32-bit iPhones (4, 3GS) *might* work in theory; nothing here is verified for them.
* iOS 7 and later, and 64-bit iPhones, are **not supported**: the app replaces iOS's Bluetooth daemon, and the iOS port
  of BTstack it builds on does not carry over.
* A jailbreak is required: the daemon runs as root and takes the Bluetooth chip away from iOS while the app is open.

**iPad:** the app is universal. The BLE daemon needs Bluetooth 4.0 (iPad 3, iPad 4, iPad mini 1) on iOS 6.
It has not been tested on any iPad. The iPad 2 has no BLE hardware.

**Other phones / iOS versions:** the app shows an *Untested device* warning once per model + iOS version and only starts
Bluetooth if you tap **Continue**. Nothing is blocked; it just tells you it has not been tested.

**Host (the TV or computer you control):** it must support **Bluetooth Low Energy** keyboards and mice (HID over GATT).
Classic-only devices do not work; the last classic release is 7.6.0 in the git history.
Version 8.0 has been tried on one TV. Other hosts are untested.

## Install

Build on the phone with [Theos](https://theos.dev/) and the **iOS 6.1 SDK**.

```sh
git clone https://github.com/shafqatautosupply-sketch/bluemote
cd bluemote
sudo chown -R mobile:mobile .      # build as the mobile user
make package install                  # BLE version
# or, for classic Bluetooth:
make package install VARIANT=classic  # both load the launchd job; no respring needed
```

Then **turn the iOS Bluetooth switch OFF** and open *Bluemote*. If the status line stays at *"Starting Bluetooth service..."*:

```sh
cat /var/log/Bluemote.log
launchctl list | grep bluemote
```

The package installs the app, `/usr/bin/BluemoteDaemon` and a launchd job (`/Library/LaunchDaemons/com.bluemote.BTdaemon.plist`).
Only one program can drive the Bluetooth chip at a time: stop any other BTstack daemon.

## Pair with a TV

1. In Bluemote open **Settings > Pairing & Devices > Pair new device** (2 minutes).
2. On the TV open Bluetooth settings, add a device and choose **Bluemote BLE**.
3. Later the TV reconnects to the phone while the app is running.

Details: [docs/PAIRING.md](docs/PAIRING.md).

## Using it

| Where | What |
| --- | --- |
| Trackpad | drag = move, tap = click, two-finger tap = right click / Back, two-finger drag = scroll, tap then drag = drag & drop, drag along the left-edge **scroll tab** = scroll |
| Media, D-pad | tap an arrow (hold to repeat), centre = **OK** (hold = long press), roll your thumb across the ring to change direction |
| Media, gesture pad | swipe = arrows, tap = OK, hold = Back, two-finger tap = play / pause, two-finger drag up / down = volume, two-finger swipe left / right = previous / next, two-finger hold = Home, three-finger tap = mute |
| Keyboard | iOS keyboard, extra keys (arrows, Esc, Tab, Insert, Delete, PgUp / PgDn, Home / End, PrintScrn, F1 to F12), **Paste** types the clipboard (line breaks are sent as Shift+Enter) |

**Settings > Media remote:** media pad (D-pad or trackpad), **OK button** (*Select* = a real remote's OK, picks the highlighted
Gboard suggestion; *Enter* = keyboard Enter, fallback), Reels method and direction. Natural scrolling, the **Scroll tab** switch and **Pointer speed** are under *Trackpad*. **Acceleration** is on by default; turn it off for constant pointer speed.

## Project layout

```
Makefile                 both versions (VARIANT=ble, the default, or classic)
layout-ble/              BLE package: DEBIAN/control, install scripts, launchd job
layout-classic/          the same for classic
*.m, *.h, Resources/     the app (shared)
bluemote_core.*          public API, forwarded to the daemon (shared)
ble/daemon.c             BLE HID daemon
ble/port/                chip power-on and UART transport (shared)
ble/bt/                  BTstack 1.8.3 (core is shared)
classic/daemon.c         classic HID daemon
classic/bt/classic/      BTstack 1.8.3 classic files
python/bluemote.py       ctypes wrapper (same socket for both)
tools/, docs/
```

The app talks to the daemon over `/tmp/BluemoteBLE` with one-line text commands (`KEY`, `M`, `CLICK`, `MEDIA`, `PAIR`, ...).

## Tools

```sh
python3 tools/export_icon.py Resources   # regenerate the icon PNGs from tools/icon_source.jpg (needs pillow)
python3 tools/preview_slab.py out.png  # render the aluminium slab off-device
```

## Troubleshooting

* **Cannot start Bluetooth**: turn the iOS Bluetooth switch off.
* **Log**: `/var/log/Bluemote.log`
* **TV does not reconnect**: remove Bluemote BLE on the TV, use *Forget saved devices*, pair again.
* **Daemon cannot be killed**: hold Power + Home for 10 s to force a restart.

## Known limits

BLE version:

* No passcode pairing; the PIN / passkey switch in the app has no effect.
* Saved devices show addresses, not names.
* With no saved device, any nearby device can pair without pairing mode.
* Outside pairing mode an unknown device is refused pairing but not disconnected.
* Under very heavy input a key release can be dropped.
* Non-English characters are skipped when typing.

Classic version:

* Link keys from 7.6.0 are not imported; pair again.
* A half-open incoming connection is not timed out.
* Non-English characters are skipped when typing.

## Credits and licence

* **Author:** Daniyal ([shafqatautosupply-sketch/bluemote](https://github.com/shafqatautosupply-sketch/bluemote)). The app's *Settings > About* shows the same.
* **Bluetooth stack:** [BTstack](https://github.com/bluekitchen/btstack) 1.8.3 by BlueKitchen GmbH, partly in `ble/bt/`, with
  iOS port files from 1.2 in `ble/port/`.
* **Bluemote's own code** is MIT licensed, see [LICENSE](LICENSE).
* **BTstack code is not MIT.** Its licence allows personal, non-commercial use only; commercial use needs a licence from
  BlueKitchen. See [ble/LICENSE](ble/LICENSE) and the source file headers.

