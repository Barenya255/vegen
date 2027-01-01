/* Claude generated test. */


/* Packet-forwarding functions for testing compiler passes.
 *
 * Self-contained: the structs copy the DPDK field offsets, no DPDK needed.
 *
 * The annotation is on the three packet structs and nowhere else. The functions
 * are plain C, and every packet access goes through a field of one of them.
 *
 *   clang -O3 --target=x86_64-linux-gnu -march=skylake-avx512 -ffreestanding \
 *     -S -emit-llvm packet_fwd.c -o -
 *
 * "Packet" and "other" below count the loads that can become a gather.
 * Whether they do is up to LLVM's cost model.
 */
#include <stddef.h>
#include <stdint.h>

#define SMARTNIC_BEGIN _Pragma("clang attribute push(__attribute__((annotate(\"SmartNIC::Packet\"))), apply_to = field)")
#define SMARTNIC_END   _Pragma("clang attribute pop")

#define BURST 32
#define DROP 0xffffffffu

/* ---- Annotated structures ---------------------------------------------- */

/* First cache line of DPDK's rte_mbuf, then padding to its full size. */
SMARTNIC_BEGIN
struct mbuf {
	uint8_t *buf_addr;
	uint64_t buf_iova;
	union {
		uint64_t rearm; /* the four fields below as one word */
		struct {
			uint16_t data_off;
			uint16_t refcnt;
			uint16_t nb_segs;
			uint16_t port;
		};
	};
	uint64_t ol_flags;
	uint32_t packet_type;
	uint32_t pkt_len;
	uint8_t rest[88];
} __attribute__((aligned(64)));
SMARTNIC_END

SMARTNIC_BEGIN
struct eth_hdr {
	union {
		struct {
			uint8_t dst[6];
			uint8_t src[6];
		};
		struct { /* the same 12 bytes as two words */
			uint64_t mac_lo;
			uint32_t mac_hi;
		} __attribute__((packed));
	} __attribute__((packed));
	uint16_t type;
} __attribute__((packed, aligned(2)));
SMARTNIC_END

SMARTNIC_BEGIN
struct ipv4_hdr {
	union {
		struct {
			uint8_t version_ihl;
			uint8_t tos;
			uint16_t total_length;
		};
		uint32_t version_word; /* the three fields above as one word */
	} __attribute__((packed));
	uint16_t packet_id;
	uint16_t fragment_offset;
	union {
		struct {
			uint8_t ttl;
			uint8_t proto;
			uint16_t checksum;
		};
		uint32_t ttl_word; /* the three fields above as one word */
	} __attribute__((packed));
	uint32_t src_addr;
	uint32_t dst_addr;
} __attribute__((packed, aligned(2)));
SMARTNIC_END

_Static_assert(offsetof(struct mbuf, pkt_len) == 36, "mbuf layout");
_Static_assert(sizeof(struct mbuf) == 128, "mbuf layout");
_Static_assert(sizeof(struct eth_hdr) == 14, "ethernet layout");
_Static_assert(offsetof(struct ipv4_hdr, ttl_word) == 8, "ipv4 layout");
_Static_assert(sizeof(struct ipv4_hdr) == 20, "ipv4 layout");

/* TTL - 1 and checksum + 1, on the word that holds both (little-endian). */
static inline uint32_t next_hop_word(uint32_t w)
{
	return ((w + 0x10000) & 0xffff0000) | (w & 0xff00) | ((w - 1) & 0xff);
}

/* ---- Functions --------------------------------------------------------- */

/* 1. Packet lengths. The simplest case. Packet: 1. */
void get_lengths(struct mbuf *const *restrict pkts, uint32_t n,
		 uint32_t *restrict len)
{
	for (uint32_t i = 0; i < n; i++)
		len[i] = pkts[i]->pkt_len;
}

/* 2. Input ports. A packet field, but 16 bits wide: x86 has no gather for it. */
void get_ports(struct mbuf *const *restrict pkts, uint32_t n,
	       uint16_t *restrict port)
{
	for (uint32_t i = 0; i < n; i++)
		port[i] = pkts[i]->port;
}

/* 3. Start of each packet. data_off is the low half-word of rearm.
 * Packet: 2 (64-bit). */
void get_headers(struct mbuf *const *restrict pkts, uint32_t n,
		 struct eth_hdr **restrict eth)
{
	for (uint32_t i = 0; i < n; i++) {
		const struct mbuf *m = pkts[i];
		eth[i] = (struct eth_hdr *)(m->buf_addr + (m->rearm & 0xffff));
	}
}

/* 4. Destination IPs, following mbuf -> buffer -> header. Packet: 3. */
void get_dst_ips(struct mbuf *const *restrict pkts, uint32_t n,
		 uint32_t *restrict dst)
{
	for (uint32_t i = 0; i < n; i++) {
		const struct mbuf *m = pkts[i];
		const struct ipv4_hdr *ip = (const struct ipv4_hdr *)
			(m->buf_addr + (m->rearm & 0xffff) + sizeof(struct eth_hdr));
		dst[i] = __builtin_bswap32(ip->dst_addr);
	}
}

/* 5. Lengths of 8 packets, unrolled by hand: for SLP, not the loop vectorizer.
 * Packet: 1 group of 8. */
void get_lengths_x8(struct mbuf *const *restrict pkts, uint32_t *restrict len)
{
	len[0] = pkts[0]->pkt_len;
	len[1] = pkts[1]->pkt_len;
	len[2] = pkts[2]->pkt_len;
	len[3] = pkts[3]->pkt_len;
	len[4] = pkts[4]->pkt_len;
	len[5] = pkts[5]->pkt_len;
	len[6] = pkts[6]->pkt_len;
	len[7] = pkts[7]->pkt_len;
}

/* 6. Route lookup in DPDK's LPM table format. No annotated struct, so a packet
 * pass must leave it alone. Other: 2 (the second one is masked). */
void lpm_lookup(const uint32_t *restrict tbl24, const uint32_t *restrict tbl8,
		const uint32_t *restrict dst, uint32_t n, uint32_t *restrict hop)
{
	for (uint32_t i = 0; i < n; i++) {
		uint32_t e = tbl24[dst[i] >> 8];

		if ((e & 0x03000000) == 0x03000000)
			e = tbl8[(e & 0xffffff) * 256 + (dst[i] & 0xff)];
		hop[i] = (e & 0x01000000) ? (e & 0xffffff) : DROP;
	}
}

/* 7. TTL and checksum update. Packet: 1, then a scatter to the same field.
 * Packets must not overlap. */
void update_ttl(struct ipv4_hdr *const *restrict ip, uint32_t n)
{
#pragma clang loop vectorize(assume_safety)
	for (uint32_t i = 0; i < n; i++)
		ip[i]->ttl_word = next_hop_word(ip[i]->ttl_word);
}

/* 8. MAC rewrite. mac_lo and mac_hi hold the 12 address bytes of each port.
 * Other: 2. Packet: none, packets are only written. */
void rewrite_macs(struct eth_hdr *const *restrict eth,
		  const uint32_t *restrict port, uint32_t n,
		  const uint64_t *restrict mac_lo, const uint32_t *restrict mac_hi)
{
#pragma clang loop vectorize(assume_safety)
	for (uint32_t i = 0; i < n; i++) {
		eth[i]->mac_lo = mac_lo[port[i]];
		eth[i]->mac_hi = mac_hi[port[i]];
	}
}

/* 9. Layer 2 forwarding: swap source and destination MAC, one byte at a time.
 * No gather expected; the inner loop may become one short vector per packet. */
void l2_forward(struct mbuf *const *restrict pkts, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) {
		struct mbuf *m = pkts[i];
		struct eth_hdr *eth = (struct eth_hdr *)(m->buf_addr + m->data_off);

		for (int b = 0; b < 6; b++) {
			uint8_t t = eth->dst[b];
			eth->dst[b] = eth->src[b];
			eth->src[b] = t;
		}
	}
}

/* 10. Layer 3 forwarding, one packet at a time, the way DPDK's l3fwd does it.
 * Routes up to /24 only. No gather expected: writes may alias later reads. */
void l3_forward(struct mbuf *const *restrict pkts, uint32_t n,
		const uint32_t *restrict tbl24, uint32_t *restrict out_port)
{
	for (uint32_t i = 0; i < n; i++) {
		struct mbuf *m = pkts[i];
		struct ipv4_hdr *ip = (struct ipv4_hdr *)
			(m->buf_addr + m->data_off + sizeof(struct eth_hdr));

		out_port[i] = DROP;
		if (m->pkt_len < sizeof(struct eth_hdr) + sizeof(*ip) ||
		    ip->version_ihl != 0x45)
			continue;

		uint32_t e = tbl24[__builtin_bswap32(ip->dst_addr) >> 8];

		if (!(e & 0x01000000))
			continue;
		ip->ttl--;
		ip->checksum++;
		out_port[i] = e & 0xffffff;
	}
}

/* 11. The same as 10, split into one loop per stage. Same results, provided
 * n <= BURST, packets do not overlap and every buffer has 34 readable bytes.
 * Packet: 6 (3 mbuf fields, 3 header words). Other: 1 (tbl24). */
void l3_forward_split(struct mbuf *const *restrict pkts, uint32_t n,
		      const uint32_t *restrict tbl24, uint32_t *restrict out_port)
{
	struct ipv4_hdr *ip[BURST];
	uint32_t ok[BURST], dst[BURST], ttl[BURST];

	for (uint32_t i = 0; i < n; i++) {
		const struct mbuf *m = pkts[i];

		ip[i] = (struct ipv4_hdr *)
			(m->buf_addr + (m->rearm & 0xffff) + sizeof(struct eth_hdr));
		ok[i] = m->pkt_len >= sizeof(struct eth_hdr) + sizeof(struct ipv4_hdr);
	}

	for (uint32_t i = 0; i < n; i++) {
		ok[i] &= (ip[i]->version_word & 0xff) == 0x45;
		ttl[i] = ip[i]->ttl_word;
		dst[i] = __builtin_bswap32(ip[i]->dst_addr);
	}

	for (uint32_t i = 0; i < n; i++) {
		uint32_t e = tbl24[dst[i] >> 8];

		ok[i] &= (e >> 24) & 1;
		out_port[i] = ok[i] ? (e & 0xffffff) : DROP;
	}

#pragma clang loop vectorize(assume_safety)
	for (uint32_t i = 0; i < n; i++)
		if (ok[i])
			ip[i]->ttl_word = next_hop_word(ttl[i]);
}
