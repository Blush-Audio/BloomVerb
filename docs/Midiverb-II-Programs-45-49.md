# Alesis Midiverb II, Programs 40–49: how the Bloom and Reverse algorithms work

*Technical reference for the Blush Audio recreation. Compiled 2026-12-04.*

| # | Factory name | Family |
|---|---|---|
| 45 | Bloom 1, 8 Sec | Bloom |
| 46 | Reverse 500 Msec | Reverse (one-shot) |
| 47 | Reverse Regen. 2 Sec | Reverse with regeneration |
| 48 | Reverse Regen. 8 Sec | Reverse with regeneration |
| 49 | Bloom 2, 7 Sec | Bloom |

Programs 40–44 are one-shot reverses: Reverse 400, 450, 250, 200 and 150 Msec. See section 6.

---

## 0. Where this information comes from (read first)

Alesis never published how these programs work internally. The owner's manual only describes the sound: Bloom has "an envelope that rises (blooms) to a rich and highly diffuse reverb with a smooth decay". Everything below comes from three sources:

1. **Reverse-engineered program data.** thement's [`midiverb_emulator`](https://github.com/thement/midiverb_emulator) (GPL-3) disassembles and decompiles the Midiverb II ROM microcode into C. All delay lengths, tap positions and coefficients in this document were read from its `decompiled-midiverb2.h`, and the machine semantics from its `dasp16.h`. **This document does not reproduce that code.** It restates the data as tables and equations. Our plugin's DSP must be written independently, and the emulator should only be used as an offline test oracle (see the project plan).
2. **Hardware facts** come from the emulator's README and CLI, and from Eric Brombaugh's Midiverb (I) reverse-engineering slides ([emeb/MIDIVerb_RE](https://github.com/emeb/MIDIVerb_RE)), which give the 23.4375 kHz sample rate.
3. **My own analysis.** The transfer functions, explanations and envelope measurements in this document come from a floating-point model of the topologies (`Tools/ir_model.py`; run `python3 Tools/ir_model.py 45 46`). The measurements are *model* results, not recordings of hardware.

Things that are **not known** or are approximate:
- the analogue anti-alias, reconstruction and any pre-/de-emphasis filters (the emulator doesn't model them);
- the exact converter behaviour;
- the exact instruction-level arithmetic: the decompiled C we match differs from the ROM-level machine by up to 1 LSB per operation (see §1.3).

---

## 1. The platform: Keith Barr's DASP16

### 1.1 Machine summary

| Property | Value |
|---|---|
| Sample rate | **31 250 Hz** (16 MHz crystal / 512; period 32 µs; 1 ms = 31.25 samples). The plugin uses this; see `Midiverb-II-Hardware-IO.md` §1. **Note:** the ms figures in sections 3–5 were written for 23 437.5 Hz, the first Midiverb's rate. Multiply them by **0.75** for the Midiverb II. Section 6 uses 31 250 Hz. |
| Delay memory (DRAM) | **16 384 words × 16-bit** signed, one circular buffer |
| Program | 128 instructions per sample, executed every sample, no branches |
| Input | mono, effectively **13-bit** (16-bit value shifted right 3) |
| Output | stereo, 13-bit, latched at fixed instruction slots |
| Arithmetic | one 16-bit accumulator, no multiplier, no saturation (wraps) |
| Modulation | LFO by patching instruction address offsets (not used by 45–49) |

### 1.2 Addressing: how "delay lines" exist

There is a single memory pointer `ptr` that **increments by one every sample**. Every memory access has a fixed address offset `a`, and the physical address is `(ptr + a) mod 16384`. If a value is written at offset `w` and later read at offset `w − r`, the read returns the value written **r samples ago**. So a "delay line" is just a region of memory: written at `w`, read at `w − r`. That gives a delay of `r` samples. Every line in a program is a slice of the same 16K ring. The programs below use almost all of it.

Two consequences matter for an exact implementation:
- A read with `r = 0` that happens *after* the write in the same sample returns the value just written (zero delay). If it happens *before* the write, it returns stale data from one full wrap earlier.
- Regions must not overlap unexpectedly. Copying the original memory layout (the write addresses) is the safest way to get identical behaviour, including when the program is switched without clearing memory.

### 1.3 The four operations

Every instruction does exactly one memory access and one accumulator update. In my notation, `half(x)` means x/2 truncated toward zero, which is how the hardware rounds.

| Op | Effect |
|---|---|
| **load-half** | `acc = half(mem)` |
| **add-half** | `acc = acc + half(mem)` |
| **store** | `mem = acc`, then `acc = acc + half(acc)` (×1.5) |
| **store-inverted** | `mem = NOT acc` (bitwise NOT, i.e. **−acc − 1**), then `acc = half(NOT acc)` |

Every coefficient therefore comes from combining halves:
- adding the same address twice gives ×1;
- a store gives ×1.5;
- an inverted store followed by more halves gives −½, −¼, and so on.

That is why every gain in these programs is a ratio such as ½, ¼, ⅛, 1/16, 1/32, ¾, 3/2, 9/8 or 9/4. It is also why the classic Alesis all-pass has a coefficient of exactly **0.5**.

Three instruction slots are special. Slot 0 writes the input sample to memory, and slots 0x60 and 0x70 latch the left and right outputs. At those three slots the accumulator is not updated. The outputs are therefore captured **mid-program**: in the Bloom programs they are read from lines that were written one sample earlier.

> **The decompiled C is not instruction-exact (checked 2026-12-06).** The emulator's microcode interpreter (`dasp16.h`) defines the operations as follows (x is the value stored or read):
> - every "half" is `(x >> 1) + (x < 0)`. That equals truncation toward zero for odd negatives, but gives x/2 + 1 for even negatives (for example, −4 → −1);
> - an inverted store writes `~acc`, which is **−acc − 1**;
> - a ×1 term is two separate half-reads, so for an odd x it gives x − 1, not x.
>
> The decompiled C, which our Hardware engine matches bit for bit, simplifies all of this algebraically: it uses `-Acc`, C division, and single terms such as `LINE*3/4` or `+LINE`. So each operation can differ by up to 1 LSB from the ROM-level machine, about −72 dB relative to 13-bit full scale. In feedback these differences don't cancel: they can shift the noise floor, add a small DC bias, or create low-level limit cycles in decaying tails. The emulator's own tests accept up to 10 % waveform difference between its decompiled and ROM-emulated outputs.
>
> **Settling it needs the ROM image** (`midiverb2.rom`, a 32 KB EPROM; programs are 256 bytes each from offset 0x1C00). It isn't in the emulator's repo. Many of the decompiled expressions can't be uniquely turned back into instruction sequences, so the instruction-level programs can't be rebuilt without it. With a dump: run the emulator's interpreter on it as the oracle, read the exact instruction streams for programs 40–49, and re-implement the Hardware engine at instruction level. Licensing: the same questions as the tap data.

### 1.4 I/O scaling

- The 16-bit input is shifted right 3 bits, so it is 13-bit.
- The outputs are shifted left 3 bits and **clipped** to 16-bit. Some programs (the Reverse ones, with their 9/4 gain) can clip here.
- Wet/dry mixing happens in the analogue domain on the hardware.

---

## 2. Common building block: the ½-coefficient all-pass

All five programs use the same inverting all-pass stage, with delay `M` and g = ½. Here `u` is the input, `v` the node value, and `y` the output:

```
v[n] = u[n] − ½·v[n−M]            (the line stores −v)
y[n] = −½·v[n] − v[n−M]

S_M(z) = Y/U = −(½ + z^−M) / (1 + ½·z^−M)      |S_M(e^jω)| = 1
```

So each stage is a Schroeder all-pass with g = ½ and a polarity inversion. In a chain, the next stage's `+½·line` term is added into the same accumulator pass, so a chain costs about 4 instructions per stage.

Its group delay swings between **M/3** (where z^−M = 1) and **3M** (where z^−M = −1), and averages M. That dispersion is the key to Bloom.

---

## 3. Bloom (programs 45 and 49)

### 3.1 Block diagram

```
            pre-delay P                 feedback filter F(z)
 x ──► z^−P ──► ½·(1-pole LP) ──┐       ┌─── ×(−¼) ◄── 1-pole LP ◄──┐
                                ▼       ▼                            │
                              (+) ◄── ×1.5                           │
                                │                                    │
                                ▼                                    │
               ┌──────────── 15 × all-pass, g=½ ──────────────┐      │
               │ 13 83 116 239 339 481 555 823 999 1100       │      │
               │ 1347 1563 1841 2001 2083   (Σ 13 583 smp)    │      │
               └──────────────────────────────┬───────────────┘      │
                                              ▼                      │
                                        r[n] (loop node, "line 1") ──┘ (z^−1)
                                              │
                         ┌────────────────────┴────────────────────┐
                         ▼                                         ▼
               3 × AP (147, 43, 55)                      3 × AP (249, 48, 21)
                         │ z^−1, invert                            │ z^−1, invert
                         ▼                                         ▼
                      RIGHT                                      LEFT
```

### 3.2 Per-sample recurrence (one sample = one run of the program)

1. **Input conditioning (line 5).** `s5[n] = ½·s5[n−1] + ½·x[n−P]`. This is a one-pole low-pass with DC gain 1 and −9.5 dB at Nyquist (gain ⅓).
   - **P = 1 for Bloom 1 (45).**
   - **P = 2000 for Bloom 2 (49)**, which adds a pre-delay of 85.3 ms.
2. **Feedback conditioning (line 2).** `s2[n] = ½·s2[n−1] − ¼·r[n−1]`.
3. **Chain input.** `u[n] = 1.5·s2[n] + s5[n−1]`.
   - The feedback path is therefore F(z) = −⅜·z^−1 / (1 − ½·z^−1). It has a DC gain of **−0.75** and a Nyquist gain of **−0.25**: low frequencies are fed back strongly, and highs are damped.
   - The input path is G(z) = ½·z^−(P+1) / (1 − ½·z^−1).
4. **Diffusion/dispersion chain.** u passes through 15 series stages S_M with M = 13, 83, 116, 239, 339, 481, 555, 823, 999, 1100, 1347, 1563, 1841, 2001, 2083.
5. **Loop node.** The chain output is negated and stored as `r[n]` (line 1). Since (−1)^15 · (−1) = +1, `r = A(z)·u`, where `A` is the product of the non-inverting forms `(½+z^−M)/(1+½z^−M)`.
6. **Right output:** `r → S_147 → S_43 → S_55`, stored inverted, and read **one sample later**, inverted.
7. **Left output:** `r → S_249 → S_48 → S_21`, handled the same way.

   The left and right chains are different, short all-pass decorrelators, which give the stereo image. With the inversions, each output equals `z^−1 · (−A_out(z)) · r`.

### 3.3 Delay table

| Stage | M (samples) | ms | 45 write addr | 49 write addr |
|---|---|---|---|---|
| AP 1 | 13 | 0.55 | 16381 | 14382 |
| AP 2 | 83 | 3.54 | 16366 | 14367 |
| AP 3 | 116 | 4.95 | 16281 | 14282 |
| AP 4 | 239 | 10.20 | 16163 | 14164 |
| AP 5 | 339 | 14.46 | 15922 | 13923 |
| AP 6 | 481 | 20.52 | 15581 | 13582 |
| AP 7 | 555 | 23.68 | 15098 | 13099 |
| AP 8 | 823 | 35.11 | 14541 | 12542 |
| AP 9 | 999 | 42.62 | 13716 | 11717 |
| AP 10 | 1100 | 46.93 | 12715 | 10716 |
| AP 11 | 1347 | 57.47 | 11613 | 9614 |
| AP 12 | 1563 | 66.69 | 10264 | 8265 |
| AP 13 | 1841 | 78.55 | 8699 | 6700 |
| AP 14 | 2001 | 85.38 | 6856 | 4857 |
| AP 15 | 2083 | 88.87 | 4853 | 2854 |
| **Σ loop** | **13 583** | **579.5** | | |
| R out APs | 147, 43, 55 | 6.27, 1.83, 2.35 | 2666, 2768, 2723 | 667, 769, 724 |
| L out APs | 249, 48, 21 | 10.62, 2.05, 0.90 | 2444, 2494, 2517 | 445, 495, 518 |
| Line 5 / 2 / 4(R) / 3(L) | 1 | | 2193 / 2184 / 2190 / 2187 | 194 / 185 / 191 / 188 |
| Loop node (line 1) | 0–1 | | 11 | 11 |
| Input pre-delay P | 1 / 2000 | 0.04 / 85.3 | — | — |

**45 vs 49.** All delay lengths and coefficients are identical. Bloom 2 moves the memory layout down by 1999 words to make room for the 2000-sample input pre-delay. That pre-delay is the only signal-path difference. The different factory decay labels (8 s / 7 s) don't come from any coefficient difference.

### 3.4 Why it "blooms"

Write each all-pass impulse response as a direct term **½** plus echoes at kM with weight **¾·(−½)^(k−1)**. An impulse through the 15-stage chain then reaches the output by many paths, one for each combination of choices, one choice per stage:
- The **zero-delay path** takes the direct term at every stage, so its gain is ½^15 ≈ **−90 dB**. The model shows the first 50 ms at about −92 dB.
- The **strongest paths** take one echo at most stages (¾ > ½). Their delays cluster around **ΣM ≈ 580 ms**.

The output therefore **swells smoothly for about half a second**, as the number and weight of arriving paths grows combinatorially, and then peaks. The memory layout, with long co-prime delays, keeps that build-up dense rather than echoey.

The feedback loop sends that whole bloom back through the chain every ~0.58 s, with a gain of −0.75 at low frequencies and −0.25 at high frequencies. Each pass is smeared further, so the tail decays smoothly and darkens. There is **no modulation** anywhere. Valhalla DSP notes that the Bloom algorithms avoided modulated delays, probably because of hardware cost.

### 3.5 Model measurements (unit impulse, L²+R² energy, 50 ms windows, dB re full scale)

| t (ms) | 0 | 100 | 200 | 300 | 400 | 500 | 600 | 1000 | 2000 | 4000 | 8000 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **45** | −92 | −69 | −56 | −48 | −44 | **−41** | −41 | −48 | −54 | −64 | −80 |
| **49** | — | −87 | −66 | −55 | −47 | −43 | **−41** | −47 | −53 | −63 | −79 |

- The peak arrives at about **0.5–0.55 s (45)** and **0.6–0.65 s (49)**, so 49 is shifted by its 85 ms pre-delay.
- The broadband decay after the peak is about 5 dB/s, so the model's RT60 is roughly 11 s for a white impulse.
- Low frequencies ring longest (loop gain 0.75 per pass) and highs die faster (0.25 per pass). The factory "8 s / 7 s" figures are presumably perceptual or mid-band.

---

## 4. Reverse family (programs 46, 47, 48)

### 4.1 Principle

A real reverse reverb needs future samples. These programs fake it with a **long tapped delay line** of about 482 ms (around 50 taps). The tap weights grow with delay, so the weight of a sound ramps *up* over the window, and its loudest copy (×9/8) arrives at the very end, after which the sound stops. The result is the classic "swell then cut" reverse envelope.

The taps are summed through a chain of four accumulators, each with its own one-pole leak, and then diffused into stereo by two short all-pass chains. Programs 47 and 48 also feed the end of the line back to its start (**regeneration**), so the reverse swell repeats every ~0.48 s with decaying level.

### 4.2 Shared structure (per sample)

```
 x ──► [pre-delay / regen] ──► long line T (≈11 300 samples)
                                  │ ~50 sparse taps, weights ±1/32 … ±½
                                  ▼
       Stage A ─×k─► Stage B ─×3/32─► Stage C ─×3/8─► Stage D ─×(−3/4)─► s1 (line "11")
       (each A–C: acc = k·prev + Σ taps + ½·own[n−1]  → one-pole leak, DC gain 2)
                                                                           │ z^−2, ×½
                              ┌────────────────────────────────────────────┴───────┐
                              ▼                                                    ▼
                    3 × AP (R chain)                                       3 × AP (L chain)
                              │ last stage scaled 9/4,                             │
                              │ plus 9/4 × end tap T_end                           │
                              ▼                                                    ▼
                RIGHT = −9/4·(AP_R(½·s1[n−2]) + T_end)            LEFT = same with AP_L
```

- **Stage A** writes `sA[n] = k_A·(line head) + Σ_A taps + ½·sA[n−1]`.
- **Stage B** writes `sB[n] = (3/32)·sA[n] + Σ_B taps + ½·sB[n−1]`.
- **Stage C** writes `sC[n] = (3/8)·sB[n] + Σ_C taps + ½·sC[n−1]`.
- **Stage D** computes `d[n] = −(3/4)·sC[n] + Σ_D taps` (no leak), which is stored as `s1` (negated in 46, positive in 47/48).
- **Approximate DC weight of each group at s1:** A ≈ ×0.21, B ≈ ×1.1, C ≈ ×1.5, D ≈ ×1. Combined with each group's own tap weights, this produces the rising envelope: group D's ½-weight taps sit at the very end of the window.
- **Outputs.** The R and L chains take `½·s1[n−2]` through two normal ½-all-passes. The third stage's output is scaled by 9/4, and 9/4 × the **end tap** is added. Each output is the negation of that sum and is latched in the same sample.
- **Polarity.** The tap signs alternate deliberately. That breaks up periodic colouration and makes the sum noise-like, i.e. "diffuse".

### 4.3 Output all-pass chains

| Program | R chain M (write addr) | L chain M (write addr) | End tap (line write, r) |
|---|---|---|---|
| 46 | 51 (4298), 231 (4245), 313 (4012) | 62 (3697), 165 (3633), 289 (3466) | line @16373, r = 11307 |
| 47 | 51 (2298), 131 (2245), 213 (2112) | 62 (1897), 105 (1833), 189 (1726) | line @16373, r = 11307 |
| 48 | 51 (2298), 131 (2245), 213 (2112) | 62 (1897), 105 (1833), 189 (1726) | line @16364, r = 11298 |

### 4.4 Input / regeneration paths

**46 Reverse 500 ms (no regeneration)**
- Input is written to line 0, copied inverted to a line at 3166, and read back **2000 samples later**. It is re-inverted into the line-0 slot, so the program's "input" is `x[n−2000]` (85.3 ms pre-delay).
- The long line (write 16373) is fed with `½·x[n−2010]`.
- So the end tap at 11307 gives `−9/8·x[n−13317]`. The swell runs from about **86 ms to 568 ms** after the input, then cuts off.

**47 Reverse Regen 2 s**
- The input is used directly, with no pre-delay.
- A node at write 16383 stores `−½·(x[n] + T_end[n])`, and the long line (write 16373) takes that node delayed 9 samples, ×½.
- Net long-line recursion: `L[n] = −¼·x[n−9] − ¼·L[n−11316]`. That is a regeneration gain of **−¼ (−12 dB) every 482.8 ms**, or about 25 dB/s, so **≈ 2.4 s to −60 dB**.

**48 Reverse Regen 8 s**
- The long line (write 16364) stores `L[n] = −(½·x[n] + ¾·L[n−11298])`. That is a regeneration gain of **−¾ (−2.5 dB) every 482.0 ms**, or about 5.2 dB/s, so **≈ 11 s to −60 dB**.
- The program also copies the input through a 1300-sample delay (line @1526) into a slot at 16380. By my address analysis, that slot is overwritten by the next input write before anything reads it, so it **looks like an unused (dead) store**. Confirm this against the ROM emulator before dropping it.

### 4.5 Tap tables

**Notation:**
- Offsets are in samples, measured back from the long line's write head.
- 46 and 47 use the same offsets, measured on the 16373 line.
- 48's offsets are mostly the 46/47 ones minus 9, because its line has no 9-sample feed delay.
- Weight `+⅛` means `+tap/8`.
- "head" is the sample just written to the long line.

**Program 46** (16373 line):

| Stage | carry-in | +1/32 | −1/16 | +1/8 | −1/4 | +1/2 | leak |
|---|---|---|---|---|---|---|---|
| A (→ line 3175) | head × (−3/16) | — | 401, 750, 1054 | 1222, 1423, 1731, 1851, 2138 | 1544, 2035, 2245, 2432, 2710, 2862 | — | ½ |
| B (→ 3172) | A × 3/32 | 3110, 3256, 3558, 3878, 4023, 5023 | 3714, 4246, 4481, 4716, 4838 | 5118, 5224, 5410, 5523, 5748, 6848 | 6024, 6212, 7115 | — | ½ |
| C (→ 3169) | B × 3/8 | — | — | 5826, 6435, 6523, 7028, 7210, 7428 | 7725, 7880, 8023, 8436, 8554, 9204, 9502 | — | ½ |
| D (→ s1, stored negated) | C × (−3/4) | — | — | — | 8135, 8689, 8874, 9001, 9160, 9438, 9754, 9856, 10035, 10099 | 10274, 10417, 10567, 10723, 10804, 11012, 11243 | — |

**Program 47** (16373 line). This has the same layout as 46, with these differences:
- Stage A has no head term and no −1/16 taps (401, 750, 1054). It has an extra +⅛ tap at **3025**.
- Stage B has extra taps at **3440** (+1/32), **4545** (−1/16) and **6148** (−¼).
- Stage C has an extra +⅛ tap at **6771**.
- Stage D is identical, and s1 is stored positive.
- Leak lines are at 1535 (A), 1532 (B) and 1529 (C).

**Program 48** (16364 line). Leak lines are at 1535, 1532 and 1529, and s1 is stored positive.

| Stage | carry-in | +1/32 | −1/16 | +1/8 | −1/4 | +1/2 |
|---|---|---|---|---|---|---|
| A | — | — | — | 1213, 2129 | 2026, 2236, 2853 | — |
| B | A × 3/32 | 3101, 3549, 3869, 4014, 5014 | 3705, 4237, 4472, 4536, 4707, 4829 | 5109, 5215, 5401, 5514, 5739, 6839 | 6015, 6139, 6203, 7106 | — |
| C | B × 3/8 | — | — | 5817, 6426, 6514, 6762, 7019, 7201, 7419 | 7716, 7871, 8014, 8427, 8545, 9195, 9493 | — |
| D | C × (−3/4) | — | — | — | 8126, 8680, 8865, 8992, 9151, 9429, 9745, 9847, 10026, 10090 | 10265, 10408, 10558, 10714, 10795, 11003, 11234 |

48's stage A is much sparser than 46/47's, and it has no 3256 tap in stage B. Its regenerating line adds the density back over successive passes.

### 4.6 Model measurements (unit impulse, 50 ms windows, dB)

| t (ms) | 50 | 150 | 250 | 350 | 450 | 550 | 600 | 700 |
|---|---|---|---|---|---|---|---|---|
| **46** | −76 | −62 | −58 | −44 | −37 | **−25** | −45 | −91 |

- **46:** a ~50 dB rise over ~0.5 s, then a hard cut. The residue after 568 ms is only the all-pass tails, which fall about 20 dB per 50 ms.
- **47:** swell peaks at 0.45, 0.95, 1.4 and 1.9 s, reaching −31, −44, −56 and −67 dB. That is about 12 dB per repeat.
- **48:** swell peaks at 0.45, 0.95, 1.4 and 1.9 s, reaching −25, −28, −30 and −33 dB. That is about 2.5–3 dB per repeat, and the peaks continue for more than 10 s.

---

## 5. Notes for a faithful implementation

1. **Run the core at 31 250 Hz** (not the first Midiverb's 23 437.5 Hz). All character (delay times, the ~15 kHz bandwidth) comes from it. Resample at the host boundary.
2. **Integer semantics.**
   - Each `half` truncates toward zero.
   - Values wrap (do not saturate) at 16 bits when stored.
   - Input is shifted right 3; output is shifted left 3 and clipped.
   - Verify the bitwise-NOT detail of inverted stores against the ROM emulator.
3. **Order of operations matters.**
   - Reads at `r = 0` versus `r = 1` depend on whether the write already happened in that sample.
   - The Bloom outputs are latched at the start of the sample from lines written in the previous sample.
   - Reproduce the program's sequence, not just its transfer function.
4. **Memory layout.** Using the original write addresses in one 16K ring reproduces any aliasing exactly. It also gives authentic garbage when the program is switched without clearing memory.
5. **Not modelled by anyone yet:** the analogue input and output filters, and any emphasis. They need measurements of a real unit. The plugin's "converter LPF" is an approximation.

## 6. One-shot reverses (programs 40–44)

*Added 2026-12-05. Same sources and caveats as section 0. The Hardware engine matches the decompiled programs bit-for-bit: 0 differing samples in 600 000 per program, using a mix of noise, impulses, full-scale square waves and silence.*

| # | Factory name | Topology | End tap (samples → ms) | Model peak (50 ms windows) |
|---|---|---|---|---|
| 40 | Reverse 400 Msec | four-stage (section 4), direct head | 11 316 → 362 | 350–400 ms |
| 41 | Reverse 450 Msec | single-stage | 14 000 → 448 | 400–450 ms |
| 42 | Reverse 250 Msec | single-stage | 11 718 → 375 | 350–400 ms |
| 43 | Reverse 200 Msec | single-stage, inverted | 9 375 → 300 | 300–350 ms |
| 44 | Reverse 150 Msec | single-stage, inverted | 7 031 → 225 | 200–250 ms |

*Times at 31 250 Hz.*

**The factory names are only loosely tied to the swell length.** At 31 250 Hz, 41 "450 ms" ends at 448 ms. But 42–44 swell for 1.5× their names (375/300/225 ms against 250/200/150), and 40 for 0.9×. The names may describe the perceived reverse "size" rather than the window. Either way, the data is authoritative.

### 6.1 Program 40 (four-stage)

- Same structure as program 47 (section 4.2): the same output chains (2298/2245/2112 and 1897/1833/1726), stages A–D with leaks at 1535/1532/1529, carries 3/32, 3/8 and −3/4, and `s1` stored positive.
- **Head:** `L[n] = ½·x[n]`, written at 16382. There is no pre-delay and no regeneration.
- **Taps:** almost all are 47's taps + 9 (the line sits 9 words later), plus one extra −1/16 tap at 231. The table is in `Source/dsp/ReverseProgram.h`.

### 6.2 Programs 41–44 (single-stage)

```
 x ──► slot 0 = the long line itself (no ½ scaling)
          │ 45–80 taps at ±1/32 … ±½ (groups of 1/32, −1/16, 1/8, −1/4, 1/2)
          ▼
   s1[n] = ± ( [41 only: 3/32 · left-chain acc] + Σ taps )          (stored at "11")
          │ z^−2, ×½
   ┌──────┴────────────────────────────────┐
   ▼                                       ▼
 3 × AP (R: 21, 53, 173)             3 × AP (L: 32, 75, 133)
   │ + x[n − T_end] at full level          │ + x[n − T_end]
   ▼                                       ▼
 RIGHT = ±acc_R                         LEFT = ±acc_L
```

- A single accumulator sums all the taps. There are no leaks or carries between stages.
- **Program 41 only:** the tap sum starts from 3/32 of the left chain's final accumulator, which is still in the accumulator from the previous instruction. It is a small feedback path from the output back into `s1`.
- **Inversion:** programs 43 and 44 negate both outputs and the stored `s1`; 41 and 42 do not.
- **Output chains:** both use the standard ½ all-pass (section 2). The last stage's output is added to the full-level end tap with no 9/4 scaling (unlike section 4).
- **Chain write addresses:** R 2298/2275/2220; L 2045/2011/1934.
- **Tap tables:** `Source/dsp/ShortReverseProgram.h`.

## 7. Sources

- thement, *midiverb_emulator*: DASP µ-code emulator, decompiler, decompiled Midiverb II programs (GPL-3). https://github.com/thement/midiverb_emulator
- Eric Brombaugh, *MIDIVerb_RE*: Midiverb (I) reverse engineering, sample rate and architecture slides. https://github.com/emeb/MIDIVerb_RE
- Valhalla DSP, "ValhallaShimmer Tips and Tricks: Bloom". https://valhalladsp.com/valhallashimmer-tips-and-tricks-bloom/
- *Sound On Sound* / Muzines, Alesis Midiverb II review. https://www.muzines.co.uk/articles/alesis-midiverb-ii/2475
- Temecula DSP, MDV-II manual (DASP-16 overview). https://temecula-dsp.s3.us-west-1.amazonaws.com/docs/mdv-ii_manual.pdf
- KVR forum discussion of Keith Barr's ASIC designs. https://www.kvraudio.com/forum/viewtopic.php?p=5584384
