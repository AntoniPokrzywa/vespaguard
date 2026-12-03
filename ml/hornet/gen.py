# gen.py - syntetyczne nagrania: szerszen / pszczoly / inne + augmentacja toru audio
# (pasmo przenoszenia, obudowa, poglos, szum, mikrofon ICS-43434 -> ESP32). Parametry z literatury i z nagran DAFA
# (szerszen azjatycki ~118 Hz, stabilny; pszczola ~200-260 Hz).
import numpy as np
from scipy.signal import butter, sosfilt, lfilter

FS = 16000


class G:
    rng = np.random.default_rng(0)


def U(a, b):
    return G.rng.uniform(a, b)


def lp_noise(n, fc):
    """wolnozmienny szum (do dryfu f0 / obwiedni)"""
    w = G.rng.standard_normal(n)
    return sosfilt(butter(1, fc, fs=FS, output="sos"), w) * np.sqrt(FS / (2 * fc))


def bp(x, lo, hi, order=2):
    hi = min(hi, FS / 2 - 50)
    return sosfilt(butter(order, [lo, hi], btype="band", fs=FS, output="sos"), x)


def pink(n):
    w = G.rng.standard_normal(n)
    return lfilter([0.049922, -0.095993, 0.050612, -0.004408], [1, -2.494956, 2.017265, -0.522189], w)


def norm(x):
    return x / (np.sqrt(np.mean(x ** 2)) + 1e-12)


# ---------------------------------------------------------------- owady
def wingbeat(f0, n, drift=0.02, vib=0.01, alpha=None, fund_db=None, fmax=4000):
    """Jeden lecacy owad: szereg harmoniczny z f0 machania skrzydel."""
    t = np.arange(n) / FS
    f = f0 * (1 + drift * np.clip(lp_noise(n, U(0.2, 2)), -3, 3) / 3
              + vib * np.sin(2 * np.pi * U(2, 9) * t + U(0, 6)))
    ph = 2 * np.pi * np.cumsum(f) / FS
    alpha = U(0.2, 1.6) if alpha is None else alpha
    M = int(fmax / f0)
    s = np.zeros(n)
    for m in range(1, M + 1):
        a = m ** -alpha * 10 ** (G.rng.normal(0, 6) / 20)
        if m == 1:
            a *= 10 ** ((U(-15, 6) if fund_db is None else fund_db) / 20)
        s += a * np.sin(m * ph + U(0, 2 * np.pi))
    # nieregularnosc uderzen skrzydel -> poszerzone prazki
    s *= 1 + U(0.02, 0.25) * np.clip(lp_noise(n, U(20, 80)), -3, 3) / 3
    return s


def flight_env(n):
    """zblizanie/oddalanie sie owada"""
    kind = G.rng.integers(3)
    t = np.arange(n) / FS
    if kind == 0:   # zawis (hovering) - prawie stala glosnosc
        e = 1 + 0.2 * np.clip(lp_noise(n, 0.5), -3, 3) / 3
    elif kind == 1:  # przelot
        c = U(0.2, 0.8) * t[-1]
        e = np.exp(-((t - c) / U(0.3, 1.5)) ** 2) + 0.05
    else:           # krazenie
        e = 0.6 + 0.4 * np.sin(2 * np.pi * U(0.2, 1.0) * t + U(0, 6))
    return e


def hornet(n):
    f0 = U(95, 150) if G.rng.random() < 0.6 else U(108, 128)   # V. velutina ~115-125, V. crabro ~100-110
    s = norm(wingbeat(f0, n, drift=U(0.005, 0.04), vib=U(0, 0.01))) * flight_env(n)
    if G.rng.random() < 0.3:  # drugi szerszen
        s += U(0.2, 1) * norm(wingbeat(U(95, 150), n, drift=U(0.005, 0.04))) * flight_env(n)
    return s


def bees(n, many=None):
    many = G.rng.random() < 0.6 if many is None else many
    if not many:  # pojedyncza pszczola / kilka
        k = G.rng.integers(1, 4)
    else:          # wylot ula: dziesiatki pszczol
        k = G.rng.integers(5, 25)
    s = np.zeros(n)
    c = U(205, 255)
    for _ in range(k):
        s += U(0.3, 1) * norm(wingbeat(np.clip(G.rng.normal(c, U(5, 20)), 180, 290), n,
                                         drift=U(0.01, 0.06), vib=U(0, 0.02))) * flight_env(n)
    s = norm(s)
    if many and G.rng.random() < 0.7:  # szum ula / wentylacja
        s += U(0.1, 0.6) * norm(bp(G.rng.standard_normal(n), 150, U(600, 1500)))
    return s


# ---------------------------------------------------------------- tlo i trudne negatywy
def speech(n):
    """mowa: dzwieczne sylaby z f0 85-255 Hz, formanty, przerwy"""
    s = np.zeros(n)
    pos = 0
    f0b = U(85, 255)
    while pos < n:
        L = int(FS * U(0.08, 0.35))
        L = min(L, n - pos)
        t = np.arange(L) / FS
        if G.rng.random() < 0.75:
            f = f0b * (1 + 0.15 * np.sin(2 * np.pi * U(1, 4) * t + U(0, 6)) + U(-0.1, 0.1))
            ph = 2 * np.pi * np.cumsum(f) / FS
            src = sum(np.sin(m * ph) / m for m in range(1, int(3500 / f0b)))
            seg = np.zeros(L)
            for fc in [U(300, 900), U(900, 2200), U(2200, 3200)]:
                r = np.exp(-np.pi * U(60, 150) / FS)
                th = 2 * np.pi * fc / FS
                seg += lfilter([1 - r], [1, -2 * r * np.cos(th), r * r], src)
        else:
            seg = bp(G.rng.standard_normal(L), 2500, 7500) * 0.3
        seg *= np.sin(np.pi * np.arange(L) / L) ** 0.5
        s[pos:pos + L] += seg
        pos += L + int(FS * U(0.02, 0.25))
    return s


def music(n):
    s = np.zeros(n)
    pos = 0
    while pos < n:
        L = min(int(FS * U(0.12, 0.6)), n - pos)
        t = np.arange(L) / FS
        for _ in range(G.rng.integers(1, 4)):
            f0 = 55 * 2 ** (G.rng.integers(0, 48) / 12)
            seg = sum(np.sin(2 * np.pi * f0 * m * t) * m ** -U(0.5, 2) for m in range(1, max(2, int(3000 / f0))))
            s[pos:pos + L] += seg * np.exp(-t / U(0.1, 1.0))
        pos += L
    if G.rng.random() < 0.5:  # perkusja
        for p in range(0, n, int(FS * U(0.25, 0.6))):
            L = min(int(FS * 0.08), n - p)
            s[p:p + L] += 3 * G.rng.standard_normal(L) * np.exp(-np.arange(L) / (FS * 0.015))
    return s


def hum(n):
    t = np.arange(n) / FS
    f0 = G.rng.choice([50, 100, 60, 120]) * U(0.995, 1.005)
    return sum(np.sin(2 * np.pi * f0 * m * t + U(0, 6)) * m ** -U(0.5, 2) for m in range(1, 12))


def engine(n):
    """silnik / maszyna: szereg harmoniczny 20-90 Hz + szum"""
    f0 = U(20, 90)
    s = wingbeat(f0, n, drift=U(0.01, 0.1), vib=0, alpha=U(0.5, 1.5), fund_db=0, fmax=2000)
    return norm(s) + U(0.3, 2) * norm(sosfilt(butter(2, U(200, 1500), fs=FS, output="sos"), G.rng.standard_normal(n)))


def wind(n):
    return norm(sosfilt(butter(2, U(100, 600), fs=FS, output="sos"), G.rng.standard_normal(n))) * \
        (1 + 0.8 * np.clip(lp_noise(n, U(0.3, 2)), -3, 3) / 3)


def birds(n):
    s = np.zeros(n)
    for _ in range(G.rng.integers(1, 8)):
        L = int(FS * U(0.05, 0.3))
        p = G.rng.integers(0, max(1, n - L))
        t = np.arange(L) / FS
        f = np.linspace(U(1500, 6000), U(1500, 6000), L) + U(0, 800) * np.sin(2 * np.pi * U(10, 40) * t)
        s[p:p + L] += np.sin(2 * np.pi * np.cumsum(f) / FS) * np.sin(np.pi * t / t[-1])
    return s


def crickets(n):
    t = np.arange(n) / FS
    f = U(3500, 6000)
    gate = (np.sin(2 * np.pi * U(15, 40) * t) > 0) * (np.sin(2 * np.pi * U(0.5, 3) * t) > U(-0.5, 0.5))
    return np.sin(2 * np.pi * f * t) * gate


def fly(n):
    """komar / male owady: buczenie spoza klas (300-700 Hz)"""
    f0 = U(320, 700)
    return norm(wingbeat(f0, n, drift=U(0.02, 0.08))) * flight_env(n)


def motor(n, f0, jitter):
    """stabilny szereg harmoniczny silnika (waskie prazki)"""
    return wingbeat(f0, n, drift=jitter, vib=0, alpha=U(0.3, 1.5), fmax=3000)


def hairdryer(n):
    """suszarka: silny szum powietrza + silnik (100-700 Hz) + czasem brum 100 Hz"""
    air = norm(sosfilt(butter(2, U(1000, 6000), fs=FS, output="sos"), G.rng.standard_normal(n)))
    m = norm(motor(n, U(90, 700), U(0.001, 0.01)))
    x = air + 10 ** (U(-20, 0) / 20) * m
    if G.rng.random() < 0.4:
        x += 10 ** (U(-25, -5) / 20) * norm(hum(n))
    return x


def fan(n):
    """wentylator / okap: lopatki 20-250 Hz + szum"""
    air = norm(sosfilt(butter(2, U(300, 3000), fs=FS, output="sos"), G.rng.standard_normal(n)))
    return air + 10 ** (U(-15, 3) / 20) * norm(motor(n, U(20, 250), U(0.001, 0.02)))


def vacuum(n):
    """odkurzacz / blender / wiertarka: wysoki gwizd + szum"""
    air = norm(sosfilt(butter(2, U(2000, 7000), fs=FS, output="sos"), G.rng.standard_normal(n)))
    return air + 10 ** (U(-15, 5) / 20) * norm(motor(n, U(150, 1200), U(0.001, 0.03)))


def housefly(n):
    """mucha: 150-330 Hz, niespokojny lot"""
    return norm(wingbeat(U(150, 330), n, drift=U(0.03, 0.1), vib=U(0.01, 0.04))) * flight_env(n)


def tone(n):
    t = np.arange(n) / FS
    return np.sin(2 * np.pi * U(80, 3000) * t) * (np.arange(n) < n * U(0.3, 1))


def street(n):
    """ulica: dudnienie aut (duzo energii < 200 Hz) + szum + czasem silnik"""
    x = norm(sosfilt(butter(2, U(80, 400), fs=FS, output="sos"), pink(n)))
    x = x * (1 + 0.5 * np.clip(lp_noise(n, U(0.1, 0.5)), -3, 3) / 3)
    if G.rng.random() < 0.5:
        x += U(0.2, 1) * norm(engine(n))
    return x + U(0.05, 0.4) * norm(pink(n))


def background(n):
    k = G.rng.random()
    if k < 0.5:
        x = pink(n)
    elif k < 0.8:
        x = G.rng.standard_normal(n)
    else:
        x = np.cumsum(G.rng.standard_normal(n))
        x = sosfilt(butter(1, 20, btype="high", fs=FS, output="sos"), x)
    return norm(x)


OTHERS = [street, speech, speech, music, hum, engine, wind, birds, crickets, fly, housefly, tone, background,
          hairdryer, hairdryer, fan, vacuum]


# ---------------------------------------------------------------- augmentacja toru audio
def channel_aug(x):
    """losowy tor akustyczny: pasmo przenoszenia, rezonanse obudowy, przesterowanie, poglos"""
    n = len(x)
    if G.rng.random() < 0.85:  # filtr pasma przenoszenia toru
        kind = G.rng.random()
        if kind < 0.4:      # waskie pasmo: slaby dol
            fc, lo = U(250, 600), U(5000, 7900)
        elif kind < 0.85:   # szerokie pasmo
            fc, lo = U(70, 220), U(6000, 7900)
        else:               # pasmo srednie
            fc, lo = U(180, 400), U(5000, 7900)
        x = sosfilt(butter(int(G.rng.integers(2, 5)), fc, btype="high", fs=FS, output="sos"), x)
        x = sosfilt(butter(2, lo, fs=FS, output="sos"), x)
        for _ in range(G.rng.integers(0, 3)):  # rezonanse obudowy
            fr = U(300, 4000)
            x = x + U(-0.6, 0.8) * bp(x, fr / 1.2, fr * 1.2)
        if G.rng.random() < 0.5:  # przesterowanie toru
            d = U(1, 4)
            x = np.tanh(d * norm(x) * 0.5) / d
    if G.rng.random() < 0.7:  # otoczenie: poglos
        L = int(FS * U(0.1, 0.6))
        ir = G.rng.standard_normal(L) * np.exp(-np.arange(L) / (FS * U(0.02, 0.12)))
        ir[0] = U(2, 10)
        x = np.convolve(x, ir)[:n]
    return norm(x)


def to_mic(x, snr_db):
    """dodaje szum otoczenia, ustawia poziom jak na ESP (int16 po >>8), kwantyzuje"""
    n = len(x)
    room = norm(pink(n)) * 10 ** (-snr_db / 20)
    y = norm(x) + room
    lvl = 10 ** (U(25, 70) / 20)   # rms w LSB: od cichego do glosnego
    y = y / (np.sqrt(np.mean(y ** 2)) + 1e-12) * lvl + G.rng.normal(0, U(1, 4), n)
    return np.clip(np.round(y), -32768, 32767)


def scene(label, n):
    """label: 0 inne, 1 pszczoly, 2 szerszen. Zwraca sygnal jak z mikrofonu ESP."""
    if label == 2:
        x = hornet(n)
        if G.rng.random() < 0.5:   # szerszen przy ulu: w tle pszczoly
            x = norm(x) + 10 ** (U(-25, -3) / 20) * bees(n)
    elif label == 1:
        x = bees(n)
    else:
        x = OTHERS[G.rng.integers(len(OTHERS))](n)
        if G.rng.random() < 0.3:
            x = norm(x) + U(0.2, 1) * norm(OTHERS[G.rng.integers(len(OTHERS))](n))
    if G.rng.random() < 0.8:   # tlo akustyczne (ulica, wiatr, ludzie) - czesto glosniejsze od owada
        bg = street(n) if G.rng.random() < 0.5 else OTHERS[G.rng.integers(len(OTHERS))](n)
        x = norm(x) + 10 ** (-U(-6, 30) / 20) * norm(bg)
    x = channel_aug(x)
    return to_mic(x, U(5, 40))
