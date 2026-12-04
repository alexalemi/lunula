import numpy as np
from scipy.integrate import solve_ivp
import sympy as sp
# free rigid body in Euler angles, A=1 B=sqrt2 C=2, from (1,0,0),(0.1,0.1,0.1): integrate with scipy via sympy-derived equations
t=sp.Symbol('t'); th,ph,ps,td,pd,sd=sp.symbols('th ph ps td pd sd')
A,B,C=1.0,np.sqrt(2.0),2.0
wa=td*sp.cos(ps)+pd*sp.sin(th)*sp.sin(ps); wb=-td*sp.sin(ps)+pd*sp.sin(th)*sp.cos(ps); wc=pd*sp.cos(th)+sd
T=0.5*(A*wa**2+B*wb**2+C*wc**2)
q=[th,ph,ps]; v=[td,pd,sd]
Mm=sp.Matrix(3,3,lambda i,j: sp.diff(T,v[i],v[j]))
rhs=sp.Matrix([sp.diff(T,q[i])-sum(sp.diff(T,v[i],q[j])*v[j] for j in range(3)) for i in range(3)])
fM=sp.lambdify([th,ph,ps,td,pd,sd],Mm); fr=sp.lambdify([th,ph,ps,td,pd,sd],rhs)
def f(t,y):
    a=np.linalg.solve(np.array(fM(*y),dtype=float),np.array(fr(*y),dtype=float).flatten())
    return [y[3],y[4],y[5],a[0],a[1],a[2]]
s=solve_ivp(f,[0,100],[1,0,0,0.1,0.1,0.1],rtol=1e-12,atol=1e-12,method='DOP853')
print('rigid body t=100', s.y[:,-1])
