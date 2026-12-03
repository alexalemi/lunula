"""Rewrite (loop [b i ...] body) into ((fn again [b ...] body) i ...), with (recur ...) -> (again ...).
"""Usage: python3 tools/deloop.py FILE.lun ... rewrites the files in place (Lunula dropped loop/recur; see PLAN Rev 11)."""
Lunula-aware enough: skips strings, raw strings, comments and character escapes."""
import sys,re
def skip_atom(s,i):
    # returns end index of the token starting at i (not a list/vector)
    if s[i]=='"':
        j=i+1
        while s[j]!='"':
            j+=2 if s[j]=='\\' else 1
        return j+1
    if s.startswith('#"',i):
        j=s.index('"',i+2);return j+1
    j=i
    while j<len(s) and not s[j].isspace() and s[j] not in '()[]{}"':j+=1
    return max(j,i+1)
def form_end(s,i):
    """s[i] is an opener or atom start; return end index of the whole form"""
    if s[i] in '([{':
        close={'(':')','[':']','{':'}'};st=[close[s[i]]];j=i+1
        while st:
            c=s[j]
            if c==';':j=s.index('\n',j);continue
            if c=='"' or s.startswith('#"',j):j=skip_atom(s,j);continue
            if c=='\\':j+=2;continue
            if c in '([{':st.append(close[c])
            elif c in ')]}':
                assert c==st[-1],(c,st,s[i:j+1][-200:]);st.pop()
            j+=1
        return j
    return skip_atom(s,i)
def items(s,i,j):
    """top-level forms between i and j (exclusive), as (start,end)"""
    out=[];k=i
    while k<j:
        c=s[k]
        if c.isspace() or c==',':k+=1;continue
        if c==';':k=s.index('\n',k);continue
        st=k
        while s[k] in "'`~@#^" and k+1<j and s[k+1] not in ' \n' and not s.startswith('#"',k):
            if s.startswith('~@',k):k+=2
            else:k+=1
            if s[k-1]=='#' and s[k] in '({':break
        e=form_end(s,k);out.append((st,e));k=e
    return out
def names_in(t):
    return set(re.findall(r"[A-Za-z_*+!?<>=%-][A-Za-z0-9_*+!?<>=%./'-]*",t))
def convert(s):
    out=[];i=0
    while True:
        m=None;k=i
        while k<len(s):
            c=s[k]
            if c==';':k=s.index('\n',k) if '\n' in s[k:] else len(s);continue
            if c=='"' or s.startswith('#"',k):k=skip_atom(s,k);continue
            if c=='\\':k+=2;continue
            if s.startswith('(loop [',k) or s.startswith('(loop[',k):m=k;break
            k+=1
        if m is None:out.append(s[i:]);break
        out.append(s[i:m]);e=form_end(s,m);out.append(conv_loop(s[m:e]));i=e
    return ''.join(out)
def conv_loop(t):
    # t = "(loop [..] body...)"
    b0=t.index('[');b1=form_end(t,b0);binds=[t[a:b] for a,b in items(t,b0+1,b1-1)]
    body=t[b1:-1]
    body=convert(body)
    body=re.sub(r'\(recur(?=[\s)])','(again',body)
    ps=binds[0::2];ins=binds[1::2]
    earlier=set();dep=False
    for p,x in zip(ps,ins):
        if names_in(x)&earlier:dep=True
        earlier|=names_in(p)
    ins=[convert(x) for x in ins]
    if dep and all(re.fullmatch(r"[^\[\]{}()\s]+",p) for p in ps):
        return '(let ['+' '.join(p+' '+x for p,x in zip(ps,ins))+'] ((fn again ['+' '.join(ps)+']'+body+') '+' '.join(ps)+'))'
    assert not dep,('dependent loop inits with patterns',t[:200])
    return '((fn again ['+' '.join(ps)+']'+body+')'+(' ' if ins else '')+' '.join(ins)+')'
if __name__=='__main__':
    for f in sys.argv[1:]:
        s=open(f).read();n=convert(s)
        if n!=s:open(f,'w').write(n);print('converted',f,s.count('(loop'))
