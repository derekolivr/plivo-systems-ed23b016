/* RECEIVER — compact block FEC, k=3 data + r=2 parity.
 *
 * Ports (all 127.0.0.1):
 *   bind 47002  <- media from our sender, via the hostile relay
 *   send 47020  -> harness player: 4-byte big-endian seq + 160-byte payload
 *
 * Matches sender.c wire format:
 *   DATA    : 0x00 | seq (4B BE)      | payload (160B)
 *   PARITY1 : 0x01 | base_seq (4B BE) | D[base]^D[base+1] (160B)
 *   PARITY2 : 0x02 | base_seq (4B BE) | D[base]^D[base+2] (160B)
 *
 * Groups of K=3 consecutive frames [base, base+1, base+2] with 2 parities.
 * Recovery logic (try_recover called on every arrival):
 *
 *   1 data missing + relevant parity present → XOR recover
 *   2 data missing + both parities present + 1 data present → solve system
 *
 * All recovery is instantaneous — frame forwarded the moment bytes are known.
 */
#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PAYLOAD_BYTES 160
#define TYPE_DATA    0x00
#define TYPE_PARITY1 0x01
#define TYPE_PARITY2 0x02
#define K 3
#define MAX_FRAMES 20000

static unsigned char payload_store[MAX_FRAMES][PAYLOAD_BYTES];
static unsigned char have[MAX_FRAMES];
/* Parity storage indexed by base seq (group_start = base). */
static unsigned char p1_store[MAX_FRAMES][PAYLOAD_BYTES]; /* D[base]^D[base+1] */
static unsigned char p2_store[MAX_FRAMES][PAYLOAD_BYTES]; /* D[base]^D[base+2] */
static unsigned char p1_have[MAX_FRAMES];
static unsigned char p2_have[MAX_FRAMES];

static int out_fd;
static struct sockaddr_in player;

static void send_to_player(uint32_t seq) {
    unsigned char out[4 + PAYLOAD_BYTES];
    uint32_t be = htonl(seq);
    memcpy(out, &be, 4);
    memcpy(out + 4, payload_store[seq], PAYLOAD_BYTES);
    sendto(out_fd, out, sizeof out, 0, (struct sockaddr *)&player,
           sizeof player);
}

/* Try to recover missing members of the group starting at `base`.
 * Called whenever a new DATA or PARITY arrives for the group.
 * May recover 0, 1, or 2 frames in one call. */
static void try_recover(uint32_t base) {
    if (base + K - 1 >= MAX_FRAMES) return;

    uint32_t d0 = base, d1 = base + 1, d2 = base + 2;
    int h0 = have[d0], h1 = have[d1], h2 = have[d2];
    int missing = !h0 + !h1 + !h2;

    if (missing == 0) return;  /* nothing to recover */

    if (missing == 1) {
        /* Single data loss — need the right parity. */
        if (!h0) {
            /* D0 missing: P1 = D0^D1 → D0 = P1^D1 (if have D1 and P1)
             *           or P2 = D0^D2 → D0 = P2^D2 (if have D2 and P2) */
            if (p1_have[base]) {
                for (int i = 0; i < PAYLOAD_BYTES; i++)
                    payload_store[d0][i] = p1_store[base][i] ^ payload_store[d1][i];
                have[d0] = 1;
                send_to_player(d0);
            } else if (p2_have[base]) {
                for (int i = 0; i < PAYLOAD_BYTES; i++)
                    payload_store[d0][i] = p2_store[base][i] ^ payload_store[d2][i];
                have[d0] = 1;
                send_to_player(d0);
            }
        } else if (!h1) {
            /* D1 missing: P1 = D0^D1 → D1 = P1^D0 */
            if (p1_have[base]) {
                for (int i = 0; i < PAYLOAD_BYTES; i++)
                    payload_store[d1][i] = p1_store[base][i] ^ payload_store[d0][i];
                have[d1] = 1;
                send_to_player(d1);
            }
        } else { /* !h2 */
            /* D2 missing: P2 = D0^D2 → D2 = P2^D0 */
            if (p2_have[base]) {
                for (int i = 0; i < PAYLOAD_BYTES; i++)
                    payload_store[d2][i] = p2_store[base][i] ^ payload_store[d0][i];
                have[d2] = 1;
                send_to_player(d2);
            }
        }
    } else if (missing == 2 && p1_have[base] && p2_have[base]) {
        /* Two data lost — need both parities + the one surviving data.
         * P1 = D0^D1, P2 = D0^D2.
         *
         * Case (D0,D1 lost, D2 present):
         *   D0 = P2 ^ D2;  D1 = P1 ^ D0
         *
         * Case (D0,D2 lost, D1 present):
         *   D0 = P1 ^ D1;  D2 = P2 ^ D0
         *
         * Case (D1,D2 lost, D0 present):
         *   D1 = P1 ^ D0;  D2 = P2 ^ D0
         */
        if (h2 && !h0 && !h1) {
            /* Recover D0 first (from P2 and D2), then D1. */
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d0][i] = p2_store[base][i] ^ payload_store[d2][i];
            have[d0] = 1;
            send_to_player(d0);
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d1][i] = p1_store[base][i] ^ payload_store[d0][i];
            have[d1] = 1;
            send_to_player(d1);
        } else if (h1 && !h0 && !h2) {
            /* Recover D0 first (from P1 and D1), then D2. */
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d0][i] = p1_store[base][i] ^ payload_store[d1][i];
            have[d0] = 1;
            send_to_player(d0);
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d2][i] = p2_store[base][i] ^ payload_store[d0][i];
            have[d2] = 1;
            send_to_player(d2);
        } else if (h0 && !h1 && !h2) {
            /* D0 present — recover D1 and D2 independently. */
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d1][i] = p1_store[base][i] ^ payload_store[d0][i];
            have[d1] = 1;
            send_to_player(d1);
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                payload_store[d2][i] = p2_store[base][i] ^ payload_store[d0][i];
            have[d2] = 1;
            send_to_player(d2);
        }
    }
    /* missing == 3 or missing == 2 without both parities: can't recover. */
}

int main(void) {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in in_addr = {0};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47002);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47002");
        return 1;
    }

    out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&player, 0, sizeof player);
    player.sin_family = AF_INET;
    player.sin_port = htons(47020);
    player.sin_addr.s_addr = inet_addr("127.0.0.1");

    unsigned char buf[2048];
    for (;;) {
        ssize_t n = recvfrom(in_fd, buf, sizeof buf, 0, NULL, NULL);
        if (n < (ssize_t)(1 + 4 + PAYLOAD_BYTES)) continue;
        unsigned char type = buf[0];
        uint32_t seq_be;
        memcpy(&seq_be, buf + 1, 4);
        uint32_t val = ntohl(seq_be);

        if (type == TYPE_DATA) {
            if (val >= MAX_FRAMES) continue;
            memcpy(payload_store[val], buf + 1 + 4, PAYLOAD_BYTES);
            have[val] = 1;
            send_to_player(val);
            /* Determine group base for this frame and try recovery. */
            uint32_t base = val - (val % K);
            try_recover(base);

        } else if (type == TYPE_PARITY1) {
            uint32_t base = val;
            if (base + K - 1 >= MAX_FRAMES) continue;
            memcpy(p1_store[base], buf + 1 + 4, PAYLOAD_BYTES);
            p1_have[base] = 1;
            try_recover(base);

        } else if (type == TYPE_PARITY2) {
            uint32_t base = val;
            if (base + K - 1 >= MAX_FRAMES) continue;
            memcpy(p2_store[base], buf + 1 + 4, PAYLOAD_BYTES);
            p2_have[base] = 1;
            try_recover(base);
        }
    }
    return 0;
}
