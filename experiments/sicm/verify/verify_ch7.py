import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
th,p,al,be,ep=symbols('theta p alpha beta epsilon')
def pb(f,g): return diff(f,th)*diff(g,p)-diff(f,p)*diff(g,th)
def lie(W,F,n):
    out=0; term=F
    for k in range(n+1):
        out+=term/factorial(k); term=pb(term,W)
    return expand(out)
H=p**2/(2*al)-ep*be*cos(th)
W1=-(al*be/p)*sin(th)
H2=expand(lie(ep*W1,H,2))
E={}
E['7.1 order 0']=H2.coeff(ep,0)
E['7.1 order 1']=H2.coeff(ep,1)
E['7.1 order 2 (first-order W)']=H2.coeff(ep,2)
W2=-(al**2*be**2/(8*p**3))*sin(2*th)
Hp=expand(lie(ep*W1+ep**2*W2,H,2))
E["7.2 H' to second order"]=sum(simplify(Hp.coeff(ep,j))*ep**j for j in range(3))
run(sys.argv[1],E)
