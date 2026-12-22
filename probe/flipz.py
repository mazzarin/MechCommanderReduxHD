# flipz.py <base way> <frame log>...: soft-zoom-hp-094's runs together: ms a frame by the way the frame was drawn (0 one thread,
# 1 a helper, 2 a helper on the other core, 3 and 4 as 0 and 1 with a zoom's frames drawn whole), over the battle's seconds
# (5-93 s), for the ways the logs hold; each way less the base one, second by second (mean, 2 standard errors). A second of
# the battle is that second of every run given, so long blocks are read from runs that start with each way. Then what each
# way did: new sizes, frames laid from the kept ground through one, frames of whole ground, helpers' runs.
import re,sys,statistics as st
LEAST=8  # the counted frames a way needs in a second
base=int(sys.argv[1]); sec=re.compile(r'^-- ([\d.]+) s:'); T={}
for p in sys.argv[2:]:
    L=open(p,encoding='utf-8',errors='replace').read().replace('\r','').split('\n')
    for i,l in enumerate(L):
        m=sec.match(l)
        if not m or not 5<=float(m.group(1))<=93: continue
        c=T.setdefault(round(float(m.group(1))),{})
        for x in L[i+1:i+5]:
            if x.startswith('   counts:'):
                for w,k,n in re.findall(r'way(\d) (\w+) (\d+)',x): c[(int(w),k)]=c.get((int(w),k),0)+int(n)
S=list(T.values()); A=sorted({w for c in S for w,_ in c}); A=[base]+[w for w in A if w!=base]
full=[c for c in S if all(c.get((w,'frames'),0)>=LEAST for w in A)]
if len(full)<2: sys.exit(f"too few seconds hold {LEAST} frames of each of ways {A}: {len(full)} of {len(S)}")
half=sorted(full,key=lambda c:sum(c.get((w,'draw'),0) for w in A)/sum(c[(w,'frames')] for w in A))
for name,cs in (('all',full),('lighter half',half[:max(len(half)//2,2)]),('heaviest tenth',half[-max(len(half)//10,8):])):
    print(f"{name}: {len(cs)} s of {len(S)}, {sum(c[(w,'frames')] for c in cs for w in A)} frames; ways {A}")
    for k in ('work','draw','ground','size','world','present','clock'):
        per=lambda c,w:c.get((w,k),0)/c[(w,'frames')]/1e6
        t=f"  {k:8s}"+' '.join(f"{sum(c.get((w,k),0) for c in cs)/sum(c[(w,'frames')] for c in cs)/1e6:7.3f}" for w in A)
        for w in A[1:]:
            d=[per(c,w)-per(c,base) for c in cs]; t+=f"  | way {w}: {st.mean(d):+.3f} ± {2*st.stdev(d)/len(d)**.5:.3f}"
        print(t)
for w in A:
    g=lambda k:sum(c.get((w,k),0) for c in S); f=max(g('frames'),1)
    print(f"way {w}: {f} frames, {g('sized')} of a new size, {g('zoomed')} kept through one, {g('whole')} whole; {g('runs')} runs shared, a helper in {g('woken')}")
