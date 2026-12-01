# train.py - generuje dane (syntetyczne + opcjonalnie prawdziwe z data_real/{inne,pszczola,szerszen}/)
# Uzycie: python3 train.py [sceny_na_klase]  -> data.npz
import sys, os, glob, subprocess, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen, feat
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
REAL = os.path.join(HERE, "..", "..", "data_real")
NS = feat.NFR * feat.HOP * 2 + feat.HOP             # scena = 2 okna


def make(args):
    seed, label = args
    gen.G.rng = np.random.default_rng(seed)
    return [(v, label) for v, lvl in feat.signal_windows(gen.scene(label, NS))]


def load_audio(path):
    if path.lower().endswith(".wav"):   # wav bez ffmpeg
        from scipy.io import wavfile
        from scipy.signal import resample_poly
        from math import gcd
        sr, x = wavfile.read(path)
        x = x.astype(np.float64)
        if x.ndim > 1:
            x = x.mean(1)
        if np.abs(x).max() <= 1.0:
            x *= 32767
        if sr != 16000:
            g = gcd(sr, 16000)
            x = resample_poly(x, 16000 // g, sr // g)
        return x
    raw = subprocess.run(["ffmpeg", "-v", "quiet", "-i", path, "-ac", "1", "-ar", "16000", "-f", "s16le", "-"],
                         capture_output=True).stdout
    return np.frombuffer(raw, np.int16).astype(np.float64)


def real_aug(args):
    seed, x, label = args
    gen.G.rng = np.random.default_rng(seed)
    y = gen.to_mic(gen.playback_chain(x.copy()), gen.U(5, 40))
    return [(v, label) for v, lvl in feat.signal_windows(y)]


def real_jobs(copies=12):
    jobs = []
    for c, name in enumerate(feat.CLASSES):
        for f in sorted(glob.glob(os.path.join(REAL, name, "*"))):
            x = load_audio(f)
            for k in range(0, len(x) - NS, NS):
                for r in range(copies):
                    jobs.append((hash((f, k, r)) % 2**31, x[k:k + NS], c))
    return jobs


def synth(n_per_class, seed0):
    jobs = [(seed0 + i * 3 + c, c) for i in range(n_per_class) for c in range(3)]
    with Pool(2) as p:
        out = sum(p.map(make, jobs, chunksize=50), [])
    return np.array([o[0] for o in out]), np.array([o[1] for o in out])


if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 3000
    Xtr, ytr = synth(n, 1_000_000)
    Xte, yte = synth(n // 5, 9_000_000)
    rj = real_jobs() if os.path.isdir(REAL) else []
    if rj:
        with Pool(2) as p:
            r = sum(p.map(real_aug, rj), [])
        Xtr = np.vstack([Xtr, [o[0] for o in r]]); ytr = np.concatenate([ytr, [o[1] for o in r]])
        print("okna z prawdziwych nagran:", len(r))
    np.savez(os.path.join(HERE, "data.npz"), Xtr=Xtr, ytr=ytr, Xte=Xte, yte=yte)
    print("trening", Xtr.shape, np.bincount(ytr), "test", Xte.shape)
