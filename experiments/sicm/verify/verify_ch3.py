import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
m,g,l,A,C,gMR,om=symbols('m g l A C gMR omega')
def legendre(L, vs, ps):
    # H = p.v - L with v solved from p = dL/dv
    sol=solve([diff(L,v)-p for v,p in zip(vs,ps)], vs, dict=True)[0]
    return simplify((sum(p*v for v,p in zip(vs,ps))-L).subs(sol))
E={}
x,y,px,py,r,ph,pr,pph=symbols('x y p_x p_y r phi p_r p_phi')
vx,vy,vr,vph=symbols('vx vy vr vph')
V=Function('V')
E['3.1 H rectangular']=legendre(Rational(1,2)*m*(vx**2+vy**2)-V(x,y),[vx,vy],[px,py])
xt,yt,pxt,pyt=[Function(n)(t) for n in ['x','y','p_x','p_y']]
V0=Function('((partial 0) V)'); V1=Function('((partial 1) V)')
E['3.1 Hamilton equations rectangular']=[0,[diff(xt,t)-pxt/m, diff(yt,t)-pyt/m],[diff(pxt,t)+V0(xt,yt), diff(pyt,t)+V1(xt,yt)]]
Hcp=legendre(Rational(1,2)*m*(vr**2+r**2*vph**2)-V(r),[vr,vph],[pr,pph])
E['3.1 H central polar']=Hcp
rt,pt,prt,ppt=[Function(n)(t) for n in ['r','phi','p_r','p_phi']]
Ht=Hcp.subs({r:rt,ph:pt,pr:prt,pph:ppt})
E['3.1 Hamilton equations central polar']=[0,[diff(rt,t)-diff(Ht,prt), diff(pt,t)-diff(Ht,ppt)],[diff(prt,t)+diff(Ht,rt), diff(ppt,t)+diff(Ht,pt)]]
th,ps,pth,pps,thd,phd,psd=symbols('theta psi p_theta p_psi thd phd psd')
Ltop=Rational(1,2)*A*(thd**2+(phd*sin(th))**2)+Rational(1,2)*C*(psd+phd*cos(th))**2-gMR*cos(th)
E['3.1 H axisymmetric top']=legendre(Ltop,[thd,phd,psd],[pth,pph,pps])
p=symbols('p_theta')
ys=A*cos(om*t)
Tp=Rational(1,2)*m*((l*thd)**2+diff(ys,t)**2+2*l*diff(ys,t)*thd*sin(th)); Vp=m*g*(ys-l*cos(th))
E['3.1 H driven pendulum']=legendre(Tp-Vp,[thd],[p])
m1,m2,l1,l2=symbols('m_1 m_2 l_1 l_2')
Ldp=Rational(1,2)*(m1+m2)*(l1*thd)**2+Rational(1,2)*m2*(l2*phd)**2+m2*l1*l2*thd*phd*cos(th-ph)+(m1+m2)*g*l1*cos(th)+m2*g*l2*cos(ph)
E['3.1 H double pendulum']=legendre(Ldp,[thd,phd],[pth,pph])
st=[t,[x,y],[px,py]]
def lit(n): return Function(n)
def part(i,j,f): return Function('((partial %d %d) %s)'%(i,j,f))
# {F,G} = sum_i dF/dq_i dG/dp_i - dF/dp_i dG/dq_i, with partial-names as placeholders applied to the state
SS=[t,x,y,px,py]
def P(i,j,f): return part(i,j,f)(*SS)
E['3.2 {F,G}']=sum(P(1,i,'F')*P(2,i,'G')-P(2,i,'F')*P(1,i,'G') for i in range(2))
pp=symbols('p')
E['3.3 pendulum state derivative']=[1,pp/(m*l**2),-m*g*l*sin(th)]
E['3.4 dH/dphi']=0
E['3.6 Henon-Heiles state derivative']=[1,[px,py],[-x-2*x*y,-y-x**2+y**2]]
run(sys.argv[1],E)
