def run(n):
    x, s = 1, 0
    for _ in range(n):
        x = (x * 75 + 74) % 65537
        s += x
    return s

print(run(30000000))
