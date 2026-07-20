# NOTES

**Design**: Compact block FEC (k=3, r=2) — every 3 consecutive data frames get 2 XOR parity packets: P1=D0⊕D1, P2=D0⊕D2. Each frame is forwarded immediately as DATA; parities emit after the third member. Overhead is 5 packets / 3 frames = 1.72× (under 2.0× cap). No retransmission, no feedback channel.

**Delay to grade at**: 140 ms. The theoretical floor is (k−1)×20 + max_relay_delay = 40+80 = 120ms; 140ms adds 20ms of headroom that eliminates timing-margin misses across seeds (B@120 scored 0.87% on a bad seed — a coin-flip at the 1% cap).

**Recovery**: Any 1 lost data frame in a group is recovered from the surviving partner + the relevant parity. Any 2 lost data frames are recovered via both parities + the surviving third, by solving the 2-equation XOR system. This eliminates the single-parity SPOF that broke r=1 designs (a lost frame + its one parity = unrecoverable).

**Why FEC, not duplication**: Under the 2.0× overhead cap, byte-level duplication is arithmetically impossible — sending every frame twice costs 2 × 165 = 330 bytes/frame on the relay, which busts the 320 B/frame budget (2.0 × 160). The cap structurally forces erasure coding. FEC also draws parity delivery from an independent relay-delay sample, attacking the latency tail as well as loss.

**Why no NACK/ARQ**: A feedback round-trip costs ≥2× one-way relay delay (≥40–160ms), which directly fights delay minimization. On high-RTT profiles (B: 80ms max) the round-trip exceeds the playout budget, making ARQ worthless for the metric we're optimizing.

**What breaks it**: Burst loss of length ≥3 that wipes all 3 data frames in a single group is unrecoverable — r=2 can recover any 2 erasures but not 3. This is a coverage ceiling confirmed by plateau tests (C2: 2.33%→2.13% from 120→160ms delay, flat). Fixing it requires r≥3, but 3 parities per 3 data = 2.0× overhead (exactly at cap) and still not MDS over GF(2) — a proper fix needs Reed-Solomon over GF(256), which was deferred as out of scope.
