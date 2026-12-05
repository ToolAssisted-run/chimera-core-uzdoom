#!/usr/bin/env python3
"""state-pages.py <state> <core.wbx> [layout MiB: sbrk,sealed,invisible,plain,mmap]:
where the pages a miniBox savestate carries are - the guest image's data,
each arena of the layout - from the state's page maps (MACHINE-SPEC section 6)."""
import struct, subprocess, sys

state = open(sys.argv[1], "rb").read()
layout = [int(x) for x in (sys.argv[3] if len(sys.argv) > 3 else "1024,512,16,16,2048").split(",")]
i = state.index(b"ActivatedMemoryBlock") + len("ActivatedMemoryBlock") + 32
start, size = struct.unpack_from("<QQ", state, i)
i += 16
n = size // 4096
status = state[i:i + n]
dirty = state[i + n:i + 2 * n]
# the image's end: the highest end of its PT_LOAD segments, page aligned;
# then the two 1 MiB stacks and the arenas, in the spec's order
out = subprocess.run(["readelf", "-lW", sys.argv[2]], capture_output=True, text=True).stdout
end = 0
for line in out.splitlines():
    p = line.split()
    if p and p[0] == "LOAD":
        end = max(end, int(p[2], 16) + int(p[5], 16))
end = (end + 4095) & ~4095
names = ["image", "stacks", "sbrk", "sealed", "invisible", "plain", "mmap"]
bounds = [start, end, end + (2 << 20)]
for mib in layout:
    bounds.append(bounds[-1] + (mib << 20))
counts = [0] * (len(names) + 1)
for p in range(n):
    if dirty[p]:
        a = start + p * 4096
        for k in range(len(names)):
            if bounds[k] <= a < bounds[k + 1]:
                counts[k] += 1
                break
        else:
            counts[-1] += 1
total = sum(counts)
for k, name in enumerate(names + ["other"]):
    if counts[k]:
        print(f"{name:10s} {counts[k] * 4096 / 1e6:8.2f} MB  {100.0 * counts[k] / total:5.1f}%")
print(f"{'total':10s} {total * 4096 / 1e6:8.2f} MB (dirty pages, invisible ones included; the state is {len(state) / 1e6:.2f} MB)")
