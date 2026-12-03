import os
HERE = os.path.dirname(os.path.abspath(__file__))
import sys,pickle,numpy as np; sys.path.insert(0,HERE)
import feat,gen
from scipy.io import wavfile; from scipy.signal import resample_poly
m,mu,sd=pickle.load(open(sys.argv[1],'rb'))
D=os.path.join(HERE, "..", "..", "data_raw", "Detecteur-ESP32-Cam-Blob-Detector") + os.sep
sr,x=wavfile.read(D+'Son-2019-08-16-09-39_bruit_rue+frelon_2.wav'); x=resample_poly(x.astype(float),160,441)
res={'pasmo>400Hz':[],'pasmo>120Hz':[],'pelne':[]}
for seed in range(12):
    gen.G.rng=np.random.default_rng(100+seed)
    # wymus pasmo przenoszenia toru (filtr gornoprzepustowy)
    for kind,(fc,lo) in {'pasmo>400Hz':(400,7000),'pasmo>120Hz':(120,7500),'pelne':(None,None)}.items():
        y=x.copy()
        if fc:
            from scipy.signal import butter,sosfilt
            y=sosfilt(butter(3,fc,btype='high',fs=16000,output='sos'),y)
        y=gen.to_mic(y,gen.U(10,35))
        W=feat.signal_windows(y); t=np.arange(len(W))*1.024
        inn=(t>=11.5)&(t+1.04<=35.5)
        p=m.predict_proba((np.array([w[0] for w in W])-mu)/sd)[:,2]
        hits=p>0.7
        # alarm: >=3 z 5 ostatnich okien
        al=[hits[max(0,i-4):i+1].sum()>=3 for i in range(len(hits))]
        res[kind].append((hits[inn].mean(), np.mean(np.array(al)[inn])))
for k,v in res.items(): v=np.array(v); print(f"DAFA2 {k:12s}: okna wykryte {v[:,0].mean():.2f}, czas z aktywnym alarmem (3 z 5) {v[:,1].mean():.2f}")
