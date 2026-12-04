import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
r,ph,pr,pph,m,al,th,I,k,Om,x,y,px,py,A,w,p,s_=symbols('r phi p_r p_phi m alpha theta I k Omega x y p_x p_y A w p s')
V=Function('V')
E={}
# p_polar = J^T p_rect, J = d(x,y)/d(r,phi)
J=Matrix([[cos(ph),-r*sin(ph)],[sin(ph),r*cos(ph)]])
prect=(J.T).inv()*Matrix([pr,pph])
E['5.1 F->CT polar']=[t,[r*cos(ph),r*sin(ph)],list(prect)]
E['5.1 H central in polar']=(prect[0]**2+prect[1]**2)/(2*m)+V(r)
I_,al_,k_,m_=symbols('I alpha k m',positive=True)
E['5.2 polar-canonical']=[t,sqrt(2*I_/al_)*sin(th),sqrt(2*al_*I_)*cos(th)]
xx=sqrt(2*I_/sqrt(k_*m_))*sin(th); pp=sqrt(2*sqrt(k_*m_)*I_)*cos(th)
E['5.2 H harmonic in action-angle']=simplify(pp**2/(2*m_)+k_*xx**2/2)
# rotating frame with K = H_free: canonical? residual = psd(H) o C - DC . psd(K)
c,sn=cos(Om*t),sin(Om*t)
X=c*x-sn*y; Y=sn*x+c*y; PX=c*px-sn*py; PY=sn*px+c*py
Cs=[t,X,Y,PX,PY]
vars_=[t,x,y,px,py]
dK=[1,px/m,py/m,0,0]   # psd of K = H_free in rotating coords
psdH=[1,PX/m,PY/m,0,0]
DCv=[sum(diff(Ci,v)*d for v,d in zip(vars_,dK)) for Ci in Cs]
res=[a-b for a,b in zip(psdH,DCv)]
E['5.2 rotating, wrong K']=[res[0],[res[1],res[2]],[res[3],res[4]]]
E['5.4 F1 p - p(theta,I)']=0
E['5.4 F1 I']=0
H=p**2/(2*m)+k*x**2/2-A*x*cos(w*t)
E['5.5 extended phase space derivative']=[1,[1,p/m],[-diff(H,t),-diff(H,x)]]
run(sys.argv[1],E)
