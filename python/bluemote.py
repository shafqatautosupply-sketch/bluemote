#!/usr/bin/env python3
"""Drive the Bluemote Bluetooth stack from Python through /usr/lib/libbluemote.dylib.

Close the Bluemote app first and keep the iOS Bluetooth switch OFF.
"""
import ctypes as C
import os
import time

DATA_DIR = "/var/mobile/Library/Application Support/Bluemote"


class Bluemote:
    def __init__(self, data_dir=DATA_DIR, lib="/usr/lib/libbluemote.dylib"):
        self.lib = L = C.CDLL(lib)
        L.bluemote_set_data_dir.argtypes = [C.c_char_p]
        L.bluemote_set_data_dir.restype = None
        L.bluemote_send.argtypes = [C.c_char_p]
        L.bluemote_send.restype = None
        L.bluemote_start.restype = C.c_int
        L.bluemote_status.restype = C.c_char_p
        L.bluemote_saved_addr.argtypes = [C.c_int]
        L.bluemote_saved_addr.restype = C.c_char_p
        os.makedirs(data_dir, exist_ok=True)
        L.bluemote_set_data_dir(os.fsencode(data_dir))
        if L.bluemote_start() != 0:
            raise RuntimeError("bluemote_start failed")

    def send(self, line):
        # the C side takes at most 240 bytes per command
        self.lib.bluemote_send(line.encode("ascii", "replace"))

    @property
    def status(self):
        return self.lib.bluemote_status().decode("utf-8", "replace")

    @property
    def connected(self):
        return bool(self.lib.bluemote_is_connected())

    def saved(self):
        return [self.lib.bluemote_saved_addr(i).decode()
                for i in range(self.lib.bluemote_saved_count())]

    def wait(self, timeout=60):
        end, last = time.time() + timeout, None
        while time.time() < end:
            if self.status != last:
                last = self.status
                print(last)
            if self.connected:
                return True
            time.sleep(0.2)
        return False

    def type(self, text):
        for i in range(0, len(text), 32):
            self.send("TYPE " + text[i:i + 32])
            time.sleep(1.0)

    def move(self, dx, dy):
        self.send("M %d %d" % (dx, dy))

    def click(self, button=1):
        self.send("CLICK %d" % button)

    def media(self, name):
        self.send("MEDIA " + name)

    def close(self):
        if self.connected:
            self.send("DISCONNECT")
            time.sleep(1)


if __name__ == "__main__":
    bm = Bluemote()
    time.sleep(3)
    bm.send("RECONNECT" if bm.saved() else "PAIR")
    if not bm.wait(120):
        raise SystemExit("not connected: " + bm.status)
    print("commands: PAIR, MEDIA volup, TYPE hello, M 50 0, CLICK 1, KEY 0x28, quit")
    try:
        while True:
            line = input("> ")
            if line == "quit":
                break
            bm.send(line)
    except (EOFError, KeyboardInterrupt):
        pass
    finally:
        bm.close()
