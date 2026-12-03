def mk(d):
    return (None, None) if d == 0 else (mk(d - 1), mk(d - 1))

def chk(t):
    l, r = t
    return 1 if l is None else 1 + chk(l) + chk(r)

print(sum(chk(mk(16)) for _ in range(40)))
