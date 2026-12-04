import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
m,k,g,l,R,h,A,om,Om,a,ph=symbols('m k g l R h A omega Omega a phi')
x,y,z,th,ps,U,V,ys,r,lam=[F(n)(t) for n in ['x','y','z','theta','phi','U','V','y_s','r','lam']]
Uf=F('U')
D=lambda e,n=1: diff(e,t,n)
E={}
E['1.5 free test-path']=[0,0,0]
E['1.5 free x']=m*D(x,2)
sol=a*cos(om*t+ph); E['1.5 harmonic proposed']=LE(Rational(1,2)*m*D(sol)**2-Rational(1,2)*k*sol**2,[]) if False else m*D(sol,2)+k*sol
E['1.5 uniform acceleration']=LE(Rational(1,2)*m*(D(x)**2+D(y)**2)-m*g*y,[x,y])
E['1.5 central rectangular']=LE(Rational(1,2)*m*(D(x)**2+D(y)**2)-Uf(sqrt(x**2+y**2)),[x,y])
E['ex1.9a pendulum']=LE(Rational(1,2)*m*(l*D(th))**2+m*g*l*cos(th),[th])
E['ex1.9b henon-heiles']=LE(Rational(1,2)*m*(D(x)**2+D(y)**2)-(Rational(1,2)*(x**2+y**2)+x**2*y-y**3/3),[x,y])
E['ex1.9c sphere']=LE(Rational(1,2)*m*R**2*(D(th)**2+(sin(th)*D(ps))**2),[th,ps])
E['ex1.10 acceleration lagrangian']=m*D(x,2)+k*x
rr,pp,rd,pd=symbols('r phi rdot phidot')
E['1.6 F->C p->r']=[t,[rr*cos(pp),rr*sin(pp)],[rd*cos(pp)-rr*pd*sin(pp), rd*sin(pp)+rr*pd*cos(pp)]]
E['1.6 L-central-polar']=Rational(1,2)*m*(rd**2+rr**2*pd**2)-Uf(rr)
E['1.6 central polar equations']=LE(Rational(1,2)*m*(D(r)**2+r**2*D(ps)**2)-Uf(r),[r,ps])
xr,yr,zr=[F(n)(t) for n in ['x_r','y_r','z_r']]
X=cos(Om*t)*xr-sin(Om*t)*yr; Y=sin(Om*t)*xr+cos(Om*t)*yr
Lrot=Rational(1,2)*m*(D(X)**2+D(Y)**2+D(zr)**2)
sx,sy,sz,sxp,syp,szp=symbols('x_r y_r z_r xp_r yp_r zp_r')
subsd={D(xr):sxp,D(yr):syp,D(zr):szp}
E['1.6 L-rotating']=expand(Lrot).subs(subsd).subs({xr:sx,yr:sy,zr:sz})
E['1.6 rotating equations']=LE(Lrot,[xr,yr,zr])
Tp=Rational(1,2)*m*((l*D(th))**2+D(ys)**2+2*l*D(ys)*D(th)*sin(th)); Vp=m*g*(ys-l*cos(th))
E['1.6 driven pendulum']=LE(Tp-Vp,[th])
tt,td=symbols('theta thetadot')
E['1.6 driven pendulum by F->C']=(Tp-Vp).subs(D(th),td).subs(th,tt)
E['ex helix']=LE(Rational(1,2)*m*((R*D(ps))**2+(h*D(ps))**2)-m*g*h*ps,[ps])
E['ex rotating hoop']=LE(Rational(1,2)*m*R**2*(D(th)**2+(Om*sin(th))**2)+m*g*R*cos(th),[th])
m1,m2,b,l1,l2=symbols('m_1 m_2 b l_1 l_2')
xs=x
# sliding pendulum from rectangular coordinates
px=xs+b*sin(th); py=-b*cos(th)
E['ex1.20 sliding pendulum']=LE(Rational(1,2)*m1*D(xs)**2+Rational(1,2)*m2*(D(px)**2+D(py)**2)-m2*g*py,[xs,th])
x1=l1*sin(th); y1=-l1*cos(th); x2=x1+l2*sin(ps); y2=y1-l2*cos(ps)
Ldp=Rational(1,2)*m1*(D(x1)**2+D(y1)**2)+Rational(1,2)*m2*(D(x2)**2+D(y2)**2)-m1*g*y1-m2*g*y2
E['double pendulum L']=Ldp.subs({D(th):td,D(ps):pd}).subs({th:tt,ps:pp})
E['double pendulum equations']=LE(Ldp,[th,ps])
X_,Y_,vx_,vy_=symbols('x y v_x v_y')
E['1.7 harmonic state derivative']=[1,[vx_,vy_],[-k*X_/m,-k*Y_/m]]
ysd=A*cos(om*t)
Ld=(Tp-Vp).subs(ys,ysd).doit()
E['1.7 periodically driven pendulum equations']=LE(Ld,[th])
acc=solve(LE(Ld,[th]),D(th,2))[0]
E['1.7 driven pendulum state derivative']=[1,td,acc.subs(D(th),td).subs(th,tt)]
E['1.8 central polar energy']=Rational(1,2)*m*(rd**2+rr**2*pd**2)+F('V')(rr)
X3,Y3,Z3,VX,VY,VZ=symbols('x y z vx vy vz')
E['1.8 Noether integral']=[m*(Y3*VZ-Z3*VY),m*(Z3*VX-X3*VZ),m*(X3*VY-Y3*VX)]
xx,vv,aa=symbols('x v a')
E['1.9 Euler-Lagrange operator']=m*aa+k*xx
E['1.9 E-L operator on a path']=m*D(x,2)+k*x
E['1.9 Gamma-bar of D']=vv
E['1.9 Dt of energy']=0
E['1.10 constrained pendulum']=LE(Rational(1,2)*m*(D(x)**2+D(y)**2)-m*g*y+Rational(1,2)*lam*(x**2+y**2-l**2),[x,y,lam])
E['1.10 constrained, combined']=m*l**2*D(th,2)+m*g*l*sin(th)
th_,ps_=F('theta')(t),F('phi')(t)
X=r*sin(th_)*cos(ps_); Y=r*sin(th_)*sin(ps_); Z=r*cos(th_)
Lsph=Rational(1,2)*m*(D(X)**2+D(Y)**2+D(Z)**2)-Uf(r)
rr,tq,pq,rd,td,pdd=symbols('r theta phi rdot thetadot phidot')
E['ex central spherical L']=Lsph.subs({D(r):rd,D(th_):td,D(ps_):pdd}).subs({r:rr,th_:tq,ps_:pq})
E['ex central spherical equations']=LE(Lsph,[r,th_,ps_])
m0,m1,a0,a1=symbols('m_0 m_1 a_0 a_1')
r0=sqrt((x+a0)**2+y**2); r1=sqrt((x-a1)**2+y**2)
L3b=Rational(1,2)*m*(D(x)**2+D(y)**2)+m*Om*(x*D(y)-y*D(x))+Rational(1,2)*m*Om**2*(x**2+y**2)+m0*m/r0+m1*m/r1
E['ex restricted three-body equations']=LE(L3b,[x,y])
run(sys.argv[1],E)
