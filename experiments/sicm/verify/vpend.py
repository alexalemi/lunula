import numpy as np
from scipy.integrate import solve_ivp
w=2*np.sqrt(9.8)
g=lambda t,y:[y[1],0.1*w*w*np.cos(w*t)*np.sin(y[0])-9.8*np.sin(y[0])]
for tol in [1e-9,1e-11,1e-13]:
  for meth in ['DOP853','RK45']:
    s=solve_ivp(g,[0,100],[1,0],rtol=tol,atol=tol,method=meth,t_eval=[5,10,20,40,100])
    print(meth,tol,np.round(s.y[0],5))
