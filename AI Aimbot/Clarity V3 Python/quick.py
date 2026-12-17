import time
def fib():
    a, b = 0, 1
    for _ in range(20_000_000):
        a, b = b, (a + b) % 1_000_000_007
for _ in range(7):
    t0 = time.perf_counter(); fib(); print(f"{time.perf_counter()-t0:.3f}")
