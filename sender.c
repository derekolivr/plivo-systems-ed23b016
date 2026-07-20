/* SENDER — compact block FEC, k=3 data + r=2 parity (no interleaving).
 *
 * Ports (all 127.0.0.1):
 *   bind 47010  <- harness source delivers frame i here at t0 + i*20ms
 *                  (format: 4-byte big-endian seq + 160-byte payload)
 *   send 47001  -> relay uplink toward the receiver (our wire format below)
 *
 * Wire format to the relay (receiver.c must match):
 *   DATA    packet: 0x00 | seq (4B BE)       | payload (160B)        = 165B
 *   PARITY1 packet: 0x01 | base_seq (4B BE)  | D0^D1  (160B)        = 165B
 *   PARITY2 packet: 0x02 | base_seq (4B BE)  | D0^D2  (160B)        = 165B
 *
 * Every frame is forwarded immediately as DATA.  Frames are grouped in
 * consecutive triples: [3g, 3g+1, 3g+2].  When the third member of a
 * group arrives, two parity packets are emitted:
 *     P1 = D[base] ^ D[base+1]
 *     P2 = D[base] ^ D[base+2]
 *
 * Recovery capability (any 2 erasures of the 5-packet block):
 *   - 1 data lost, both parities present: trivial XOR recovery
 *   - 2 data lost, both parities present: solve the 2-equation XOR system
 *   - parity lost: don't care (data intact or single-parity still works)
 *
 * Overhead: 5 packets / 3 data = 1.67x (well under 2.0x cap).
 * Delay floor: (k-1)*20 + one-way relay = ~40 + max_delay.
 *
 * Burst advantage over interleaving: no added delay from separation; a
 * length-2 burst hitting D0+D1 or D1+D2 is fully recoverable.  Only a
 * length-3+ burst wiping all 3 data in a group is unrecoverable (needs r>=3).
 */
#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PAYLOAD_BYTES 160
#define TYPE_DATA   0x00
#define TYPE_PARITY1 0x01
#define TYPE_PARITY2 0x02
#define K 3  /* data frames per group */

int main(void) {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in in_addr = {0};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47010);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47010");
        return 1;
    }

    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in relay = {0};
    relay.sin_family = AF_INET;
    relay.sin_port = htons(47001);
    relay.sin_addr.s_addr = inet_addr("127.0.0.1");

    unsigned char inbuf[2048];
    unsigned char out[1 + 4 + PAYLOAD_BYTES];
    /* Store the current group's payloads (up to K frames). */
    unsigned char group[K][PAYLOAD_BYTES];

    for (;;) {
        ssize_t n = recvfrom(in_fd, inbuf, sizeof inbuf, 0, NULL, NULL);
        if (n < (ssize_t)(4 + PAYLOAD_BYTES)) continue;
        unsigned char *seq_bytes = inbuf;
        unsigned char *payload = inbuf + 4;
        uint32_t seq_be;
        memcpy(&seq_be, seq_bytes, 4);
        uint32_t val = ntohl(seq_be);
        uint32_t pos = val % K;  /* position within group: 0, 1, 2 */

        /* Forward DATA immediately. */
        out[0] = TYPE_DATA;
        memcpy(out + 1, seq_bytes, 4);
        memcpy(out + 1 + 4, payload, PAYLOAD_BYTES);
        sendto(out_fd, out, sizeof out, 0, (struct sockaddr *)&relay,
               sizeof relay);

        /* Store payload in group buffer. */
        memcpy(group[pos], payload, PAYLOAD_BYTES);

        /* Last member of the group? Emit both parities. */
        if (pos == K - 1) {
            uint32_t base = val - (K - 1);
            uint32_t base_be = htonl(base);
            unsigned char pkt[1 + 4 + PAYLOAD_BYTES];

            /* P1 = D[base] ^ D[base+1] */
            pkt[0] = TYPE_PARITY1;
            memcpy(pkt + 1, &base_be, 4);
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                pkt[1 + 4 + i] = group[0][i] ^ group[1][i];
            sendto(out_fd, pkt, sizeof pkt, 0, (struct sockaddr *)&relay,
                   sizeof relay);

            /* P2 = D[base] ^ D[base+2] */
            pkt[0] = TYPE_PARITY2;
            memcpy(pkt + 1, &base_be, 4);
            for (int i = 0; i < PAYLOAD_BYTES; i++)
                pkt[1 + 4 + i] = group[0][i] ^ group[2][i];
            sendto(out_fd, pkt, sizeof pkt, 0, (struct sockaddr *)&relay,
                   sizeof relay);
        }
    }
    return 0;
}
