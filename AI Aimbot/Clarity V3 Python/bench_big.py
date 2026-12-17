"""Cross-version Python benchmark: pure-Python CPU, I/O-ish, and data workloads."""
import sys, time, json, math, re, zlib, random
from collections import defaultdict

R = random.Random(42)

def bench(name, fn, repeat=5):
    best = float("inf")
    for _ in range(repeat):
        t0 = time.perf_counter()
        fn()
        dt = time.perf_counter() - t0
        best = min(best, dt)
    return name, best

results = {}

# 1. Pure-Python loops / arithmetic
def cpu_fib():
    a, b = 0, 1
    for _ in range(20_000_000):
        a, b = b, (a + b) % 1_000_000_007
results[bench("fib_loop (200k iters)", cpu_fib)] = None

def cpu_math():
    s = 0.0
    for i in range(3_000_000):
        s += math.sqrt(i % 977) * (i % 13)
    return s
results[bench("math_loop (300k iters)", cpu_math)] = None

# 2. String ops
def str_ops():
    parts = []
    for i in range(200_000):
        parts.append(f"item-{i:06d}-x{i%7}")
    s = ",".join(parts)
    n = 0
    for m in re.finditer(r"item-(\d+)", s):
        n += int(m.group(1)) % 3
    return n
results[bench("strings+regex (30k)", str_ops)] = None

# 3. Sorting / data structures
def sort_ops():
    data = [R.random() for _ in range(2_000_000)]
    data.sort()
    d = defaultdict(int)
    for v in data[::10]:
        d[int(v * 100)] += 1
    return sum(d.values())
results[bench("sort+dict (200k)", sort_ops)] = None

# 4. JSON serialization
payload = [{"id": i, "name": f"n{i}", "vals": [R.random() for _ in range(10)]} for i in range(100_000)]
def json_ops():
    s = json.dumps(payload)
    return len(json.loads(s))
results[bench("json dump/load (20k obj)", json_ops)] = None

# 5. zlib compression (C extension — shows little version gain)
blob = bytes(R.randrange(256) for _ in range(2_000_000))
def zlib_ops():
    c = zlib.compress(blob, 6)
    return len(zlib.decompress(c))
results[bench("zlib 2MB (C ext)", zlib_ops, repeat=3)] = None

# 6. Exception handling (3.11+ zero-cost exceptions)
def exc_ops():
    n = 0
    for i in range(500_000):
        try:
            if i % 3 == 0:
                raise ValueError(i)
        except ValueError:
            n += 1
    return n
results[bench("try/except (100k)", exc_ops)] = None

# 7. Function calls (3.11+ adaptive interpreter helps a lot)
def call_target(x, y):
    return x * y + 1
def call_ops():
    s = 0
    for i in range(3_000_000):
        s += call_target(i, i + 1)
    return s
results[bench("func calls (300k)", call_ops)] = None

print(f"VERSION\t{sys.version.split()[0]}")
for (name, t) in results:
    print(f"{name}\t{t:.4f}")
