# Alesis Midiverb II: converters, analogue filters and sample rate

*Research note on the Midiverb II's converters, clock and analogue circuits. Compiled 2026-12-05.*

## 0. Sources and confidence

- **Schematics:** "SCHEMATIC, MV2", 2 sheets, P/N 9-50-1003 rev 1, scanned and posted to archive.org in 2024 ([alesis-midiverb-ii](https://archive.org/details/alesis-midiverb-ii)). I read the small "Midiverb II schematics.pdf" (about 300 dpi, 1-bit). Most values are legible, but some are not; they are marked **?** below. The item also has a 179 MB set of original scans, which should settle the unreadable values.
- **Owner's manual:** "16 bit linear PCM processing system … 15kHz bandwidth" (archive.org OCR).
- **Spec listings** (Vintage Digital, and the same family spec for the Midiverb III): 16-bit, **31.25 kHz** sampling, 16 Hz–15 kHz, 85 dB dynamic range.
- **Repair notes** (amsynths.co.uk, anlage-e.de): a 16 MHz oscillator for the DSP; LF347 / TL084-family op-amps.
- **My analysis:** the frequency responses below are nodal simulations of the legible part values, using ideal op-amps. They are model results, not measurements.

## 1. The sample rate is almost certainly 31.25 kHz, not 23.4375 kHz

Our engine, like `midiverb_emulator`, originally ran at 23 437.5 Hz. It now runs at 31 250 Hz. That figure comes from Eric Brombaugh's reverse-engineering of the **first** Midiverb, not the Midiverb II. Four independent pieces of evidence point to **31 250 Hz** for the II:

| Evidence | 23 437.5 Hz | 31 250 Hz |
|---|---|---|
| **DSP clock.** Sheet 1 shows a 16 MHz crystal, ÷2 by a '74 flip-flop, giving 8 MHz to the DASP-16. At 128 instructions per sample that is 16 MHz / 512 (12 MHz / 512 would give 23 437.5). | ✗ | ✓ |
| **Published spec:** "Sampling Frequency: 31.25 kHz". | ✗ | ✓ |
| **Manual / spec bandwidth:** 15 kHz. This is impossible below a 30 kHz sample rate. | ✗ (Nyquist 11.7 kHz) | ✓ (Nyquist 15.6 kHz) |
| **Output filter** (section 3): flat to about 15 kHz, steep above 16 kHz. At 23.4 kHz it would pass the 12–16 kHz images. | ✗ | ✓ |
| **Program names:** program 41's end tap is 14 000 samples. | 597 ms | **448 ms** ("Reverse 450 ms") |

**What changes if we switch:**
- **Delay times:** every delay, swell and decay time becomes **25 % shorter**. Bloom 1's loop drops from about 0.58 s to about 0.44 s, and the reverse windows from about 482 ms to about 362 ms.
- **Bandwidth:** this rises from about 11 kHz to about 15 kHz.
- **Bit-exactness:** this is unaffected, because the DSP runs in samples and the rate is just one constant (`kCoreSampleRate` in `DaspCore.h`).
- **The pedal:** the Daisy firmware compiles the same DSP, so its core would run 33 % more ticks per second. Its CPU headroom needs checking.

## 2. Converters

- **One PCM-54** (Burr-Brown 16-bit DAC) is wired directly to the DASP-16 data bus (sheet 2). There is no separate ADC chip.
- **Outputs:** the DAC output feeds a CMOS analogue switch (U6) through 1.0 kΩ. The switch steers it to a **sample-and-hold per output channel**: a 1000 pF hold cap buffered by a U5 follower. So the outputs are **zero-order-hold**, time-multiplexed from one DAC.
- **Input:** the anti-alias chain feeds U6 through 220 Ω into a 2200 pF hold cap. Next to the DAC there is a comparator stage and a transistor pair. This looks like a **successive-approximation ADC built around the same PCM-54**, which is consistent with the reduced (about 13-bit) input resolution seen in the program code. *Inferred from the topology; I have not traced this in full.*

## 3. Output reconstruction filter (per channel; legible)

Signal path, from DAC to jack:

```
PCM-54 ─1.0k─ U6 switch ─┬─ 1000pF hold ── U5 follower
                          ─ 470Ω ─┬─ 0.047µF to ground                 (1st-order RC)
                                  └─ Sallen-Key LPF, unity gain:
                                       R = 6.8k, 6.8k;  C_fb = 6800pF, C_gnd = 330pF
                                  ─ Sallen-Key LPF, unity gain:
                                       R = 2.4k, 3.3k;  C_fb = 6800pF, C_gnd = ? (unlabelled on the original drawing)
                                  ─ output stage / jacks
```

That is a **5th-order low-pass** (1 + 2 + 2 poles) after a zero-order hold. The second-order sections are high-Q (Q ≈ 2.3 for the first), which suggests an elliptic- or Chebyshev-style design aimed just under 15.6 kHz.

Simulated magnitude of the analogue part (dB), for three guesses of the unknown capacitor:

| C_gnd (2nd SK) | 1k | 5k | 8k | 10k | 12k | 14k | 15k | 16k | 20k | 25k |
|---|---|---|---|---|---|---|---|---|---|---|
| 330 pF | 0.0 | −0.7 | −0.9 | −0.5 | +0.4 | +1.1 | +0.8 | +0.1 | −5.9 | −12.0 |
| 1000 pF | 0.0 | −0.5 | −0.4 | +0.2 | +1.3 | +2.2 | +2.1 | +1.3 | −5.6 | −15.5 |
| 2200 pF | 0.0 | −0.6 | −0.7 | −0.6 | −0.4 | −1.0 | −1.9 | −3.5 | −13.4 | −24.8 |

- **Sample-and-hold droop:** −0.4 dB at 5 kHz, −1.5 dB at 10 kHz and −3.6 dB at 15 kHz, all at 31.25 kHz.
- **Treble lift:** the filter's lift of about +1–2 dB at 12–15 kHz (330 or 1000 pF cases) looks like deliberate **droop compensation**.
- **Overall:** the net response is roughly flat to about 13 kHz, about −2 to −3 dB at 15 kHz, then falls steeply. That matches the "16 Hz–15 kHz" spec.

**The unlabelled capacitor (checked 2026-12-05).** The high-resolution scans show that this capacitor is **unlabelled on the original drawing** itself, on both channels. It isn't lost to scan quality. It has to be inferred:
- **Best guess: 1000 pF.** It gives the flattest net response, including the hold stage's droop: about 1.4 dB variation from 0 to 14 kHz, −3 dB at about 16 kHz.
- 1000 pF is also a standard value already used on this board (the output hold capacitors).

| C_gnd | Net dB at 5k / 10k / 13k / 14k / 15k / 16k / 20k | Variation 0–14k | −3 dB point |
|---|---|---|---|
| 330 pF | −1.1 / −2.0 / −1.8 / −2.0 / −2.7 / −4.1 / −12.8 | 2.0 dB | 15.3 kHz |
| 680 pF | −1.0 / −1.5 / −1.0 / −1.2 / −1.7 / −3.0 / −11.4 | 1.6 dB | 16.0 kHz |
| **1000 pF** | −0.9 / −1.3 / −0.8 / −0.9 / −1.5 / −2.9 / −12.5 | **1.4 dB** | **16.1 kHz** |
| 1200 pF | −0.9 / −1.2 / −0.8 / −1.0 / −1.8 / −3.3 / −13.9 | 1.3 dB | 15.8 kHz |
| 2200 pF | −0.9 / −2.1 / −3.2 / −4.0 / −5.5 / −7.7 / −20.4 | 4.0 dB | 12.7 kHz |

The broad −1 dB around 5–10 kHz comes from the 470 Ω / 0.047 µF real pole at about 7.3 kHz. The combined RC + first Sallen-Key block has a real pole at 7.26 kHz and a pole pair at 15.56 kHz with Q 2.13.

## 4. Input anti-alias filter (values legible in the high-resolution scans)

*Updated 2026-12-05 from the archive.org page scans (`alesis midiverb II_jp2.zip`, page 0008, about 600 dpi).*

```
from input mixing ─30k─ A ─┬─ 1000pF ─ C ─┬─ 1.0k ─ out1          op-amp: C and B inputs
                           │              └─ 470Ω ─ 0.022µF ─ gnd
                           └─ 30k ─ B ─┬─ 0.047µF ─ gnd
                                       ├─ 510k ─ D (4.7µF to gnd; D ─ 510k ─ DASP-16 pin: DC servo)
                                       └─ 4.7MΩ ─ −12V  (DC bias)
out1 ─ Sallen-Key LPF: R = 10k, 10k; C_fb = 4700pF; C_gnd = 330pF   → f0 12.8 kHz, Q 1.89
     ─ Sallen-Key LPF: R = 1.5k, 1.5k; C_fb = "01" (read as 0.1µF); C_gnd = 470pF → f0 15.5 kHz, Q 7.3
     ─ 220Ω ─ U6 switch ─ 2200pF input hold capacitor ─ U4 buffer ─ 470Ω ─ converter comparator
```

- **All resistor and capacitor values are now legible.** The one ambiguity is the second Sallen-Key's feedback capacitor, printed "01" with no visible decimal point.
  - **Read as 0.1 µF**, it gives f0 15.5 kHz with Q ≈ 7.3: a very sharp peak right at the band edge.
  - **Read as 0.01 µF**, f0 would be 49 kHz and the stage would do almost nothing, which makes it an unlikely design choice.
  - **0.1 µF is therefore the better reading.**
- **Several parts are tuned to about 15.4 kHz:** 470 Ω × 0.022 µF = 15.39 kHz, and the 1.5 k / 0.1 µF section sits at 15.5 kHz. That points to an **elliptic-style design**: a high-Q pole pair at the band edge plus transmission zeros from the first stage, giving a very steep cut just below the 15.6 kHz Nyquist.
- **The first stage as drawn can't be right; it is modelled by a best fit (resolved 2026-12-06).**
  - **Wiring confirmed on two copies.** Page 0007 is a separate photocopy of the same sheet (mirrored), with identical values and connections. Node D goes through 510 kΩ to a DASP-16 pin (bare numbers on this drawing are kΩ; an "R" suffix means ohms), so the 510k / 4.7 µF / 4.7M network is a slow, DSP-driven DC offset servo, not part of the audio path. The diagram above should read **510k**, not 510 Ω.
  - **Nodal simulation of the drawn values** (ideal op-amp; the result doesn't depend on which input is + because the feedback reaches both): about −25 dB across the audio band, because 30k with 0.047 µF low-passes the + input at 113 Hz. Alternatives tried: 4.7 nF, 470 pF and 47 pF in place of 0.047 µF, and the 1000 pF returned to the output instead of the − input. None is plausible: they give −6 to −15 dB, or a rising response of +8 to +34 dB at 15 kHz. The output filter is flat (within 1.7 dB to 15.6 kHz) and can't cancel a boost, so there is no hidden pre-/de-emphasis pair either.
  - **The readable stages identify the design.** A 6-pole Chebyshev low-pass with about 0.75 dB ripple and a 15.5 kHz edge has pole pairs at 15.5 kHz / Q 7.30, 11.7 kHz / Q 2.02 and 5.7 kHz / Q 0.72. The drawn stages are 15.5 kHz / Q 7.29 (an exact match) and 12.8 kHz / Q 1.89. So stage 1 should supply the low-Q pair, and its printed values (or their transcription on this sheet) are wrong.
  - **Model used:** stages 2 and 3 exactly as drawn, plus a stage-1 pole pair fitted to make the whole chain flattest: **5.3 kHz, Q 0.83**. The input filter is then within ±1.3 dB up to 14.5 kHz, about −1.8 dB at 16 kHz, −8.6 dB at 17 kHz and −24 dB at 20 kHz.
  - **Fallback:** the textbook Chebyshev (all three pairs as listed above) is slightly flatter (±0.7 dB), but it moves the middle stage away from the drawn values.

## 5. No pre-/de-emphasis found

There is no recognisable emphasis network on the output path, and the output filter is flat to within 1.7 dB, so the input's first stage is not a pre-emphasis either (section 4).

## 6. Recommendations (status)

1. ~~Switch the core to 31.25 kHz.~~ Done.
2. ~~Interim fixed LPF at 14–15 kHz.~~ Done: 15 kHz.
3. ~~Read the high-resolution scans.~~ Done: values above. The output C_gnd is unlabelled on the original, so 1000 pF is inferred. Input stage 1 is modelled by a best fit (section 4).
5. ~~Model the analogue filters.~~ Done (section 7).
4. **Tell the emulator's author** that the Midiverb II rate appears to be 31.25 kHz. *Optional; that's your call.*

## 7. Analogue filter model as implemented

*Implemented 2026-12-06 in `Source/dsp/AnalogueFilters.h`, wired into `RateBridge`.*

**Why not IIR filters at host rate (the original plan).** Bilinear-transform sections at the host rate were evaluated first. At 44.1 and 48 kHz the poles (15.5 kHz at Q 7.3, 21.7 kHz) sit too close to the host Nyquist: the error up to 15 kHz was 4–16 dB, and still 1–2.7 dB at 88.2/96 kHz, even with pre-warping.

**What is used instead: causal FIRs designed from the exact circuit responses.**
- **Design:** sample the circuit's complex response (computed from the component values) on a frequency grid, inverse-DFT it, keep the first N taps with a half-Hann taper on the last quarter, and normalise DC to 1. Done once, at start-up.
- **Phase and latency:** the FIRs keep the circuits' own phase and small group delay, and add no reported latency.
- **Output response:** the RC and the first Sallen-Key form one cubic. Its closed form is cross-checked against a nodal solve in the tests. Then comes the second Sallen-Key (1000 pF).
- **Input response:** the fitted stage 1 (section 4) and the two drawn Sallen-Keys.

**Engines (plugin "Engine" parameter):**

| | Hardware | Hi-Fi |
|---|---|---|
| Core | integer: 16-bit words plus 3 fractional bits (the bit-exact int16 machine, with 12–18 dB less rounding grain); 13-bit converters | float, no quantisation |
| Analogue circuits | Yes, with aliasing and images ("grit") | None |
| Path | host ⇄ 125 kHz sinc (cutoff 0.49 × the lower rate, so the whole host band passes) | host ⇄ 31.25 kHz sinc (cutoff 0.49 × 31 250 = 15.3 kHz) |

**Hardware engine, converters at 4× the core rate (125 kHz):**
- **Input:** the input circuit as a 192-tap FIR at 125 kHz, then every 4th sample is kept. Nothing else band-limits the signal, so content the circuit lets through above 15.6 kHz aliases as on the unit. For example, 17 kHz arrives at 14.25 kHz at −8.6 dB, and 20 kHz at 11.25 kHz at −24 dB.
- **Output:** each core sample is held for 4 sub-samples (the DAC staircase), then goes through the output circuit (192 taps, run polyphase with the hold folded in). The hold's sinc droop and the images above 15.6 kHz come through. For example, a 10 kHz tone leaves an image at 21.25 kHz at −15.7 dB, which is audible at host rates of 44.1 kHz and up.
- **Ignored:** the hold's 4-sample box is a Dirichlet kernel rather than a continuous sinc. It differs only near 125 kHz, which the host-side sinc removes.

**Hi-Fi engine:** the float core between clean sinc resamplers, with no analogue models (the same as before this work, apart from the cutoff).

**Latency:**
- Both pipelines share one FIFO latency: the larger of the two, so switching engine never changes it. Switching engine restarts the bridge from silence.
- With the cutoffs now fixed, the latency is 42 samples at 44.1 kHz (it was 96, sized for the old 6 kHz minimum cutoff).

**Measured** (`BloomVerbCoreTests`):
- 125 kHz FIRs within 0.02 dB of the circuits up to 40 kHz;
- aliasing and image levels within 0.01 dB of the predicted values;
- output cubic against the nodal solve: 0.0000 dB.

**CPU** (Apple Silicon, one instance): Hardware about 2.5 % of a core, Hi-Fi about 0.7 % at 44.1/48 kHz.

**Core-rate variant (for the pedal):** `inputFir()` / `outputFir()` apply the same circuits in-band only, as 48-tap FIRs at 31.25 kHz (within 0.5 dB to 15 kHz, with the hold droop as magnitude only). They have no aliasing or images and cost about 4.5 M MAC/s. They are tested but not used by the plugin.

**Pedal:** use the same header. The core-rate variant is the cheap option. The grit stages cost about 25 M MAC/s, so check the Daisy budget before using them there.
