# Pairing (8.0, Bluetooth LE)

Pairing is BLE "Just Works": no code is shown. It has no man-in-the-middle protection.

1. Settings > Pairing & Devices > **Pair new device** (2 minutes).
2. On the TV: Bluetooth > add device > **Bluemote BLE**.
3. Keys are stored by the daemon in `/var/mobile/Library/blekbd/bonds.tlv`.

The phone advertises and the TV connects. Choosing a saved device makes the phone accept that one.

Outside pairing mode new pairings are refused once a device is saved. With none saved, any device can pair.
