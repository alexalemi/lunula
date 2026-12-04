import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
m,w,x,x0,k,p,dt,al,be,th=symbols('m omega x x_0 k p dt alpha beta theta')
E={}
S=m*w*((x**2+x0**2)*cos(w*t)-2*x*x0)/(2*sin(w*t))
E['6.1 p0 from S']=-diff(S,x0)
def lie_series(f, vf, vars_, n):
    out=0; term=f
    for j in range(n+1):
        out+=dt**j/factorial(j)*term
        term=sum(diff(term,v)*g for v,g in zip(vars_,vf))
    return expand(out)
E['6.4 oscillator Lie series']=lie_series(x,[p/m,-k*x],[x,p],6)
E['6.4 pendulum Lie series']=lie_series(th,[p/al,-be*sin(th)],[th,p],4)
run(sys.argv[1],E)
