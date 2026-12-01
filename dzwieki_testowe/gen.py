import math, random, struct, wave, sys
FS = 22050
def save(name, x):
    p = max(abs(v) for v in x)
    with wave.open(name, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(FS)
        w.writeframes(struct.pack('<%dh' % len(x), *[int(v / p * 28000) for v in x]))
def buzz(f0, sec, nh=18, tilt=0.8, seed=1):
    random.seed(seed); x = []; ph = [random.random() * 6.28 for _ in range(nh)]
    drift = 0.0; t = 0.0
    for n in range(int(FS * sec)):
        t = n / FS
        drift += random.gauss(0, 0.0004); drift *= 0.9995
        f = f0 * (1 + 0.03 * math.sin(2 * math.pi * 0.7 * t) + drift)
        am = 0.75 + 0.25 * math.sin(2 * math.pi * 5 * t + 0.3 * math.sin(t))
        s = 0.0
        for m in range(1, nh + 1):
            if m * f > FS / 2 - 500: break
            ph[m - 1] += 2 * math.pi * m * f / FS
            s += math.sin(ph[m - 1]) / m ** tilt
        x.append(am * s + random.gauss(0, 0.05))
    return x
def noise(sec):
    random.seed(7); b = [0.0] * 3; x = []
    for n in range(int(FS * sec)):
        w = random.gauss(0, 1)
        b[0] = 0.997 * b[0] + 0.03 * w; b[1] = 0.98 * b[1] + 0.1 * w
        x.append(b[0] + b[1] + 0.3 * w)
    return x
d = sys.argv[1]
save(d + '/pszczola.wav', buzz(235, 12, seed=1))
save(d + '/szerszen.wav', buzz(110, 12, nh=30, tilt=0.6, seed=2))
save(d + '/szum.wav', noise(12))
print('ok')
