# feat.py - cechy okna 1 s do rozpoznawania szerszen / pszczola / inne.
# Liczone DOKLADNIE tak samo jak w hornet_detector.h na ESP32 (C).
import numpy as np

FS = 16000
N = 2048            # FFT 2048 -> rozdzielczosc 7.8125 Hz
HOP = 1024          # nowa ramka co 1024 probki (64 ms)
NFR = 16            # decyzja co 16 ramek (~1.02 s)
NACC = 1            # okno analizy = ostatnie NACC*NFR ramek (~2 s), czyli okna zachodza na siebie
DF = FS / N
KMAX = 256          # analizujemy 0..2000 Hz
COMB_FMAX = 1400.0
NF0 = 24
F0 = 85.0 * (320.0 / 85.0) ** (np.arange(NF0) / (NF0 - 1))   # kandydaci f0: 85..320 Hz
BAND_EDGES = 62.5 * 32.0 ** (np.arange(13) / 12)             # 12 pasm 62.5..2000 Hz
NFEAT = NF0 + 2 + 12 + 2      # 40 cech; ablacja: drugi profil (od k>=1) okazal sie nadmiarowy, liczymy z niego tylko maksimum
HANN = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(N) / N)
CLASSES = ["inne", "pszczola", "szerszen"]


def frame_power(x):
    """x: 2048 probek -> widmo mocy (1024 przegrodek) i energia 62.5-2000 Hz [dB]."""
    x = np.asarray(x, np.float64)
    x = x - x.mean()
    X = np.fft.rfft(x * HANN)[: N // 2]
    P = X.real ** 2 + X.imag ** 2
    e = 10 * np.log10(P[8:KMAX + 1].sum() + 1e-9)
    return P, e


def _lint(L, f):
    pos = f / DF
    i = int(np.floor(pos))
    if i >= KMAX:
        return L[KMAX]
    if i < 0:
        return L[0]
    fr = pos - i
    return L[i] * (1 - fr) + L[i + 1] * fr


def _comb(L, f0, mstart):
    s, c, m = 0.0, 0, mstart
    while m * f0 <= COMB_FMAX:
        f = m * f0
        d = min(0.02 * f, 0.2 * f0)
        pk = max(_lint(L, f - d), _lint(L, f), _lint(L, f + d))
        v = 0.5 * (_lint(L, (m - 0.5) * f0) + _lint(L, (m + 0.5) * f0))
        s += pk - v
        c += 1
        m += 1
    return s / c if c else 0.0


def window_features(Pacc, E):
    """Pacc: suma widm z NFR ramek, E: lista energii ramek. Zwraca (cechy[NFEAT], poziom okna dB)."""
    Pavg = Pacc / (NFR * NACC)
    L = 10 * np.log10(Pavg[: KMAX + 1] + 1e-6)
    c1 = np.array([_comb(L, f0, 1) for f0 in F0])
    c2 = np.array([_comb(L, f0, 2) for f0 in F0])
    # profil "harmonicznosci" wzgledem mediany: gdzie jest wyrazny szereg harmoniczny
    # profil od 2. harmonicznej (c2) + maksima obu profili; profil c1 nie wchodzi juz do cech (tylko jego maksimum)
    v = list(c2 - np.median(c2)) + [c1.max(), c2.max()]
    k = np.arange(1, KMAX + 1)
    f = k * DF
    Eb = []
    for b in range(12):
        m = (f >= BAND_EDGES[b]) & (f < BAND_EDGES[b + 1])
        Eb.append(10 * np.log10(Pavg[k[m]].sum() + 1e-6))
    Eb = np.array(Eb)
    v += list(Eb - Eb.mean())
    low = Pavg[8:KMAX + 1].sum()
    v.append(10 * np.log10((low + 1e-6) / (Pavg[1:].sum() + 1e-6)))
    E = np.asarray(E)
    v.append(float(np.sqrt(np.mean((E - E.mean()) ** 2))))
    return np.array(v, np.float32), 10 * np.log10(low + 1e-9)


def signal_windows(sig):
    """Cechy jak na ESP: co NFR ramek decyzja z ostatnich NACC*NFR ramek."""
    out = []
    nfr = (len(sig) - N) // HOP + 1
    blocks = []
    for b in range(nfr // NFR):
        Pacc = np.zeros(N // 2)
        E = []
        for j in range(NFR):
            s = (b * NFR + j) * HOP
            P, e = frame_power(sig[s: s + N])
            Pacc += P
            E.append(e)
        blocks.append((Pacc, E))
        if len(blocks) >= NACC:
            P = sum(bl[0] for bl in blocks[-NACC:])
            E = sum((bl[1] for bl in blocks[-NACC:]), [])
            out.append(window_features(P, E))
    return out
