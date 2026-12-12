#!/usr/bin/env python3
"""cpu-fields.py <state> <core.wbx> [--expect-fixed]

UZDoom's answers about the processor as a miniBox savestate holds them: the
CPUInfo struct that CheckCPUID fills at startup (the guest's symbol `CPU`,
src/common/utility/x86.h). Prints the maker, the name, the family, the number
of the processor core the game started on (APIC id), the feature words and the
cache line, on one line.

Where a page is in a state (Chimera's miniBox, docs/MACHINE-SPEC.md section
6): after "ActivatedMemoryBlock", the seal's hash, the block's start and size,
a status byte and a dirty byte for each page, then the 4096 bytes of every
dirty page that is not invisible, in order. The invisible pages before the
struct are the image's `.invis` section; the stacks and the invisible arena
come after the image (tools/state-pages.py).

Three answers, not two: the fields; "absent" (exit 3) when the state does not
carry the struct's page; an error otherwise. With --expect-fixed, exit 1
unless the struct is the core's fixed answer (patches/0011): an x86-64 named
"Chimera" with SSE2 and nothing newer, 64-byte cache lines, core number 0.
"""
import struct
import subprocess
import sys

state_path, wbx = sys.argv[1], sys.argv[2]
expect_fixed = "--expect-fixed" in sys.argv[3:]

# the symbol's address and size, and the .invis section, in the image
nm = subprocess.run(["nm", "-S", wbx], capture_output=True, text=True, check=True).stdout
sym = [l.split() for l in nm.splitlines() if l.split()[-1:] == ["CPU"]]
if len(sym) != 1 or len(sym[0]) != 4:
    sys.exit("cpu-fields: no single symbol CPU with a size in %s" % wbx)
addr, size = int(sym[0][0], 16), int(sym[0][1], 16)
if size != 112:
    sys.exit("cpu-fields: CPU is %d bytes, this script reads the 112-byte CPUInfo" % size)
invis = []
for line in subprocess.run(["readelf", "-SW", wbx], capture_output=True, text=True, check=True).stdout.splitlines():
    p = line.replace("[ ", "[").split()
    if len(p) > 5 and p[1] == ".invis":
        a, s = int(p[3], 16), int(p[5], 16)
        invis.append((a & ~4095, (a + s + 4095) & ~4095))

state = open(state_path, "rb").read()
i = state.index(b"ActivatedMemoryBlock") + len("ActivatedMemoryBlock") + 32
start, blocksize = struct.unpack_from("<QQ", state, i)
i += 16
n = blocksize // 4096
dirty = state[i + n:i + 2 * n]
data = i + 2 * n


def carried(p):
    a = start + p * 4096
    return dirty[p] and not any(lo <= a < hi for lo, hi in invis)


first, last = (addr - start) // 4096, (addr + size - 1 - start) // 4096
if not all(carried(p) for p in range(first, last + 1)):
    print("absent: the state does not carry the page of CPU at %#x" % addr)
    sys.exit(3)
before = sum(1 for p in range(first) if carried(p))
raw = state[data + 4096 * before:data + 4096 * (before + last - first + 1)]
cpu = raw[(addr - start) % 4096:][:size]


def cstr(b):
    return b.split(b"\0")[0].decode("latin-1")


flags = struct.unpack_from("<8I", cpu, 72)
print("vendor=%r name=%r family=%d model=%d stepping=%d apicid=%d clflush=%d leaf1.ecx=%08x leaf1.edx=%08x "
      "leaf7=%08x,%08x,%08x amd=%d l1line=%d" % (
          cstr(cpu[0:16]), " ".join(cstr(cpu[16:64]).split()), cpu[66], cpu[65], cpu[64], cpu[75], cpu[73],
          flags[1], flags[2], flags[4], flags[5], flags[6], cpu[107], cpu[108]))

if expect_fixed:
    fixed = bytearray(112)
    fixed[0:7] = b"Chimera"
    name = b"x86-64 with SSE2, the same on every computer"
    fixed[16:16 + len(name)] = name
    fixed[73] = 8
    struct.pack_into("<I", fixed, 80, 0x07888111)
    fixed[108] = 64
    if bytes(fixed) != cpu:
        diff = [k for k in range(112) if fixed[k] != cpu[k]]
        print("not the fixed answer: %d bytes differ, the first at offset %d" % (len(diff), diff[0]))
        sys.exit(1)
