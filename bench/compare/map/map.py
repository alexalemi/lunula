def go(n):
    m = {}
    for i in range(n):
        k = (i * 7919) % 100003
        m[k] = m.get(k, 0) + 1
    return m

m = go(5000000)
print(len(m), m[0], m[99999])
