# Pairing (8.0, Bluetooth LE)

Pairing is BLE "Just Works": no code is shown. It has no man-in-the-middle protection.

1. Settings > Pairing & Devices > **Pair new device** (2 minutes).
2. On the TV: Bluetooth > add device > **Bluemote BLE**.
3. Keys are stored by the daemon in `/var/mobile/Library/blekbd/bonds.tlv`.

The phone advertises and the TV connects. Choosing a saved device makes the phone accept that one.

Outside pairing mode new pairings are refused once a device is saved. With none saved, any device can pair.

# Pairing (classic version)

1. Turn the iOS Bluetooth switch off and open Bluemote.
2. Settings > Pairing & Devices > **Pair new device** (2 minutes).
3. On the TV: Bluetooth > add device > **Bluemote Classic**.
4. If the TV asks for a PIN, or shows a passkey, enter it in the box on the phone. For passkey pairing, first switch on
   "Type the TV's passkey" in the Pair tab.

Saved devices are kept in `/var/mobile/Library/BluemoteClassic/`. The app reconnects to the last one while it is open.
Outside pairing mode unknown devices are refused.
