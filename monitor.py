#!/usr/bin/env python3
"""Podgląd obu płytek naraz: UL (nadajnik przy ulu) i DOM (odbiornik -> Telegram).

Uruchomienie:  python3 monitor.py            (wymaga: pip install pyserial)
Komendy z klawiatury (Enter):
  (sam Enter)  – ALARM z ula, tak jak przycisk na płytce
  ul alarm     – ręczny alarm z ula (plan B, gdy klaśnięcie nie łapie)
  ul prog 15   – zmiana progu czułości mikrofonu
  dom sim alarm – udawany alarm w odbiorniku (test samego Telegrama)
Ctrl+C kończy.
"""
import sys
import threading
import time

import serial
import serial.tools.list_ports

# Rozpoznanie płytek po adresie MAC (numer seryjny portu USB).
from plytki import macs

BOARDS = {"UL ": macs()["UL"], "DOM": macs()["DOM"]}
COLORS = {"UL ": "\033[36m", "DOM": "\033[33m"}
HIGHLIGHT = ("[KLASNIECIE]", "-> ALARM", "WYKRYTO", "[Backend]","SZERSZEN ","[ODEBRANO]", "WYSLANO", "ACK seq", "[SD]")


def find_ports():
    found = {}
    for p in serial.tools.list_ports.comports():
        sn = (p.serial_number or "").upper()
        for name, mac in BOARDS.items():
            if sn == mac or (p.hwid and mac in p.hwid.upper()):
                found[name] = p.device
    return found


def reader(name, conns, t0):
    buf = b""
    while True:
        ser = conns[name]
        try:
            buf += ser.read(512)
        except (serial.SerialException, OSError):
            # Po resecie płytki port USB znika na chwilę – łączymy się ponownie.
            print(f"[{name}] port rozlaczony, czekam na plytke...", flush=True)
            ser.close()
            while True:
                time.sleep(1)
                dev = find_ports().get(name)
                if dev:
                    try:
                        conns[name] = serial.Serial(dev, 115200, timeout=0.1)
                        print(f"[{name}] polaczono ponownie: {dev}", flush=True)
                        break
                    except serial.SerialException:
                        pass
            buf = b""
            continue
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.decode(errors="replace").rstrip()
            bold = "\033[1m" if any(h in text for h in HIGHLIGHT) else ""
            print(f"{time.time() - t0:7.1f} {COLORS[name]}{bold}[{name}] {text}\033[0m", flush=True)


def main():
    ports = find_ports()
    if len(ports) < 2:
        print("Nie znalazlem obu plytek. Znalezione:", ports)
        print("Porty:", [p.device for p in serial.tools.list_ports.comports()])
        sys.exit(1)
    t0 = time.time()
    conns = {}
    for name, dev in ports.items():
        conns[name] = serial.Serial(dev, 115200, timeout=0.1)
        print(f"[{name}] {dev}")
        threading.Thread(target=reader, args=(name, conns, t0), daemon=True).start()
    try:
        for line in sys.stdin:
            if not line.strip():
                print(">>> ALARM (Enter)", flush=True)
                conns["UL "].write(b"alarm\n")
                continue
            target, _, cmd = line.strip().partition(" ")
            key = {"ul": "UL ", "dom": "DOM"}.get(target.lower())
            if key and cmd:
                conns[key].write((cmd + "\n").encode())
            else:
                print("Uzycie: ul <komenda> | dom <komenda>")
        while True:  # wejście zamknięte (np. przekierowane z pliku) – dalej tylko podgląd
            time.sleep(1)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
