#!/usr/bin/env python3
"""profile-report.py <binary> <samples>: the functions run-native's samples
(UZ_PROFILE) fell in, most first, from the binary's symbol table."""
import bisect, collections, subprocess, sys

binary, samples = sys.argv[1], sys.argv[2]
syms = []
for line in subprocess.run(["nm", "-C", "--defined-only", "-n", binary], capture_output=True, text=True).stdout.splitlines():
    parts = line.split(" ", 2)
    if len(parts) == 3 and parts[1] in "tTwW":
        syms.append((int(parts[0], 16), parts[2]))
addrs = [a for a, _ in syms]
count = collections.Counter()
total = 0
for line in open(samples):
    a = int(line, 16)
    i = bisect.bisect_right(addrs, a) - 1
    count[syms[i][1] if i >= 0 else "?"] += 1
    total += 1
for name, n in count.most_common(40):
    print(f"{100.0 * n / total:6.2f}%  {name[:150]}")
print(f"{total} samples")
