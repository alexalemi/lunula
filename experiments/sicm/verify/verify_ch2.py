import sys,os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcommon import *
th,ph,ps=[F(n)(t) for n in ['theta','phi','psi']]
A,B,C,gMR=symbols('A B C gMR')
def Rx(a): return Matrix([[1,0,0],[0,cos(a),-sin(a)],[0,sin(a),cos(a)]])
def Rz(a): return Matrix([[cos(a),-sin(a),0],[sin(a),cos(a),0],[0,0,1]])
M=Rz(ph)*Rx(th)*Rz(ps)
W=simplify(diff(M,t)*M.T)
ws=[W[2,1],W[0,2],W[1,0]]
wb=list(M.T*Matrix(ws))
E={}
E['2.7 omega body from M']=wb
E['2.7 omega space']=ws
tt,pp,ss,td,pd,sd=symbols('theta phi psi thetadot phidot psidot')
sub=lambda e: e.subs({diff(th,t):td,diff(ph,t):pd,diff(ps,t):sd}).subs({th:tt,ph:pp,ps:ss})
wbl=[sub(w) for w in wb]
T=Rational(1,2)*(A*wbl[0]**2+B*wbl[1]**2+C*wbl[2]**2)
E['2.8 T rigid body']=T
Ls=sub(M)*Matrix([A*wbl[0],B*wbl[1],C*wbl[2]])
E['2.8 L-space z']=Ls[2]
Ltop=Rational(1,2)*A*(diff(th,t)**2+(diff(ph,t)*sin(th))**2)+Rational(1,2)*C*(diff(ps,t)+diff(ph,t)*cos(th))**2-gMR*cos(th)
E['2.11 top equations']=LE(Ltop,[th,ph,ps])
run(sys.argv[1],E)
