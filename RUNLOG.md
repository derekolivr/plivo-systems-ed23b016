# RUNLOG

Format: profile | delay_ms | miss% | overhead | change & why

1. A | 60ms | 0.70% | 1.55x | VALID. Baseline test of adjacent-pair XOR FEC
   (sender sends DATA every frame + PARITY every 2nd frame; receiver
   recovers a missing pair-sibling via XOR). No code change yet, first
   measurement of the design in CLAUDE.md.
2. B | 60ms | 35.90% | 1.55x | INVALID. Same code, harsher profile
   (loss 5%, relay delay up to 80ms/leg). Hypothesis: this isn't a
   recovery-math failure (predicted ~0.5% loss-driven misses at p=0.05
   for pair XOR) — it's that profile B's relay delay alone (up to 80ms)
   exceeds the 60ms playout budget, so frames miss deadline before loss
   even matters. No code change, raised delay_ms to test the hypothesis.
3. B | 100ms | 0.90% | 1.55x | VALID, confirms hypothesis #2 — raising
   delay_ms alone (no code change) fixed almost all misses. Margin is
   thin (0.90% vs 1.00% cap) — not safe for unseen profiles with worse
   jitter. No code change yet.
4. A | 60ms | 0.60% & B | 100ms | 0.80% | 1.55x | VALID both — re-baseline
   of adjacent XOR after a reverted interleaving experiment (STRIDE=2
   regressed A to 1.00% and B to 2.90%: interleaving raises the recovery
   delay floor by ~STRIDE*20ms, and A/B have no bursts to repay it, so it
   was a premature commitment). Reverted. Adjacent XOR (N=1) is the
   lowest-delay XOR scheme.
5. C_burst | 100ms | 5.10% | 1.55x | INVALID. NEW profile we wrote:
   Gilbert-Elliott burst_loss (p_enter .03, p_exit .4 => mean run ~2.5,
   loss_in_burst 1.0). 119 drops, 51 misses => adjacent XOR recovered the
   isolated singles but NOT the consecutive double/triple losses inside
   bursts (both members of a pair gone). This is the measured
   justification for staggering: bursts hit consecutive seqs, so pairing
   must span the burst length. Next: interleave with STRIDE and find the
   smallest STRIDE that makes C valid, at the delay it costs.
6. C_burst | STRIDE=3 interleave | @100/120/140 => 6.1/5.5/4.1% | all
   INVALID. Interleaving is a BAD trade: (a) it raises the delay floor to
   ~STRIDE*20+net (B needs 140ms vs adjacent's 100 — confirmed: B@140
   STRIDE=3 = 1.40%), and (b) it STILL fails, because a single parity
   recovers only ONE loss per pair while the burst tail exceeds STRIDE.
   Sanity: A@100 STRIDE=3 = 0.40% VALID, so no bug — this is physics.
7. C harsh @100 = 5.20% & C2 moderate @100 = 3.40% | adjacent (STRIDE=1) |
   both INVALID. DECISIVE: even MODERATE bursts (mean run ~1.4) break
   single-parity XOR. Structural, not tuning: any 2 consecutive losses
   kill both members of a pair. => burst robustness REQUIRES multi-loss
   recovery (r=2), which no single-XOR layout provides. Fork raised to
   user: ship adjacent XOR (lowest delay, bets hidden~IID) vs r=2 block
   FEC (burst-robust, higher delay, more code, no GF needed).
8. Interleaved-pair XOR W=4 (base check, fixed W, no sweep):
     C2 moderate: @160 1.80%, @200 1.40%  | INVALID
     C  harsh:    @160 2.80%, @200 2.40%  | INVALID   (overhead 1.55x)
   Halves misses vs adjacent (C2 3.4->1.8, C 5.2->2.8), so interleaving
   is the right direction. But 160->200ms barely helps (1.8->1.4) =>
   residual is UNRECOVERABLE loss, not lateness. Root cause: single
   parity (r=1) is a single point of failure — a frame is lost for good
   if its partner OR its one parity is also dropped; at ~6% bursty loss
   those joint events exceed 1%. W and delay cannot fix a code-strength
   limit. Verdict: STILL FIXING. Base fix = second offset parity stream
   (r=2), ~1.75x overhead, still pure XOR, no GF.
9. Interleaved-pair XOR W=4 @240ms (timing-vs-coverage test):
     C2 moderate: 1.40%  (160->200->240 = 1.80->1.40->1.40, FLAT)
     C  harsh:    2.40%  (160->200->240 = 2.80->2.40->2.40, FLAT)
   Prediction was C2 timing-limited (would clear with delay), C
   coverage-limited. Result: BOTH plateau by 200ms and are FLAT to 240 =>
   BOTH coverage-limited. Delay is fully spent; the residual is hard
   unrecoverable loss from r=1 (a lost frame + a lost parity/partner).
   DECISION FORCED: fix is r=2 (one extra parity equation), NOT wider W
   and NOT more delay. Both profiles agree.
10. REGRESSION CHECK (run all four, not just C/C2), W=4 build @160ms:
      A  0.20% VALID | B 1.40% INVALID | C2 2.00% INVALID
    W=4 REGRESSED B: banked adjacent was B@100 0.80% VALID; W=4 makes B
    fail even at 160 because B has no bursts to repay interleaving's delay
    floor (160) + r=1 SPOF. So W=4 is worst-of-both: regresses mild-lossy
    B AND still fails bursty C2/C. A single grade-at delay would be pushed
    >160 and still INVALID. Untenable. Sharpened fix: DROP interleaving,
    use COMPACT r=2 (k=3, two XOR parities) — burst coverage by code
    strength not separation, delay floor ~(k-1)*20+net ~120ms on B, one
    delay for all four. Always sweep A+B+C2+C together from here.
11. COMPACT r=2 (k=3, P1=D0^D1, P2=D0^D2), full sweep @120ms seed=1:
      A 0.00% VALID | B 0.73% VALID | C2 2.33% INVALID | C 4.87% INVALID
    overhead 1.72x. A and B un-regressed and passing. C2@160=2.13% (nearly
    flat vs 2.33@120 = coverage-limited, not timing). Miss-shape on C2
    seed=2 (1.33%, 20 misses): 3 full-group wipeouts (runs of 3 aligned to
    k=3 boundaries, 9 misses/45%), 2 partial-group+parity bursts (4/20%),
    7 isolated SPOF hits (35%). Burst ceiling confirmed — matches
    independent analysis. Delay cannot fix coverage; r≥3 needed (overhead
    cap prevents it with XOR; RS/GF(256) deferred).
12. DELAY-LOCK SWEEP: B across seeds 1-3 at 120ms vs 140ms:
      B@120: 0.87% / 0.20% / 0.27%  (seed 1 at coin-flip margin)
      B@140: 0.60% / 0.07% / 0.20%  (seed 1 safe, all well under 1%)
    A@140: 0.00% across all seeds. LOCKED DELAY: 140ms. The 20ms above
    the theoretical floor (120) buys run-to-run stability; 0.60% worst
    case ±0.30 noise = 0.90% peak, safely under 1%. Giving up 20ms delay
    to avoid a coin-flip at the cap.
