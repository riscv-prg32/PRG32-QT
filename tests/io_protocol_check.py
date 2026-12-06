#!/usr/bin/env python3
"""Check a running PRG32-QT device server against the firmware's prg32-io-1.0 rules.

Start the desktop app first (it listens on 127.0.0.1:8081), then:

    python3 tests/io_protocol_check.py tests/fixtures/Asteroids.prg32

Every expectation below is the reply of components/prg32/prg32_usb_protocol.c in PRG32 SDK
1fa8474; the TYPE and save cases follow the same file at PRG32 ABI 1.16 (Phase E increment 5 and
save ABI 1.9). The cartridge is stored in slot --slot (cart7 by default) and started once; use a
cartridge without sound when nobody should hear it, and a slot you can overwrite. The save cases
write, export and delete slot 1 of the application "io-check:saves" only.
"""

from __future__ import annotations

import argparse
import json
import socket
import struct
import sys
import time
import zlib

MAGIC = b"PRG32IO\0"
HEADER = struct.Struct("<8sBBHIII")
HELLO, BEGIN, DATA, END, RUN, KEY = 0x01, 0x02, 0x03, 0x04, 0x05, 0x0B
SAVE_LIST, SAVE_EXPORT, SAVE_IMPORT, SAVE_DELETE, TYPE = 0x0C, 0x0D, 0x0E, 0x0F, 0x12
STATUS, SAVE_DATA = 0x80, 0x82
FLAG_FINAL = 0x0001
# The .prg32sav header (PRG32 docs/software/save_abi.md): magic, version, header size, length, CRC,
# flags, slot, schema, sequence, timestamp, reserved, application identity.
SAVE_HEADER = struct.Struct("<8sHHIIIIIII8s64s")
SAVE_APP = "io-check:saves"


def save_container(app: str, slot: int, schema: int, payload: bytes) -> bytes:
    """A container as prg32.save.prg32sav.pack() writes it."""
    header = bytearray(SAVE_HEADER.pack(b"PRG32SAV", 1, SAVE_HEADER.size, len(payload), 0, 0, slot, schema, 0, 0,
                                        bytes(8), app.encode()))
    crc = zlib.crc32(payload, zlib.crc32(bytes(header[20:])))
    struct.pack_into("<I", header, 16, crc)
    return bytes(header) + payload


class Client:
    def __init__(self, host: str, port: int) -> None:
        self.sock = socket.create_connection((host, port), timeout=10)
        self.request = 0
        self.buffer = b""

    def frame(self, kind: int, payload: bytes | dict = b"", flags: int = 0) -> tuple[int, int, bytes]:
        """Send one request and return the reply's type, flags and payload."""
        if isinstance(payload, dict):
            payload = json.dumps(payload).encode()
        self.request += 1
        self.sock.sendall(HEADER.pack(MAGIC, 1, kind, flags, self.request, len(payload), zlib.crc32(payload))
                          + payload)
        while True:
            while len(self.buffer) < HEADER.size:
                self.buffer += self.sock.recv(65536)
            _, _, reply_type, reply_flags, request, size, _ = HEADER.unpack_from(self.buffer)
            while len(self.buffer) < HEADER.size + size:
                self.buffer += self.sock.recv(65536)
            body = self.buffer[HEADER.size : HEADER.size + size]
            self.buffer = self.buffer[HEADER.size + size :]
            if request == self.request:
                return reply_type, reply_flags, body

    def call(self, kind: int, payload: bytes | dict = b"", flags: int = 0) -> dict:
        reply_type, _, body = self.frame(kind, payload, flags)
        if reply_type != STATUS:
            return {"ok": None, "error": f"reply type 0x{reply_type:02x}"}
        return json.loads(body)

    def close(self) -> None:
        self.sock.close()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("cartridge")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8081)
    parser.add_argument("--slot", default="cart7", help="cartridge slot to overwrite (default: cart7)")
    args = parser.parse_args()
    image = open(args.cartridge, "rb").read()
    failures: list[str] = []

    def expect(label: str, reply: dict, ok: bool, text: str | None = None) -> None:
        message = reply.get("error" if not ok else "message", "")
        good = reply.get("ok") is ok and (text is None or message == text)
        print(("PASS " if good else "FAIL ") + label + ": " + json.dumps(reply))
        if not good:
            failures.append(label)

    client = Client(args.host, args.port)
    hello = client.call(HELLO)
    expect("hello", hello, True)
    if hello.get("protocol") != "prg32-io-1.0":
        failures.append("hello protocol")
    for capability in ("keys", "saves", "type"):
        if capability not in hello.get("capabilities", []):
            failures.append(f"hello capability {capability}")
    slot = args.slot
    begin = {"name": "io-check", "slot": slot, "size": len(image), "crc32": zlib.crc32(image), "command": "store"}
    expect("begin without crc32", client.call(BEGIN, {k: v for k, v in begin.items() if k != "crc32"}), False,
           "invalid upload metadata")
    expect("begin without name", client.call(BEGIN, {k: v for k, v in begin.items() if k != "name"}), False,
           "invalid upload metadata")
    expect("begin unknown command", client.call(BEGIN, dict(begin, command="erase")), False, "invalid upload metadata")
    expect("begin slot cart8", client.call(BEGIN, dict(begin, slot="cart8")), False, "invalid upload metadata")
    expect("begin slot cart07", client.call(BEGIN, dict(begin, slot="cart07")), False, "invalid upload metadata")
    expect("data without upload", client.call(DATA, struct.pack("<I", 0) + image[:16]), False, "no upload in progress")
    expect("end without upload", client.call(END), False, "no upload in progress")
    expect("run without slot", client.call(RUN, {}), False, "invalid cartridge slot")

    expect("begin", client.call(BEGIN, begin), True, "upload accepted")
    expect("run during upload", client.call(RUN, {"slot": slot}), False, "upload in progress")
    expect("key during upload", client.call(KEY, {"keys": ["A"]}), False, "upload in progress")
    expect("type during upload", client.call(TYPE, {"text": "a"}), False, "upload in progress")
    expect("save list during upload", client.call(SAVE_LIST), True)
    expect("empty chunk", client.call(DATA, struct.pack("<I", 0)), False, "invalid upload chunk")
    expect("oversized chunk", client.call(DATA, struct.pack("<I", 0) + bytes(4097)), False, "invalid upload chunk")
    offset = 0
    previous = b""
    while offset < len(image):
        chunk = image[offset : offset + 4096]
        reply = client.call(DATA, struct.pack("<I", offset) + chunk)
        if not reply.get("ok"):
            expect(f"chunk at {offset}", reply, True)
            break
        previous = struct.pack("<I", offset) + chunk
        offset += len(chunk)
    expect("resent last chunk", client.call(DATA, previous), True)
    expect("end", client.call(END), True)
    expect(f"run {slot}", client.call(RUN, {"slot": slot}), True, "cartridge selected")
    expect("key", client.call(KEY, {"keys": ["A"], "hold_ms": 50}), True)

    # TYPE: whole or refused (prg32_type_request_apply()). A cartridge that never calls prg32_read_key()
    # leaves the 32-key queue full; the next RUN or upload drops it.
    expect("type invalid json", client.call(TYPE, b"{"), False, "invalid type request")
    expect("type missing text", client.call(TYPE, {"text": ""}), False, "missing text")
    expect("type too long", client.call(TYPE, {"text": "a" * 33}), False, "text too long")
    expect("type carriage return", client.call(TYPE, {"text": "a\r"}), False, "cannot type character 0x0d")
    expect("type non-ascii", client.call(TYPE, {"text": "\u00e9"}), False, "cannot type character 0xc3")
    typed = client.call(TYPE, {"text": "PRG32 ok\n\t\b\u001b\u007f"})
    expect("type", typed, True)
    if typed.get("typed") != 13:
        failures.append("type count")
    pending = int(typed.get("pending", 0))
    if pending < 32:
        expect("type to a full queue", client.call(TYPE, {"text": "x" * (32 - pending)}), True)
    expect("type with a full queue", client.call(TYPE, {"text": "y"}), False, "typed keys not read yet")

    # Save messages (save ABI 1.9): import, export in pieces, refusals, delete.
    payload = bytes(range(256)) * 5
    container = save_container(SAVE_APP, 1, 3, payload)
    expect("save delete before", client.call(SAVE_DELETE, {"app": SAVE_APP, "slot": 1}), True)
    expect("save import short header", client.call(SAVE_IMPORT, struct.pack("<I", 0) + container[:100]), False,
           "first save chunk must hold the 112-byte header")
    damaged = container[:-1] + bytes([container[-1] ^ 1])
    expect("save import damaged", client.call(SAVE_IMPORT, struct.pack("<I", 0) + damaged), False,
           "save CRC mismatch")
    expect("save import no import", client.call(SAVE_IMPORT, struct.pack("<I", 112) + container[112:200]), False,
           "no save import in progress")
    expect("save import first", client.call(SAVE_IMPORT, struct.pack("<I", 0) + container[:600]), True)
    last = struct.pack("<I", 600) + container[600:]
    stored = client.call(SAVE_IMPORT, last)
    expect("save import last", stored, True)
    expect("save import resent", client.call(SAVE_IMPORT, last, flags=0x0002), True)
    sequence = stored.get("stored", {}).get("sequence")
    listed = client.call(SAVE_LIST, {"app": SAVE_APP})
    expect("save list", listed, True)
    if [entry.get("slot") for entry in listed.get("saves", [])] != [1]:
        failures.append("save list entries")
    exported = bytearray()
    while True:
        reply_type, reply_flags, body = client.frame(
            SAVE_EXPORT, {"app": SAVE_APP, "slot": 1, "offset": len(exported), "sequence": sequence})
        if reply_type != SAVE_DATA:
            failures.append(f"save export piece at {len(exported)}")
            break
        exported.extend(body[12:])
        if reply_flags & FLAG_FINAL:
            break
    exported_ok = bytes(exported[20:]) == container[20:32] + struct.pack("<I", sequence) + container[36:] \
        if sequence is not None else False
    print(("PASS " if exported_ok else "FAIL ") + f"save export: {len(exported)} bytes")
    if not exported_ok:
        failures.append("save export bytes")
    expect("save export changed", client.call(SAVE_EXPORT, {"app": SAVE_APP, "slot": 1, "offset": 960,
                                                            "sequence": (sequence or 0) + 1}),
           False, "save changed during export")
    expect("save export bad slot", client.call(SAVE_EXPORT, {"app": SAVE_APP, "slot": 9}), False,
           "invalid save request")
    deleted = client.call(SAVE_DELETE, {"app": SAVE_APP, "slot": 1})
    expect("save delete", deleted, True)
    if deleted.get("deleted") is not True:
        failures.append("save delete result")
    again = client.call(SAVE_DELETE, {"app": SAVE_APP, "slot": 1})
    if again.get("deleted") is not False:
        failures.append("save delete twice")
    expect("save export missing", client.call(SAVE_EXPORT, {"app": SAVE_APP, "slot": 1}), False, "save not found")

    # A host that disconnects mid-upload must not leave the server refusing KEY and RUN.
    expect("begin then disconnect", client.call(BEGIN, begin), True, "upload accepted")
    client.close()
    time.sleep(0.5)
    client = Client(args.host, args.port)
    expect("key after abandoned upload", client.call(KEY, {"action": "release"}), True)
    client.close()

    print("FAILED: " + ", ".join(failures) if failures else "ALL PASSED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
