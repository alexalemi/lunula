def sieve(n):
    v = [True] * n
    i = 2
    while i * i < n:
        if v[i]:
            for j in range(i * i, n, i):
                v[j] = False
        i += 1
    return v

print(sum(sieve(10000000)) - 2)
