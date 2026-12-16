# Bloom Verb. Copyright (C) 2026 Blush Audio.
# SPDX-License-Identifier: GPL-3.0-or-later
"""Float model of Midiverb II programs 45-49 (analysis only).
Ring memory of 16384 words, ptr increments per tick, read(w,r)=M[ptr+w-r]."""
import math, sys

N = 16384
FS = 23437.5   # the first Midiverb's rate: the doc's ms figures in sections 3-5 were made with it

class Mem:
    def __init__(s): s.m = [0.0]*N; s.p = 0
    def rd(s, w, r): return s.m[(s.p + w - r) & 0x3fff]
    def wr(s, w, v): s.m[(s.p + w) & 0x3fff] = v

def ap_chain(m, u, stages):
    """stages: list of (w, M). Returns output of last stage (no next add)."""
    acc = u + m.rd(*stages[0]) / 2
    for i, (w, M) in enumerate(stages):
        m.wr(w, -acc)
        acc = -acc/2 + m.rd(w, M)
        if i + 1 < len(stages):
            acc += m.rd(*stages[i+1]) / 2
    return acc

BLOOM_M = [13,83,116,239,339,481,555,823,999,1100,1347,1563,1841,2001,2083]
def bloom(m, x, base, ap_w, outR, outL, pre):
    w5, w2, w4, w3 = base
    m.wr(0, x)
    oR = -m.rd(w4, 1); oL = -m.rd(w3, 1)
    a = m.rd(w5, 1)/2 + m.rd(0, pre)/2; m.wr(w5, a)
    a = -m.rd(11, 1)/4 + m.rd(w2, 1)/2; m.wr(w2, a)
    u = a*1.5 + m.rd(w5, 1)
    y = ap_chain(m, u, list(zip(ap_w, BLOOM_M)))
    m.wr(11, -y)
    r = m.rd(11, 0)
    m.wr(w4, -ap_chain(m, r, outR))
    m.wr(w3, -ap_chain(m, r, outL))
    return oL, oR

def p45(m, x):
    ap_w = [16381,16366,16281,16163,15922,15581,15098,14541,13716,12715,11613,10264,8699,6856,4853]
    return bloom(m, x, (2193,2184,2190,2187), ap_w,
                 [(2666,147),(2768,43),(2723,55)], [(2444,249),(2494,48),(2517,21)], 1)
def p49(m, x):
    ap_w = [w - 1999 for w in [16381,16366,16281,16163,15922,15581,15098,14541,13716,12715,11613,10264,8699,6856,4853]]
    return bloom(m, x, (194,185,191,188), ap_w,
                 [(667,147),(769,43),(724,55)], [(445,249),(495,48),(518,21)], 2000)

def taps(m, w, lst, k):
    return sum(m.rd(w, o) for o in lst) * k

def rev_out(m, src_w, chainR, chainL, Tw, Tr):
    T = m.rd(Tw, Tr)
    def ch(stages):
        u = m.rd(src_w, 2)/2
        acc = u + m.rd(*stages[0])/2
        for i,(w,M) in enumerate(stages):
            m.wr(w, -acc)
            last = i+1 == len(stages)
            if not last:
                acc = -acc/2 + m.rd(w, M) + m.rd(*stages[i+1])/2
            else:
                acc = acc*-9/8 + m.rd(w, M)*9/4 + T*9/4
        return -acc
    return ch(chainR), ch(chainL)

def p46(m, x):
    m.wr(0, x)
    m.wr(3166, -m.rd(0, 0)); m.wr(0, m.rd(3166, 2000))
    oR, oL = rev_out(m, 11, [(4298,51),(4245,231),(4012,313)], [(3697,62),(3633,165),(3466,289)], 16373, 11307)
    L = 16373
    a = m.rd(0, 10)/2; m.wr(L, a)
    a = a*-3/16 - taps(m,L,[401,750,1054],1/16) + taps(m,L,[1222,1423,1731,1851,2138],1/8) \
        - taps(m,L,[2245,2432,1544,2710,2862,2035],1/4) + m.rd(3175,1)/2; m.wr(3175, a)
    a = a*3/32 + taps(m,L,[3110,3256,3558,5023,3878,4023],1/32) - taps(m,L,[4716,4246,4481,4838,3714],1/16) \
        + taps(m,L,[5118,5224,5410,5523,5748,6848],1/8) - taps(m,L,[6024,6212,7115],1/4) + m.rd(3172,1)/2; m.wr(3172, a)
    a = a*3/8 + taps(m,L,[6523,5826,7028,6435,7210,7428],1/8) - taps(m,L,[7725,7880,8023,9204,8436,8554,9502],1/4) \
        + m.rd(3169,1)/2; m.wr(3169, a)
    a = a*-3/4 - taps(m,L,[8874,9001,9160,8135,9438,8689,9754,9856,10035,10099],1/4) \
        + taps(m,L,[10274,10417,10567,10723,10804,11012,11243],1/2); m.wr(11, -a)
    return oL, oR

def p47(m, x):
    oR, oL = rev_out(m, 11, [(2298,51),(2245,131),(2112,213)], [(1897,62),(1833,105),(1726,189)], 16373, 11307)
    L = 16373
    m.wr(16383, -(x/2 + m.rd(L, 11307)/2))
    a = m.rd(16383, 9)/2; m.wr(L, a)
    a = taps(m,L,[1222,1423,1731,1851,3025,2138],1/8) - taps(m,L,[2245,2432,1544,2710,2862,2035],1/4) + m.rd(1535,1)/2; m.wr(1535,a)
    a = a*3/32 + taps(m,L,[3110,3256,3440,3558,5023,3878,4023],1/32) - taps(m,L,[4716,4246,4481,4545,4838,3714],1/16) \
        + taps(m,L,[5118,5224,5410,5523,5748,6848],1/8) - taps(m,L,[6024,6148,6212,7115],1/4) + m.rd(1532,1)/2; m.wr(1532,a)
    a = a*3/8 + taps(m,L,[6523,6771,5826,7028,6435,7210,7428],1/8) - taps(m,L,[7725,7880,8023,9204,8436,8554,9502],1/4) \
        + m.rd(1529,1)/2; m.wr(1529,a)
    a = a*-3/4 - taps(m,L,[8874,9001,9160,8135,9438,8689,9754,9856,10035,10099],1/4) \
        + taps(m,L,[10274,10417,10567,10723,10804,11012,11243],1/2); m.wr(11, a)
    return oL, oR

def p48(m, x):
    m.wr(0, x)
    oR, oL = rev_out(m, 11, [(2298,51),(2245,131),(2112,213)], [(1897,62),(1833,105),(1726,189)], 16364, 11298)
    L = 16364
    m.wr(1526, -m.rd(0, 3)); m.wr(16380, -m.rd(1526, 1300))
    m.wr(L, -(m.rd(L, 11298)*3/4 + m.rd(0, 0)/2))
    a = taps(m,L,[1213,2129],1/8) - taps(m,L,[2236,2853,2026],1/4) + m.rd(1535,1)/2; m.wr(1535,a)
    a = a*3/32 + taps(m,L,[3101,3549,5014,3869,4014],1/32) - taps(m,L,[4707,4237,4472,4536,4829,3705],1/16) \
        + taps(m,L,[5109,5215,5401,5514,5739,6839],1/8) - taps(m,L,[6015,6139,6203,7106],1/4) + m.rd(1532,1)/2; m.wr(1532,a)
    a = a*3/8 + taps(m,L,[6514,6762,5817,7019,6426,7201,7419],1/8) - taps(m,L,[7716,7871,8014,9195,8427,8545,9493],1/4) \
        + m.rd(1529,1)/2; m.wr(1529,a)
    a = a*-3/4 - taps(m,L,[8865,8992,9151,8126,9429,8680,9745,9847,10026,10090],1/4) \
        + taps(m,L,[10265,10408,10558,10714,10795,11003,11234],1/2); m.wr(11, a)
    return oL, oR

def run(fn, secs):
    m = Mem(); out = []
    n = int(secs*FS)
    for i in range(n):
        x = 1.0 if i == 0 else 0.0
        l, r = fn(m, x); out.append(l*l + r*r); m.p = (m.p + 1) & 0x3fff
    return out

def report(name, fn, secs):
    e = run(fn, secs)
    win = int(0.05*FS)
    env = []
    for i in range(0, len(e)-win, win):
        s = sum(e[i:i+win])/win
        env.append(10*math.log10(s) if s > 0 else -300)
    pk = max(range(len(env)), key=lambda i: env[i])
    first = next(i for i,v in enumerate(env) if v > -250)
    line = " ".join(f"{v:6.1f}" for v in env[::4][:60])
    # decay: time from peak to -30 dB below peak, x2 = RT60 estimate
    t30 = next((i for i in range(pk, len(env)) if env[i] < env[pk]-30), None)
    rt = (t30-pk)*0.05*2 if t30 else None
    print(f"{name}: first energy {first*50} ms, peak at {pk*50} ms ({env[pk]:.1f} dB), est RT60 from peak {rt}")
    print("  env every 200ms:", line)

if __name__ == "__main__":
    which = sys.argv[1:]
    progs = {"45":(p45,16),"46":(p46,3),"47":(p47,6),"48":(p48,16),"49":(p49,16)}
    for k in which: report(k, *progs[k])
