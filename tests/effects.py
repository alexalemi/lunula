#!/usr/bin/env python3
"""Random programs over frames, ops, raise/try/finally and the rest. The oracle is a machine whose
continuation is an immutable linked list, so resuming twice cannot go wrong by construction."""
import random,subprocess,sys,os,tempfile
sys.setrecursionlimit(100000)
seed=int(sys.argv[1]) if len(sys.argv)>1 else 1;N=int(sys.argv[2]) if len(sys.argv)>2 else 600
R=random.Random(seed);KERNEL=bool(os.environ.get('LN_KERNEL'));root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)));cnt=0
def fresh(p):
    global cnt;cnt+=1;return f"{p}{cnt}"
def G(d,vs,cs,ks,fs,ws,fw):
    """vs values, cs variables, ws the ones assignable here, ks rests, fs functions of this very function, fw the ones in reach to call"""
    def g(vs=vs,cs=cs,ks=ks,fs=fs,ws=ws,fw=fw,e=1):return G(d-e,vs,cs,ks,fs,ws,fw)
    if d<=0:
        c=R.random()
        if cs and c<.3:return ('get',R.choice(cs))
        if vs and c<.7:return ('var',R.choice(vs))
        return ('int',R.randint(0,9))
    c=R.randrange(24)
    if c==0:return ('add',g(),g())
    if c==1:return ('vec',g(),g())
    if c==2:x=fresh('x');return ('let',x,g(),g(vs+[x]))
    if c==3:return ('if',g(),g(),g(),g())
    if c in(4,5):x=fresh('c');return ('with',x,g(),g(cs=cs+[x],ws=ws+[x]))
    if c in(9,10):return ('op',R.choice(['ask','tell']),g())
    if c in(11,12,13):
        cl=[];rest=False
        for o in R.sample(['ask','tell'],R.randint(1,2)):
            x=fresh('x')
            if R.random()<.45:cl.append((o,x,None,g(vs+[x],fs=[])))
            else:
                k=fresh('k');b=g(vs+[x],ks=ks+[k],fs=[]);rest|=ment(b,k);cl.append((o,x,k,b))
        return ('handle',g(fs=[],ws=[],fw=[]) if rest else g(fs=[]),cl)
    if c in(14,15) and ks:return ('k',R.choice(ks),g())
    if c==16:x=fresh('e');return ('try',g(fs=[]),x,g(vs+[x],fs=[]))
    if c==17:return ('fin',g(fs=[]),g(fs=[]))
    if c==18 and R.random()<.35:return ('try',('do',g(fs=[]),('raise',g(fs=[]))),(x:=fresh('e')),g(vs+[x],fs=[]))
    if c in(19,22):f,x=fresh('f'),fresh('x');return ('fn',f,x,g(vs+[x],fs=[],ws=cs,fw=fw),g(fs=fs+[f],fw=fw+[f]))
    if c==21 and R.random()<.2:return ('raise',g())
    if c in(20,18) and fs:return ('call',R.choice(fs),g(),'')
    if c==21 and fw:return ('call',R.choice(fw),g(),'')
    return ('do',g(),g())
def ment(e,k):return e==k if not isinstance(e,(tuple,list)) else any(ment(x,k) for x in e)
def S(e):
    t=e[0]
    if t=='int':return str(e[1])
    if t=='var':return e[1]
    if t=='get':return e[1]
    if t=='add':return f"(+ (num {S(e[1])}) (num {S(e[2])}))"
    if t=='vec':return f"[{S(e[1])} {S(e[2])}]"
    if t=='let':return f"(let [{e[1]} {S(e[2])}] {S(e[3])})"
    if t=='if':return f"(if (< (num {S(e[1])}) (num {S(e[2])})) {S(e[3])} {S(e[4])})"
    if t=='with':return f"(let [{e[1]} {S(e[2])}] {S(e[3])})"
    if t=='set':return f"(set! {e[1]} {S(e[2])})"
    if t=='io':return f"((fn [&{e[2]}] {S(e[3])}) &{e[1]})"
    if t=='call':return f"({e[3]}{e[1]} {S(e[2])})"
    if t=='op':return f"({e[1]} {S(e[2])})"
    if t=='handle' and KERNEL:return f"(%h (fn [] {S(e[1])}) {{"+' '.join((f"{o} (fn [{x} {k} %ab] {S(b)})" if ment(b,k) else f"{o} (fn [{x} {k} %ab] (%ab) {S(b)})") if k else f"{o} (fn [{x} %r %ab] (%r (try {S(b)} (catch %e (tagged (quote %raise-out) %e)))))" for o,x,k,b in e[2])+"})"
    if t=='handle':return f"(handle {S(e[1])} "+' '.join(f"({o} [{x}] {k+' ' if k else ''}{S(b)})" for o,x,k,b in e[2])+")"
    if t=='k':return f"({e[1]} {S(e[2])})"
    if t=='try':return f"(try {S(e[1])} (catch {e[2]}r (let [{e[2]} (errk {e[2]}r)] {S(e[3])})))"
    if t=='fin':return f"(try {S(e[1])} (finally {S(e[2])}))"
    if t=='raise':return f"(raise {S(e[1])})"
    if t=='fn':return f"(let [{e[1]} (fn [{e[2]}] {S(e[3])})] {S(e[4])})"
    if t=='do':return f"(do {S(e[1])} {S(e[2])})"
def num(v):return v if isinstance(v,int) else len(v) if isinstance(v,tuple) and (not v or v[0]!='%') else 0
def names(e):
    if isinstance(e,str):return {e}
    return set().union(*map(names,e)) if isinstance(e,(tuple,list)) else set()
def sets(e): # variables assigned by this code itself, not by functions inside it
    if not isinstance(e,(tuple,list)):return set()
    if e and e[0]=='set':return {e[1]}|sets(e[2])
    if e and e[0]=='io':return {e[1]}
    if e and e[0]=='fn':return sets(e[4])
    return set().union(*map(sets,e)) if e else set()
class Slow(Exception):pass
ids=0
def run(e):
    """frames are (kind,...); K is (frame,K') or None"""
    global ids;env={};K=None;steps=0;mode='ev';v=None
    def find(K,l):
        while K:
            if K[0][0] in('with','capw','iop') and K[0][1]==l:return K[0][2]
            K=K[1]
    def put(K,l,x):
        if not K:return None
        if K[0][0] in('with','capw','iop') and K[0][1]==l:return ((K[0][0],l,x)+K[0][3:],K[1])
        r=put(K[1],l,x);return r and (K[0],r)
    def skipto(K,h):
        while K and not(K[0][0]=='handle' and K[0][1]==h):K=K[1]
        return K
    while True:
        steps+=1
        if steps>6000:raise Slow
        if mode=='ev':
            t=e[0]
            if t=='int':mode,v='ret',e[1]
            elif t=='var':mode,v='ret',env[e[1]]
            elif t=='get':mode,v='ret',find(K,env[e[1]])
            elif t in('add','vec','if','do','let','fn','op','set','raise','with','k','call','io'):
                if t=='fn':
                    ns=names(e[3]);cap={n:find(K,env[n]) for n in ns if n in env and n[0] in 'cpf'};ids+=1
                    K=(('with',ids,('%fn',e[2],e[3],env,tuple(cap.items()),False)),K);env={**env,e[1]:ids};e=e[4];continue
                if t=='io':
                    ns=names(e[3]);cap=[(n,find(K,env[n])) for n in ns if n in env and n[0] in 'cpf'];en=dict(env)
                    x=find(K,env[e[1]]);K=(('iow',env[e[1]]),K);ids+=1;K=(('iop',ids,x),K);en[e[2]]=ids
                    for n,y in cap:ids+=1;K=(('with',ids,y),K);en[n]=ids
                    env=en;e=e[3];continue
                i=2 if t in('let','op','set','with','k','call') else 1
                K=(('arg',e,env,()),K);e=e[i]
            elif t=='handle':ids+=1;K=(('handle',ids,e[2],env),K);e=e[1]
            elif t=='try':K=(('catch',e[2],e[3],env),K);e=e[1]
            elif t=='fin':K=(('fin',e[2],env),K);e=e[1]
        elif mode=='ret':
            if not K:return v
            f,K=K;t=f[0]
            if t=='arg':
                _,e,env,got=f;got=got+(v,);t=e[0]
                if t in('add','vec','if') and len(got)<2:K=(('arg',e,env,got),K);e=e[2];mode='ev'
                elif t=='add':v=num(got[0])+num(got[1])
                elif t=='vec':v=(got[0],got[1])
                elif t=='if':e=e[3] if num(got[0])<num(got[1]) else e[4];mode='ev'
                elif t=='do':e=e[2];mode='ev'
                elif t=='let':env={**env,e[1]:v};e=e[3];mode='ev'
                elif t=='raise':mode='raise'
                elif t=='with':ids+=1;K=(('with',ids,v),K);env={**env,e[1]:ids};e=e[3];mode='ev'
                elif t=='set':K=put(K,env[e[1]],v)
                elif t=='call':
                    l=env[e[1]];f=find(K,l);_,x,b,en,cap,up=f;env={**en,x:v}
                    if up:K=(('wbk',l,f),K)
                    for n,y in cap:
                        ids+=1;K=(('capw',ids,y,n) if up else ('with',ids,y),K);env[n]=ids
                    e=b;mode='ev'
                elif t=='k':
                    for fr in reversed(env[e[1]][1]):K=(fr,K)
                elif t=='op':
                    J=K;h=None
                    while J:
                        fr=J[0]
                        if fr[0]=='mask':J=skipto(J,fr[1])[1];continue
                        if fr[0]=='handle':
                            h=next((c for c in fr[2] if c[0]==e[1]),None)
                            if h:break
                        J=J[1]
                    if not h:mode,v='raise',':unhandled';continue
                    o,x,k,b=h;hf=J[0]
                    if not k:K=(('mask',hf[1]),K);env={**hf[3],x:v};e=b;mode='ev'
                    elif ment(b,k):
                        seg=[];Q=K
                        while Q is not J:seg.append(Q[0]);Q=Q[1]
                        seg.append(J[0]);K=J[1];env={**hf[3],x:v,k:('%k',seg)};e=b;mode='ev'
                    else:skip=('abort',hf[1],x,b,hf[3],v);mode='raise';v=skip
            elif t=='capw':
                vals={f[3]:f[2]}
                while K[0][0]=='capw':vals[K[0][3]]=K[0][2];K=K[1]
                _,l,cl=K[0];K=put(K[1],l,cl[:4]+(tuple(vals.items()),True))
            elif t=='iow':K=put(K,f[1],pv)
            elif t=='iop':pv=f[2]
            elif t=='refin':mode,v='raise',f[1]
            # with, handle, mask, catch, fin on normal return
            elif t=='fin':K=(('back',v),K);e,env=f[1],f[2];mode='ev'
            elif t=='back':v=f[1]
        else: # raise: v is a value, ('raise*',value,pending) or ('abort',...)
            ab=isinstance(v,tuple) and v and v[0]=='abort'
            if not(isinstance(v,tuple) and v and v[0]=='raise*') and not ab:v=('raise*',v,frozenset())
            pend=set() if ab else set(v[2]);val=None if ab else v[1]
            while True:
                if not K:return ('%','uncaught',val)
                f,K=K
                if f[0]=='mask' and not ab:pend.add(f[1])
                elif f[0]=='handle':
                    pend.discard(f[1])
                    if ab and f[1]==v[1]:_,_,x,b,en,a=v;env={**en,x:a};e=b;mode='ev';break
                elif f[0]=='catch' and not ab and not pend:env={**f[3],f[1]:val};e=f[2];mode='ev';break
                elif f[0]=='fin':K=(('refin',v if ab else ('raise*',val,frozenset(pend))),K);e,env=f[1],f[2];mode='ev';break
def show(v):
    if isinstance(v,int):return str(v)
    if isinstance(v,str):return v
    if v[:2]==('%','uncaught'):return 'uncaught '+show(v[2])
    return '['+' '.join(map(show,v))+']'
pre=('(defn %fw [op args] (try (apply op args) (catch e (tagged (if (= (get e :error) :unhandled) (quote %raise-in) (quote %raise-out)) e))))\n(def %tok [:abandon]) (defn %h [f cl] ((fn step [r] (if (= (r 0) :done) (r 1) (let [c (get cl (r 1)) k (r 3)] (if c (c ((r 2) 0) (fn [v] (step (k v))) (fn [] (try (step (k (tagged (quote %raise-out) %tok))) (catch e (if (= e %tok) nil (raise e)))))) (step (k (%fw (r 1) (r 2)))))))) (run f)))\n' if KERNEL else '')+'''(defop ask [x]) (defop tell [x]) (defn num [x] (cond (vector? x) (count x) (= :int (type x)) x true 0)) (defn errk [e] (match e {:error k} k _ e))
(defn chk [f] (do (f) (f) (let [a (%live) r (f) b (- (%live) a)] (do (println r) (- (%live) a)))))
'''
progs=[];want=[];stats={}
while len(progs)<N:
    d=R.randint(2,7);x,y,k,c=fresh('x'),fresh('y'),fresh('k'),fresh('c')
    cl=[('ask',x,k,G(d-1,[x],[c],[k],[],[c],[])) if R.random()<.6 else ('ask',x,None,G(d-1,[x],[c],[],[],[c],[])),('tell',y,None,G(d-2,[y],[c],[],[],[c],[]))];WS=[] if cl[0][2] and ment(cl[0][3],k) else [c]
    e=('with',c,('vec',('int',1),('int',2)),('vec',('handle',G(d,[],[c],[],[],WS,[]),cl),('get',c)));s=S(e)
    if len(s)>3000 or ('handle' not in s and '(%h ' not in s):continue
    try:w=run(e)
    except (Slow,RecursionError):continue
    if len(show(w))>20000:continue
    progs.append(s);want.append(show(w))
src=pre+'\n'.join(f"(println (try {p} (catch e (str \"uncaught \" (pr-str (errk e))))))" for p in progs)
leak=pre+"(defn times [f n] ((fn again [i] (if (< i n) (do (f) (again (+ i 1))) nil)) 0))\n"+'\n'.join(f"(let [f (fn [] (try {p} (catch e 0)))] (do (f) (f) (let [a (%live)] (do (times f 5) (if (= (%live) a) nil (println \"LEAK\" {i} (- (%live) a)))))))" for i,p in enumerate(progs))
env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'}
with tempfile.TemporaryDirectory() as d:
    for b in sys.argv[3:] or ['lunula','lunula-asan']:
        f=d+'/p.lun';open(f,'w').write(src);got=subprocess.run([root+'/'+b,f],capture_output=True,text=True,env=env);o=got.stdout.split('\n')[:-1]
        for i,(x,y) in enumerate(zip(want,o)):
            if x!=y:print(b,'seed',seed,'MISMATCH',i,'\n',progs[i],'\nwant',x,'\ngot ',y);sys.exit(1)
        if got.returncode or len(o)!=len(want):print(b,'seed',seed,'exit',got.returncode,len(o),'of',len(want),got.stderr[:1500],progs[min(len(o),len(progs)-1)]);sys.exit(1)
    f=d+'/l.lun';open(f,'w').write(leak);got=subprocess.run([root+'/lunula',f],capture_output=True,text=True,env=env)
    if got.stdout or got.returncode:
        print('seed',seed,got.stdout[:300],got.stderr[:300])
        if 'LEAK' in got.stdout:print(min((progs[int(l.split()[1])] for l in got.stdout.strip().split('\n')),key=len))
        sys.exit(1)
print('effects seed',seed,N,'programs ok;',sum('uncaught' in w for w in want),'uncaught')
