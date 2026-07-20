# The Flaky Network — systems exam (120 min)

## The problem

A source produces one 160-byte frame every 20ms (think live audio). Frames
cross a flaky network (drop, delay, reorder, duplicate) and must be
"played" at the other end before a per-frame deadline. We write the
sender and receiver; make playout survive the network with as little
added delay as possible.

## Architecture (127.0.0.1, all UDP)

```
harness source --47010--> sender --47001--> [relay] --47002--> receiver --47020--> harness player
                           sender <--47004-- [relay] <--47003-- receiver              (feedback, optional)
```

- Source hands sender frame i at exactly t0 + i*20ms (can't be early — we
  don't have it yet). Format on 47010 and 47020: 4-byte big-endian seq +
  160-byte payload, fixed by the harness.
- Between sender and receiver (47001/47002/47003/47004), wire format is
  entirely our design.
- Relay is hostile (drop/delay/reorder/dup), forwards both media and
  feedback, and counts every byte crossing it (both directions, including
  dropped packets) toward the overhead cap.
- Player judges frame i at deadline t0 + DELAY_MS + i*20ms: must arrive on
  47020, correct payload, before that deadline, or it's a miss. **Player
  only records first arrival before deadline — order doesn't matter**, so
  the receiver can forward a frame the instant it has correct bytes; no
  reordering buffer is required for correctness (confirmed by reading
  `endpoints.py::player`).

## Files

- DO NOT MODIFY (replaced by grader's copy): `run.py`, `relay.py`,
  `endpoints.py`, `common.py`, `score.py`.
- Ours: `sender.c`, `receiver.c`, `Makefile` (C/C++/Go/Rust allowed;
  `make` must produce `./sender` `./receiver`).
- `profiles/A.json` (2% loss), `profiles/B.json` (5% loss) — practice only.
  **Grading uses unseen profiles**, possibly with burst loss — don't tune
  to exactly A/B.
- Env vars to both processes: `T0`, `DURATION_S`, `DELAY_MS`.

## Scoring

- VALID run: deadline-miss rate <= 1% AND bandwidth overhead <= 2.0x raw
  (n * 160 bytes, both lanes summed).
- Among valid runs: lowest `--delay_ms` wins; overhead breaks ties.

## Rules

- Standard library only (sockets/threads/time), no networking frameworks.
- No side channels — sender/receiver talk only through the relay ports.

## Process (mandatory — verify before doing)

1. OBSERVE: run current binaries, read the score.
2. HYPOTHESIZE: one sentence, which metric this change should move and why.
3. ONE CHANGE: smallest diff that tests the hypothesis.
4. MEASURE: rerun, read miss%/overhead/delay.
5. LOG: append to `RUNLOG.md` before the next change.

Keep diffs small, keep a working build at all times, measure before
optimizing, don't over-engineer.

## Deliverables

1. `sender.c`/`receiver.c` (or other allowed language) + `Makefile`.
2. `RUNLOG.md` — per run: profile, delay_ms, miss%, overhead, what changed
   and why.
3. `NOTES.md` (max 10 sentences) — design, the delay_ms to grade at, what
   breaks it.
4. `SUMMARY.html` — architecture + design choices, system-level detail.

## Current design (see NOTES.md for the live version + rationale)

Adjacent-pair XOR FEC: sender forwards every frame immediately as DATA
(`0x00|seq|payload`), and after every 2nd frame sends one PARITY
(`0x01|base_seq|xor(payload_base,payload_base+1)`) — ~1.5x overhead.
Receiver forwards DATA on arrival and recovers a missing pair-sibling from
PARITY the instant it can, regardless of arrival order. No
retransmission/feedback: a NACK round-trip costs ~2x one-way relay delay,
which fights the thing we're minimizing. Known weakness: burst loss
hitting both members of a pair is unrecoverable — see RUNLOG.md for
whether this needed fixing against measured behavior.
