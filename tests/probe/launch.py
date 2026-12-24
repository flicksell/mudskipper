import os, subprocess, sys, tempfile, time
def t(paths):
    s = time.perf_counter()
    for p in paths: subprocess.run([p], stdout=subprocess.DEVNULL, timeout=120)
    return (time.perf_counter() - s) / len(paths) * 1000
with tempfile.TemporaryDirectory() as d:
    sc, ex = [], []
    for i in range(10):
        p = f"{d}/s{i}"; open(p, "w").write(f"#!/bin/sh\necho {os.getpid()} {i}\n"); os.chmod(p, 0o755); sc.append(p)
    for i in range(6):
        open(f"{d}/a.c", "w").write(f"int x{os.getpid()}_{i};\nint main(void){{return 0;}}\n")
        subprocess.run(["cc", f"{d}/a.c", "-o", f"{d}/e{i}"], check=True); ex.append(f"{d}/e{i}")
    print("%-34s new scripts %6.0f ms, again %4.0f; new programs %6.0f ms, again %4.0f" % (sys.argv[1], t(sc), t(sc), t(ex), t(ex)), flush=True)
