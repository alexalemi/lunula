#!/usr/bin/env python3
"""bench/prof/cmp.py [-n RUNS] [-i|-b] [-c] DIRA DIRB [PROG...]: two builds made by mk.sh, run alternately; best wall time
in ms of each program interpreted and built, and B/A. -c: best CPU time (user+sys) instead, which a busy machine
disturbs less. -q LOAD: before each pair of runs, wait until the machine's load (running processes, sampled over
two seconds) is below LOAD. Outputs are compared by md5 (DIFF! when they differ or a run
fails); nothing a program prints is shown. Inputs: $AOC_INPUTS/YEAR/input/DD.txt (default ~/projects/advent); with no
PROG named, a puzzle whose input is not there is left out. Programs: bench/aoc's puzzles, bench/compare's and bench/cliffs'.
-t FILE: also write one tab-separated row a program and mode (prog mode msA msB B/A same) to FILE."""
import sys,subprocess,time,os,hashlib,resource
W=os.path.realpath(os.path.join(os.path.dirname(__file__),'..','..'));INP=os.environ.get('AOC_INPUTS',os.path.expanduser('~/projects/advent'))
a=sys.argv[1:];n=3;modes=['int','built'];cpu=False;quiet=None;tsv=None
while a and a[0].startswith('-'):
    if a[0]=='-n':n=int(a[1]);a=a[2:]
    elif a[0]=='-i':modes=['int'];a=a[1:]
    elif a[0]=='-b':modes=['built'];a=a[1:]
    elif a[0]=='-c':cpu=True;a=a[1:]
    elif a[0]=='-q':quiet=float(a[1]);a=a[2:]
    elif a[0]=='-t':tsv=open(a[1],'w');a=a[2:]
dirs=[os.path.realpath(a[0]),os.path.realpath(a[1])];progs=a[2:]
aoc=sorted(d for d in os.listdir(W+'/bench/aoc') if d.startswith('20'))
cliffs=sorted(f[:-4] for f in os.listdir(W+'/bench/cliffs') if f.endswith('.lun'))
def inp(p):return f'{INP}/{p[:4]}/input/{p[5:7]}.txt'
if not progs:progs=[p for p in aoc if os.path.exists(inp(p))]+['empty','fib','loop','trees','map','sieve']+cliffs
def cmd(d,p,m):
    if p in aoc:
        src=f'{W}/experiments/aoc/{p[:4]}/d{p[5:7]}.lun'
        return ([d+'/lunula',src,inp(p)] if m=='int' else [d+'/bin/'+p,inp(p)])
    if p in cliffs:return [d+'/lunula',f'{W}/bench/cliffs/{p}.lun'] if m=='int' else [d+'/bin/'+p]
    return [d+'/lunula',f'{W}/bench/compare/{p}/{p}.lun'] if m=='int' else [d+'/bin/'+p]
def busy(): # processes running now, averaged over 2 s (the load average is too slow to follow)
    t=0
    for i in range(10):t+=int(open('/proc/loadavg').read().split()[3].split('/')[0])-1;time.sleep(.2)
    return t/10
def calm():
    while quiet is not None and busy()>=quiet:pass
def run(c):
    R=lambda:(lambda u:u.ru_utime+u.ru_stime)(resource.getrusage(resource.RUSAGE_CHILDREN)) # os.times counts in 10 ms ticks
    u0=R();t=time.perf_counter();r=subprocess.run(c,capture_output=True);t=time.perf_counter()-t;u1=R()
    if cpu:t=u1-u0
    return t,hashlib.md5(r.stdout).hexdigest()[:8],r.returncode
print(f'{"prog":9}'+''.join(f' {m+"A":>8} {m+"B":>8} {"B/A":>5}' for m in modes))
for p in progs:
    row=f'{p:9}'
    for m in modes:
        best=[1e9,1e9];h=[None,None]
        for i in range(n):
            calm()
            for j in ((0,1),(1,0))[i%2]: # which runs first alternates: after a wait for calm the first run is the slower
                t,hh,rc=run(cmd(dirs[j],p,m));best[j]=min(best[j],t);h[j]=(hh,rc)
        flag='' if h[0]==h[1] and h[0][1]==0 else ' DIFF!'
        row+=f' {best[0]*1000:8.1f} {best[1]*1000:8.1f} {best[1]/max(best[0],1e-9):5.2f}{flag}'
        if tsv:tsv.write(f'{p}\t{m}\t{best[0]*1000:.1f}\t{best[1]*1000:.1f}\t{best[1]/max(best[0],1e-9):.3f}\t{"same" if not flag else "DIFF"}\n');tsv.flush()
    print(row,flush=True)
