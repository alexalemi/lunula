import numpy as np
from scipy.integrate import solve_ivp, quad
from scipy.optimize import minimize_scalar
# harmonic: m=2 k=1, x''=-k/m x
f=lambda t,y:[y[2],y[3],-y[0]/2,-y[1]/2]
s=solve_ivp(f,[0,10],[1,2,3,4],rtol=1e-13,atol=1e-13,method='DOP853')
print('harmonic t=10', s.y[:,-1])
# driven pendulum m=l=1 g=9.8 A=0.1 omega=2 sqrt(9.8): theta'' = (A w^2 cos(w t) sin th - g sin th)/l
w=2*np.sqrt(9.8)
g=lambda t,y:[y[1],0.1*w*w*np.cos(w*t)*np.sin(y[0])-9.8*np.sin(y[0])]
s=solve_ivp(g,[0,100],[1,0],rtol=1e-13,atol=1e-13,method='DOP853')
print('driven pendulum t=100', s.y[:,-1])
# varied free particle action
def act(eps):
    def L(t):
        eta=(t-0)*(t-10)
        deta=(2*t-10)
        v=np.array([4+eps*(deta*np.sin(t)+eta*np.cos(t)), 3+eps*(deta*np.cos(t)-eta*np.sin(t)), 2+eps*(deta*t*t+eta*2*t)])
        return 0.5*3*v.dot(v)
    return quad(L,0,10,epsabs=1e-13,epsrel=1e-13)[0]
print('varied action', repr(act(0.001)))
r=minimize_scalar(act,bracket=(-2,1),tol=1e-12); print('min', r.x, r.fun)
