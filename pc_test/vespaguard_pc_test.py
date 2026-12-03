# vespaguard_pc_test.py - test detektora szerszenia na komputerze (ten sam model i te same cechy co na ESP32).
#
#   python vespaguard_pc_test.py                 -> nasluch z domyslnego mikrofonu (Ctrl+C konczy)
#   python vespaguard_pc_test.py --list          -> lista mikrofonow
#   python vespaguard_pc_test.py --device 3      -> nasluch z mikrofonu nr 3
#   python vespaguard_pc_test.py nagranie.mp3    -> analiza pliku (wav bez dodatkow, mp3/m4a/... wymaga ffmpeg)
#
# Wymagane: pip install numpy scipy sounddevice
# Plik hornet_weights.npz musi lezec obok skryptu.
import sys, os, argparse, queue, subprocess
import numpy as np

FS = 16000
N, HOP, NFR, KMAX, NF0 = 2048, 1024, 16, 256, 24
DF = FS / N
COMB_FMAX = 1400.0
F0 = 85.0 * (320.0 / 85.0) ** (np.arange(NF0) / (NF0 - 1))
EDGES = 62.5 * 32.0 ** (np.arange(13) / 12)
HANN = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(N) / N)
NAMES = ["inne", "pszczola", "szerszen"]
HORNET_P, HITS_NEEDED, HISTORY = 0.70, 3, 5          # tak samo jak na ESP32

M = np.load(os.path.join(os.path.dirname(os.path.abspath(__file__)), "hornet_weights.npz"))


def lint(L, f):
    pos = f / DF
    i = int(np.floor(pos))
    if i >= KMAX:
        return L[KMAX]
    if i < 0:
        return L[0]
    fr = pos - i
    return L[i] * (1 - fr) + L[i + 1] * fr


def comb(L, f0, mstart):
    s, c, m = 0.0, 0, mstart
    while m * f0 <= COMB_FMAX:
        f = m * f0
        d = min(0.02 * f, 0.2 * f0)
        pk = max(lint(L, f - d), lint(L, f), lint(L, f + d))
        s += pk - 0.5 * (lint(L, (m - 0.5) * f0) + lint(L, (m + 0.5) * f0))
        c += 1
        m += 1
    return s / c if c else 0.0


def features(Pacc, E):
    Pavg = Pacc / NFR
    L = 10 * np.log10(Pavg[: KMAX + 1] + 1e-6)
    c1 = np.array([comb(L, f, 1) for f in F0])
    c2 = np.array([comb(L, f, 2) for f in F0])
    v = list(c2 - np.median(c2)) + [c1.max(), c2.max()]          # 40 cech, jak feat.py / hornet_detector.h
    k = np.arange(1, KMAX + 1)
    f = k * DF
    Eb = np.array([10 * np.log10(Pavg[k[(f >= EDGES[b]) & (f < EDGES[b + 1])]].sum() + 1e-6) for b in range(12)])
    v += list(Eb - Eb.mean())
    low = Pavg[8:KMAX + 1].sum()
    v.append(10 * np.log10((low + 1e-6) / (Pavg[1:].sum() + 1e-6)))
    E = np.asarray(E)
    v.append(float(np.sqrt(np.mean((E - E.mean()) ** 2))))
    return np.array(v), 10 * np.log10(low + 1e-9)


def mlp(v):
    z = (v - M["mu"]) / M["sd"]
    h = np.maximum(0, z @ M["W1"] + M["B1"])
    h = np.maximum(0, h @ M["W2"] + M["B2"])
    o = h @ M["W3"] + M["B3"]
    e = np.exp(o - o.max())
    return e / e.sum()


class Detector:
    """Strumieniowo, jak na ESP: ramka 2048 co 1024 probki, decyzja co 16 ramek (~1 s)."""
    def __init__(self):
        self.buf = np.zeros(0)
        self.Pacc = np.zeros(N // 2)
        self.E = []
        self.hist = [0.0] * HISTORY

    def push(self, x):
        out = []
        self.buf = np.concatenate([self.buf, x])
        while len(self.buf) >= N:
            fr = self.buf[:N] - self.buf[:N].mean()
            X = np.fft.rfft(fr * HANN)[: N // 2]
            P = X.real ** 2 + X.imag ** 2
            self.Pacc += P
            self.E.append(10 * np.log10(P[8:KMAX + 1].sum() + 1e-9))
            self.buf = self.buf[HOP:]
            if len(self.E) == NFR:
                v, lvl = features(self.Pacc, self.E)
                p = mlp(v)
                self.Pacc[:] = 0
                self.E = []
                self.hist = self.hist[1:] + [p[2]]
                hits = sum(h >= HORNET_P for h in self.hist)
                out.append((p, lvl, hits))
        return out


def report(t, p, lvl, hits):
    label = "SZERSZEN" if p[2] >= HORNET_P else NAMES[int(np.argmax(p))]
    bar = "#" * int(p[2] * 20)
    alarm = "   >>> ALARM: SZERSZEN" if hits >= HITS_NEEDED else ""
    print(f"{t:6.1f}s  inne {p[0]:.2f} | pszczola {p[1]:.2f} | szerszen {p[2]:.2f} {bar:<20} -> {label:<8} "
          f"({hits}/{HISTORY}, poziom {lvl:.0f} dB){alarm}", flush=True)


def load_file(path):
    if path.lower().endswith(".wav"):
        from scipy.io import wavfile
        from scipy.signal import resample_poly
        sr, x = wavfile.read(path)
        x = x.astype(np.float64)
        if x.ndim > 1:
            x = x.mean(1)
        if np.abs(x).max() <= 1.0:      # wav zmiennoprzecinkowy
            x *= 32767
        elif x.dtype == np.int32 or np.abs(x).max() > 40000:
            x /= 65536
        if sr != FS:
            from math import gcd
            g = gcd(sr, FS)
            x = resample_poly(x, FS // g, sr // g)
        return x
    raw = subprocess.run(["ffmpeg", "-v", "quiet", "-i", path, "-ac", "1", "-ar", str(FS), "-f", "s16le", "-"],
                         capture_output=True).stdout
    if not raw:
        sys.exit("Nie udalo sie wczytac pliku (dla mp3/m4a potrzebny ffmpeg albo przekonwertuj do wav).")
    return np.frombuffer(raw, np.int16).astype(np.float64)


def run_file(path):
    x = load_file(path)
    d = Detector()
    t = 0.0
    alarms = 0
    wins = []
    for i in range(0, len(x), 512):
        for p, lvl, hits in d.push(x[i:i + 512]):
            t += NFR * HOP / FS
            report(t, p, lvl, hits)
            wins.append(p)
            alarms += hits >= HITS_NEEDED
    if wins:
        w = np.array(wins)
        print(f"\nPodsumowanie: {len(w)} okien; szerszen w {np.mean(w[:, 2] >= HORNET_P) * 100:.0f}% okien, "
              f"pszczola (najwyzsza) w {np.mean(w.argmax(1) == 1) * 100:.0f}%, alarm aktywny w {alarms} oknach.")


def run_mic(device):
    import sounddevice as sd
    from scipy.signal import resample_poly
    info = sd.query_devices(device, "input")
    sr = FS
    try:
        sd.check_input_settings(device=device, samplerate=FS, channels=1)
    except Exception:
        sr = int(info["default_samplerate"])
    print(f"Mikrofon: {info['name']} ({sr} Hz). Mow nic / puszczaj nagrania. Ctrl+C konczy.\n")
    q = queue.Queue()
    sd_stream = sd.InputStream(device=device, channels=1, samplerate=sr, blocksize=int(sr * 0.064),
                               callback=lambda d, f, t, s: q.put(d[:, 0].copy()))
    det = Detector()
    t = 0.0
    from math import gcd
    g = gcd(sr, FS)
    with sd_stream:
        try:
            while True:
                x = q.get() * 32767.0
                if sr != FS:
                    x = resample_poly(x, FS // g, sr // g)
                for p, lvl, hits in det.push(x):
                    t += NFR * HOP / FS
                    report(t, p, lvl, hits)
        except KeyboardInterrupt:
            print("\nKoniec.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("plik", nargs="?", help="nagranie do analizy (bez tego: nasluch z mikrofonu)")
    ap.add_argument("--device", type=int, default=None, help="numer mikrofonu z --list")
    ap.add_argument("--list", action="store_true", help="pokaz liste urzadzen audio")
    a = ap.parse_args()
    if a.list:
        import sounddevice as sd
        print(sd.query_devices())
    elif a.plik:
        run_file(a.plik)
    else:
        run_mic(a.device)
