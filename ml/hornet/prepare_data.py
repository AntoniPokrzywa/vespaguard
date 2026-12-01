# prepare_data.py - pobiera publiczne nagrania szerszenia (projekt DAFA na GitHubie) i przygotowuje
# fragment do treningu. Nagranie nr 1 -> trening, nagranie nr 2 -> test (nie trafia do treningu).
import os, subprocess
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
RAW = os.path.join(ROOT, "data_raw")
DAFA = os.path.join(RAW, "Detecteur-ESP32-Cam-Blob-Detector")
os.makedirs(RAW, exist_ok=True)
if not os.path.isdir(DAFA):
    subprocess.run(["git", "clone", "--depth", "1", "https://github.com/Barrois/Detecteur-ESP32-Cam-Blob-Detector.git", DAFA], check=True)
sr, x = wavfile.read(os.path.join(DAFA, "Son-2019-08-16-09-39_bruit_rue+frelon_1.wav"))
x = x.astype(np.float64)
if x.ndim > 1:
    x = x.mean(1)
x = x[int(6.5 * sr): int(25.0 * sr)]          # fragment z szerszeniem
y = resample_poly(x, 160, 441) if sr == 44100 else x
out = os.path.join(ROOT, "data_real", "szerszen")
os.makedirs(out, exist_ok=True)
wavfile.write(os.path.join(out, "dafa1_6.5-25s.wav"), 16000, np.clip(y, -32768, 32767).astype(np.int16))
for c in ("inne", "pszczola"):
    os.makedirs(os.path.join(ROOT, "data_real", c), exist_ok=True)
print("OK: data_raw/ i data_real/ gotowe")
