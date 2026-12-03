# export.py - zapisuje wytrenowany MLP do hornet_model.h (C) + plik testowy do porownania Python vs C
import sys, os, pickle, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import feat, gen
m, mu, sd = pickle.load(open(sys.argv[1], "rb"))
out = sys.argv[2]
def arr(name, a):
    a = np.asarray(a, np.float32).ravel()
    return f"static const float {name}[{a.size}] = {{" + ",".join(f"{v:.7g}f" for v in a) + "};\n"
W, B = m.coefs_, m.intercepts_
h = "// hornet_model.h - wygenerowane przez export.py (MLP %s, wejscie %d cech, 3 klasy: inne/pszczola/szerszen)\n" % (
    "-".join(str(x) for x in [W[0].shape[0]] + [w.shape[1] for w in W]), W[0].shape[0])
h += "#pragma once\n"
h += f"#define HM_IN {W[0].shape[0]}\n#define HM_H1 {W[1].shape[0]}\n#define HM_H2 {W[2].shape[0]}\n#define HM_OUT {W[2].shape[1]}\n"
h += arr("HM_MU", mu) + arr("HM_SD", sd)
for i, (w, b) in enumerate(zip(W, B), 1):
    h += arr(f"HM_W{i}", w) + arr(f"HM_B{i}", b)
open(out, "w").write(h)
n = sum(w.size for w in W) + sum(b.size for b in B)
print("parametry:", n, "->", out)
# wektor testowy: prawdziwy szerszen (DAFA 2) przez symulowany mikrofon ESP32 (szum, poziom, kwantyzacja)
from scipy.io import wavfile
from scipy.signal import resample_poly
sr, x = wavfile.read(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data_raw", "Detecteur-ESP32-Cam-Blob-Detector", "Son-2019-08-16-09-39_bruit_rue+frelon_2.wav"))
x = resample_poly(x.astype(float), 160, 441)
gen.G.rng = np.random.default_rng(3)
y = gen.to_mic(x, 25).astype(np.int16)
y.tofile(os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_dafa2.raw"))
W_ = feat.signal_windows(y.astype(np.float64))
P = m.predict_proba((np.array([w[0] for w in W_]) - mu) / sd)
np.savetxt(os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_dafa2_ref.txt"), P, fmt="%.4f")
print("okna:", len(P))
# wagi dla narzedzia na PC (pc_test/)
np.savez(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "pc_test", "hornet_weights.npz"),
         mu=mu, sd=sd, W1=W[0], B1=B[0], W2=W[1], B2=B[1], W3=W[2], B3=B[2])
print("zapisano tez pc_test/hornet_weights.npz")
