import numpy as np
from scipy.optimize import fsolve
from scipy.integrate import solve_ivp
K=0.6
def T(x): I=x[1]+K*np.sin(x[0]); return np.array([x[0]+I,I])
def Tq(x,q):
    for _ in range(q): x=T(x)
    return x
def res(x,q):
    J=np.eye(2)
    for _ in range(q):
        c=K*np.cos(x[0]); J=np.array([[1+c,1],[c,1]])@J; x=T(x)
    return (2-np.trace(J))/4
for p,q,g in [(1,2,[1.5,3.0]),(2,5,[0.0,2.5]),(2,5,[0.6,2.5])]:
    x=fsolve(lambda x: Tq(x,q)-x-np.array([2*np.pi*p,0]),g,xtol=1e-14); print(p,q,x,res(x,q))
# Kapitza traces
w0=np.sqrt(9.8)
for k in [10,20]:
    w=k*w0; Tp=2*np.pi/w
    f=lambda t,y:[y[1]-0.1*w*np.sin(w*t)*np.sin(y[0]), (y[1]-0.1*w*np.sin(w*t)*np.sin(y[0]))*0.1*w*np.sin(w*t)*np.cos(y[0])-9.8*np.sin(y[0])]
    # Hamiltonian form: thetadot = p - A w sin(wt) sin th ; derived from L with ys'=-A w sin wt
    h=1e-7
    fl=lambda y: solve_ivp(f,[0,Tp],y,rtol=1e-12,atol=1e-12,method='DOP853').y[:,-1]
    f0=fl([np.pi,0]); fa=fl([np.pi+h,0]); fb=fl([np.pi,h])
    J=np.array([[fa[0]-f0[0],fb[0]-f0[0]],[fa[1]-f0[1],fb[1]-f0[1]]])/h
    print(k,np.trace(J),np.linalg.det(J))
