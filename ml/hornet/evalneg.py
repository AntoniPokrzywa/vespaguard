import os
HERE = os.path.dirname(os.path.abspath(__file__))
import sys,pickle,numpy as np; sys.path.insert(0,HERE)
import feat,gen
m,mu,sd=pickle.load(open(sys.argv[1],'rb'))
gen.G.rng=np.random.default_rng(777)
n=int(16000*12.5)
tot=[]
for f in sorted(set(gen.OTHERS)|{gen.bees},key=lambda f:f.__name__):
    a=[]
    for i in range(15):
        x=gen.to_mic(gen.playback_chain(f(n)),gen.U(10,40))
        W=feat.signal_windows(x); p=m.predict_proba((np.array([w[0] for w in W])-mu)/sd)[:,2]>0.7
        al=[p[max(0,j-4):j+1].sum()>=3 for j in range(len(p))]
        a.append(np.mean(al))
    a=np.array(a); print(f"{f.__name__:10s}: alarm aktywny przez {a.mean()*100:4.1f}% czasu, nagrania z jakimkolwiek alarmem: {np.mean(a>0)*100:3.0f}%")
