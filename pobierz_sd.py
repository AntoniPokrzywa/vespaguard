#!/usr/bin/env python3
"""Pobiera przez USB wszystkie pliki z karty SD wezla przy ulu (CSV + nagrania WAV) na pulpit.

Uruchomienie (zamknij wczesniej monitor.py, bo uzywa tego samego portu):
  python pobierz_sd.py   (wymaga: pip install pyserial; MAC plytki w plytki.json)
Pliki laduja w ~/Desktop/vespaguard_sd/ (juz pobrane nagrania sa pomijane, CSV zawsze odswiezany).
"""
import os
import re
import sys
import time

import serial
import serial.tools.list_ports

from plytki import macs

UL_MAC = macs()["UL"]
OUT = os.path.expanduser("~/Desktop/vespaguard_sd")


def port():
    for p in serial.tools.list_ports.comports():
        if (p.serial_number or "").upper() == UL_MAC:
            return p.device
    sys.exit("Nie widze plytki przy ulu na USB.")


def until(s, marker, timeout):
    b, t = b"", time.time()
    while marker not in b and time.time() - t < timeout:
        b += s.read(65536)
    return b


def main():
    os.makedirs(OUT, exist_ok=True)
    s = serial.Serial(port(), 115200, timeout=0.2)
    time.sleep(0.3)
    s.read(1 << 20)
    s.write(b"lista\n")
    files = re.findall(rb"PLIK (\S+) (\d+)", until(s, b"KONIEC_LISTY", 15))
    if not files:
        sys.exit("Brak plikow (albo karta nie dziala).")
    for path, size in files:
        path, size = path.decode(), int(size)
        local = os.path.join(OUT, path.strip("/").replace("/", "_"))
        if path.endswith(".wav") and os.path.exists(local) and os.path.getsize(local) == size:
            print(f"  pomijam (juz jest): {path}")
            continue
        s.read(1 << 20)
        s.write(f"pobierz {path}\n".encode())
        b = until(s, b"KONIEC_PLIKU", 120)
        m = re.search(rb"POCZATEK_PLIKU (\d+)\r?\n", b)
        if not m:
            print(f"  BLAD: {path}")
            continue
        data = b[m.end():m.end() + int(m.group(1))]
        with open(local, "wb") as f:
            f.write(data)
        print(f"  {path} -> {local} ({len(data)} B{'' if len(data) == size else ', NIEKOMPLETNY'})")
    print("Gotowe:", OUT)


if __name__ == "__main__":
    main()
