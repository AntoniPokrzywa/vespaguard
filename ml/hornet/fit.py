import os
HERE = os.path.dirname(os.path.abspath(__file__))
import sys, os, numpy as np, warnings; warnings.filterwarnings('ignore')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen, feat, pickle
from sklearn.neural_network import MLPClassifier
from scipy.io import wavfile
from scipy.signal import resample_poly
d=np.load(os.environ.get('DATA',os.path.join(HERE,'data.npz'))); Xtr,ytr,Xte,yte=d['Xtr'],d['ytr'],d['Xte'],d['yte']
mu,sd=Xtr.mean(0),Xtr.std(0)+1e-6
hl=tuple(int(a) for a in sys.argv[1].split(',')) if len(sys.argv)>1 else (32,16)
m=MLPClassifier(hl,activation='relu',max_iter=400,random_state=0,alpha=1e-3,early_stopping=True,n_iter_no_change=20).fit((Xtr-mu)/sd,ytr)
P=m.predict_proba((Xte-mu)/sd)
from sklearn.metrics import confusion_matrix
print("arch",hl,"test acc",(P.argmax(1)==yte).mean()); print(confusion_matrix(yte,P.argmax(1)))
ph=P[:,2]
for th in (0.5,0.7,0.9):
    print(f"szerszen p>{th}: wykryte {np.mean(ph[yte==2]>th):.3f}  falszywe (pszczola) {np.mean(ph[yte==1]>th):.4f}  (inne) {np.mean(ph[yte==0]>th):.4f}")
pickle.dump((m,mu,sd),open(os.environ.get('MODEL',os.path.join(HERE,'model.pkl')),'wb'))
# trudne negatywy osobno
gen.G.rng=np.random.default_rng(42)
for f in gen.OTHERS[1:] if False else sorted(set(gen.OTHERS),key=lambda f:f.__name__):
    V=[]
    for i in range(40):
        x=gen.to_mic(gen.channel_aug(f(feat.NFR*feat.HOP*2+feat.HOP)),gen.U(5,40))
        V+= [v for v,l in feat.signal_windows(x)]
    p=m.predict_proba((np.array(V)-mu)/sd)
    print(f"{f.__name__:10s} -> szerszen>0.7: {np.mean(p[:,2]>0.7):.3f}  pszczola: {np.mean(p.argmax(1)==1):.2f}")
# DAFA: prawdziwy szerszen
D=os.path.join(HERE, "..", "..", "data_raw", "Detecteur-ESP32-Cam-Blob-Detector") + os.sep
seg={1:(6.5,25.0),2:(11.5,35.5)}
for mode in ['czyste','z augmentacja toru']:
    for k in (1,2):
        sr,x=wavfile.read(D+f'Son-2019-08-16-09-39_bruit_rue+frelon_{k}.wav'); x=resample_poly(x.astype(float),160,441)
        if mode!='czyste':
            gen.G.rng=np.random.default_rng(k); x=gen.to_mic(gen.channel_aug(x),25)
        W=feat.signal_windows(x); p=m.predict_proba((np.array([w[0] for w in W])-mu)/sd)
        t=np.arange(len(W))*feat.NFR*feat.HOP/16000
        inn=(t>=seg[k][0])&(t+1.04<=seg[k][1])
        lab=''.join('SPI'[2-c] if False else 'xps'[c] for c in p.argmax(1))
        print(f"DAFA {k} [{mode}]: okna z szerszeniem wykryte {np.mean(p[inn,2]>0.7):.2f} ({inn.sum()} okien); poza: {lab}")
        print("   ", ''.join('S' if q>0.7 else ('p' if a==1 else '.') for q,a in zip(p[:,2],p.argmax(1))))
