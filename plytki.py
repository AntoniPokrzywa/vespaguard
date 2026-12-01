"""Adresy MAC płytek (numer seryjny portu USB) – trzymane lokalnie w plytki.json (nie w repo).

plytki.json (obok tego pliku), np.:
  {"UL": "AA:BB:CC:DD:EE:01", "DOM": "AA:BB:CC:DD:EE:02"}
MAC płytki zobaczysz w: python -m serial.tools.list_ports -v  (pole SER=...).
"""
import json
import os
import sys

PLIK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plytki.json")


def macs():
    try:
        with open(PLIK) as f:
            d = json.load(f)
        return {k: v.upper() for k, v in d.items()}
    except FileNotFoundError:
        sys.exit(f"Brak {PLIK}. Skopiuj plytki.example.json jako plytki.json i wpisz MAC swoich plytek.")
