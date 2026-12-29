"""A pretend Minimoog Voyager, for testing the editor without the synth (Windows only).

It creates a virtual MIDI port called "Voyager Simulator" and answers as Moog's documents say a
Voyager does. It shares no code with the editor, so a mistake in one does not hide in the other. It
CANNOT show that the documents match a real Voyager. The bank dump layout, bank select and the reversed
switches follow what a real one did on 2026-12-29; the missing acknowledgement of writes is an assumption.

Needs the teVirtualMIDI driver (installed with loopMIDI) and Python 3, no packages.
Start:   python tools/voyager_sim.py            (Ctrl+C or the command "quit" stops it)
Control: send one command per line to 127.0.0.1, port 47800. Each is answered with one line of JSON.
  state               what it has received, its current bank, panel and faults
  name BANK PRESET    a stored preset's name (banks 0-6, presets 0-127)
  cc NUMBER VALUE     send a control change, as when a knob is turned
  program NUMBER      change preset on the "synth": sends a program change
  sendpanel           send the panel, as SEND PANEL SOUND does
  fault NAME          silent: answer nothing. corrupt: store writes wrongly. slow: answer after 1
                      second. wrongid: use SysEx device ID 6. none: normal
  quit
"""
import ctypes
import json
import socket
import threading
import time
from ctypes import wintypes

PORT_NAME = "Voyager Simulator"
CONTROL_PORT = 47800
BYTES_PER_SECOND = 3125  # 5-pin MIDI
SOUND, NAME_AT, NAME_LENGTH = 125, 84, 24


def pack(data, size):
    """8-bit bytes to 7-bit MIDI bytes, as one stream of bits, lowest bit first."""
    n = int.from_bytes(data, "little")
    return bytes((n >> (7 * i)) & 0x7F for i in range(size))


def unpack(midi, size):
    n = 0
    for i, b in enumerate(midi):
        n |= (b & 0x7F) << (7 * i)
    return (n & ((1 << (8 * size)) - 1)).to_bytes(size, "little")


def name_of(sound):
    return bytes(sound[NAME_AT:NAME_AT + NAME_LENGTH]).decode("ascii", "replace").rstrip()


def make_sound(name, number):
    s = bytearray(SOUND)
    s[NAME_AT:NAME_AT + NAME_LENGTH] = name.ljust(NAME_LENGTH).encode()
    s[10] = number % 32                                 # sound category
    s[48:50] = (number * 500).to_bytes(2, "little")     # filter cutoff
    # Switches and selectors, which the Voyager stores the other way round: oscillator 1 on, the rest off, 8 foot.
    s[76:82] = bytes((0xFF, 0x4B, 0xB7, 0xFD, 0x7D, 0x03))
    return s


class Voyager:
    def __init__(self):
        self.lock = threading.RLock()
        self.banks = [[make_sound(f"Sim {chr(65 + b)}{p + 1:03d}", p) for p in range(128)] for b in range(7)]
        self.bank = self.next_bank = self.program = 0
        self.panel = bytearray(self.banks[0][0])
        self.device = 0
        self.fault = "none"
        self.received = {}
        self.cc = {}
        self.bad = []       # messages a Voyager would not understand
        self.dll = ctypes.WinDLL("teVirtualMIDI64.dll", use_last_error=True)
        self.dll.virtualMIDICreatePortEx2.restype = ctypes.c_void_p
        self.dll.virtualMIDICreatePortEx2.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p,
                                                      wintypes.DWORD, wintypes.DWORD]
        self.dll.virtualMIDIGetData.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(wintypes.DWORD)]
        self.dll.virtualMIDISendData.argtypes = [ctypes.c_void_p, ctypes.c_char_p, wintypes.DWORD]
        self.dll.virtualMIDIClosePort.argtypes = [ctypes.c_void_p]
        self.dll.virtualMIDIShutdown.argtypes = [ctypes.c_void_p]
        self.port = self.dll.virtualMIDICreatePortEx2(PORT_NAME, None, None, 65535, 1)  # 1: whole messages in
        if not self.port:
            raise SystemExit(f"Could not create the MIDI port \"{PORT_NAME}\" (error {ctypes.get_last_error()}). "
                             "Is the simulator already running, and is loopMIDI installed?")

    # ---- Out ----
    def send(self, data):
        # In pieces at the speed of a MIDI cable, so long dumps take as long as they would.
        for i in range(0, len(data), 256):
            piece = bytes(data[i:i + 256])
            time.sleep(len(piece) / BYTES_PER_SECOND)
            if not self.dll.virtualMIDISendData(self.port, piece, len(piece)):
                print("send failed, error", ctypes.get_last_error(), flush=True)

    def sysex(self, command, body):
        self.send(bytes([0xF0, 0x04, 0x01, self.device, command]) + bytes(body) + b"\xF7")

    def send_panel(self):
        self.sysex(0x02, pack(self.panel, 143))

    def send_bank(self):
        # As a real Voyager sends it: 24 bits, then 1,024 bits a preset, the last 3 bytes extra.
        bits, at = 0, 24
        for s in self.banks[self.bank]:
            record = bytes(s) + b"\x11\x22\x33"
            bits |= int.from_bytes(record, "little") << at
            at += 1024
        self.sysex(0x01, bytes((bits >> (7 * i)) & 0x7F for i in range(18728)))

    # ---- In ----
    def handle(self, m):
        kind = "sysex %02X" % m[4] if m[0] == 0xF0 and len(m) > 5 else "%02X" % (m[0] & 0xF0)
        self.received[kind] = self.received.get(kind, 0) + 1
        if m[0] & 0xF0 == 0xB0 and len(m) == 3:
            self.cc[m[1]] = m[2]
            if m[1] == 32 and 0 in self.cc and m[2] < 7:
                self.next_bank = m[2]  # needs CC 0 too, and takes effect at the program change
            elif m[1] in (19, 51):  # filter cutoff, 14 bits
                v = self.cc.get(19, 0) << 7 | self.cc.get(51, 0)
                self.panel[48:50] = ((v << 2) | (v >> 12)).to_bytes(2, "little")
        elif m[0] & 0xF0 == 0xC0 and len(m) == 2:
            self.program = m[1]
            self.bank = self.next_bank
            self.cc.pop(0, None)
            self.panel = bytearray(self.banks[self.bank][self.program])
        elif m[0] == 0xF0:
            self.handle_sysex(m)
        else:
            self.bad.append(m.hex(" "))

    def handle_sysex(self, m):
        if m[1:3] != b"\x04\x01" or m[-1] != 0xF7:
            self.bad.append(m[:16].hex(" "))
            return
        if m[3] != self.device or self.fault == "silent":
            return
        if self.fault == "slow":
            time.sleep(1)
        command, body = m[4], m[5:-1]
        if command == 0x05 and not body:
            self.send_panel()
        elif command == 0x04 and not body:
            self.send_bank()
        elif command == 0x06 and len(body) == 1:
            self.sysex(0x03, bytes(body) + pack(self.banks[self.bank][body[0]], 143))
        elif command == 0x02 and len(body) == 143:
            self.panel = bytearray(unpack(body, SOUND))
        elif command == 0x03 and len(body) == 144:
            s = bytearray(unpack(body[1:], SOUND))
            # Fields that only the panel dump format has are not stored in a preset.
            s[10] &= 0x1F
            s[14] = s[15] = 0
            s[83] &= 0xF0
            if self.fault == "corrupt":
                s[48] ^= 0xFF
                s[49] ^= 0xFF
            self.banks[self.bank][body[0]] = s
        else:
            self.bad.append("%d bytes: %s" % (len(m), m[:16].hex(" ")))

    def run(self):
        buffer = ctypes.create_string_buffer(65535)
        while True:
            size = wintypes.DWORD(len(buffer))
            if not self.dll.virtualMIDIGetData(self.port, buffer, ctypes.byref(size)):
                return
            message = buffer.raw[:size.value]
            if message:
                with self.lock:
                    self.handle(message)

    # ---- Control ----
    def command(self, words):
        what = words[0]
        if what == "state":
            return {"received": self.received, "bank": self.bank, "program": self.program, "fault": self.fault,
                    "panel": name_of(self.panel), "cutoff": int.from_bytes(self.panel[48:50], "little"),
                    "cc": self.cc, "bad": self.bad}
        if what == "name":
            return {"name": name_of(self.banks[int(words[1])][int(words[2])])}
        if what == "cc":
            self.send(bytes([0xB0, int(words[1]), int(words[2])]))
        elif what == "program":
            self.program = int(words[1])
            self.panel = bytearray(self.banks[self.bank][self.program])
            self.send(bytes([0xC0, self.program]))
        elif what == "sendpanel":
            self.send_panel()
        elif what == "fault" and words[1] in ("none", "silent", "corrupt", "slow", "wrongid"):
            self.fault = words[1]
            self.device = 5 if self.fault == "wrongid" else 0
        elif what != "quit":
            return {"error": "unknown command: " + " ".join(words)}
        return {"ok": True}


def main():
    synth = Voyager()
    reader = threading.Thread(target=synth.run, daemon=True)
    reader.start()
    server = socket.create_server(("127.0.0.1", CONTROL_PORT))
    print(f"\"{PORT_NAME}\" is ready. Control it on 127.0.0.1 port {CONTROL_PORT}.", flush=True)
    server.settimeout(1)
    quitting = False
    try:
        while not quitting:
            try:
                client, _ = server.accept()
            except TimeoutError:
                continue
            with client, client.makefile("rw", encoding="utf-8", newline="\n") as f:
                for line in f:
                    words = line.split()
                    if not words:
                        continue
                    try:
                        with synth.lock:
                            answer = synth.command(words)
                    except (ValueError, IndexError) as e:
                        answer = {"error": str(e)}
                    f.write(json.dumps(answer) + "\n")
                    f.flush()
                    if words[0] == "quit":
                        quitting = True
                        break
    except KeyboardInterrupt:
        pass
    synth.dll.virtualMIDIShutdown(synth.port)  # ends the wait for a message
    reader.join(5)
    if not reader.is_alive():
        synth.dll.virtualMIDIClosePort(synth.port)


if __name__ == "__main__":
    main()
