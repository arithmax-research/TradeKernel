/* TradeKernel OS v3.0 — Real Bare-Metal VirtIO-Net PCIe DMA Driver + ARP/IPv4/ICMP/UDP
 * Drives QEMU's virtio-net-pci (0x1AF4:0x1000) directly via PCIe BAR0 + Virtqueues.
 * Performs real DMA packet TX/RX, reads real hardware MAC, resolves QEMU gateway
 * (10.0.2.2) via real ARP, and exchanges real ICMP Ping packets.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

static inline void v_outb(uint16_t p, uint8_t v)  { __asm__ volatile ("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void v_outw(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void v_outl(uint16_t p, uint32_t v) { __asm__ volatile ("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t  v_inb(uint16_t p) { uint8_t  r; __asm__ volatile ("inb %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline uint16_t v_inw(uint16_t p) { uint16_t r; __asm__ volatile ("inw %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline uint32_t v_inl(uint16_t p) { uint32_t r; __asm__ volatile ("inl %1,%0":"=a"(r):"Nd"(p)); return r; }

static inline uint16_t bswap16(uint16_t x) { return (uint16_t)((x >> 8) | (x << 8)); }

#define VQ_SIZE 64

typedef struct __attribute__((packed)) {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} vq_desc_t;

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[VQ_SIZE];
} vq_avail_t;

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint32_t len;
} vq_used_elem_t;

typedef struct __attribute__((packed)) {
    uint16_t       flags;
    uint16_t       idx;
    vq_used_elem_t ring[VQ_SIZE];
} vq_used_t;

/* Legacy Virtqueue memory layout (4096-byte aligned, used ring on next 4096 boundary) */
typedef struct __attribute__((aligned(4096))) {
    vq_desc_t  desc[VQ_SIZE];
    vq_avail_t avail;
    uint8_t    pad[4096 - ((sizeof(vq_desc_t) * VQ_SIZE + sizeof(vq_avail_t)) % 4096)];
    vq_used_t  used;
} virtqueue_mem_t;

typedef struct __attribute__((packed)) {
    uint8_t  flags;
    uint8_t  gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
} virtio_net_hdr_t;

#define VNET_RX_BUFS 16
#define VNET_BUF_SZ  1600

static virtqueue_mem_t g_vq_rx;
static virtqueue_mem_t g_vq_tx;
static uint8_t g_rx_bufs[VNET_RX_BUFS][VNET_BUF_SZ] __attribute__((aligned(64)));
static uint8_t g_tx_buf[VNET_BUF_SZ] __attribute__((aligned(64)));

typedef struct {
    int      ready;
    uint16_t io_base;
    uint16_t qsize_rx, qsize_tx;
    uint16_t last_rx_used;
    uint16_t last_tx_used;
    uint8_t  mac[6];
    uint8_t  our_ip[4];
    uint8_t  gw_ip[4];
    uint8_t  gw_mac[6];
    int      gw_arp_resolved;
    uint64_t rx_packets;
    uint64_t tx_packets;
    uint64_t icmp_replies;
    uint64_t last_ping_cycles;
    uint64_t ping_sent_tsc;
} vnet_state_t;

static vnet_state_t g_vnet = {
    .ready = 0,
    .our_ip = {10, 0, 2, 15},
    .gw_ip  = {10, 0, 2, 2},
};

static uint32_t vnet_pci_r32(uint8_t bus, uint8_t slot, uint8_t off) {
    uint32_t addr = (1u << 31) | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) | (off & 0xFC);
    v_outl(0xCF8, addr);
    return v_inl(0xCFC);
}
static void vnet_pci_w32(uint8_t bus, uint8_t slot, uint8_t off, uint32_t val) {
    uint32_t addr = (1u << 31) | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) | (off & 0xFC);
    v_outl(0xCF8, addr);
    v_outl(0xCFC, val);
}

static uint16_t inet_checksum(const void* data, size_t len) {
    const uint8_t* b = (const uint8_t*)data;
    uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2) {
        sum += ((uint32_t)b[i] << 8) | b[i + 1];
    }
    if (len & 1) sum += (uint32_t)b[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

static int virtio_net_send_eth(const uint8_t* frame, uint32_t len) {
    if (!g_vnet.ready || len > VNET_BUF_SZ - sizeof(virtio_net_hdr_t)) return 0;
    for (size_t i = 0; i < sizeof(virtio_net_hdr_t); i++) g_tx_buf[i] = 0;
    for (uint32_t i = 0; i < len; i++) g_tx_buf[sizeof(virtio_net_hdr_t) + i] = frame[i];

    uint16_t idx = g_vq_tx.avail.idx % g_vnet.qsize_tx;
    g_vq_tx.desc[idx].addr  = (uint64_t)(uintptr_t)g_tx_buf;
    g_vq_tx.desc[idx].len   = (uint32_t)sizeof(virtio_net_hdr_t) + len;
    g_vq_tx.desc[idx].flags = 0;
    g_vq_tx.desc[idx].next  = 0;

    g_vq_tx.avail.ring[idx] = idx;
    __asm__ volatile ("mfence" ::: "memory");
    g_vq_tx.avail.idx++;
    __asm__ volatile ("mfence" ::: "memory");
    v_outw((uint16_t)(g_vnet.io_base + 0x10), 1); /* Notify TX queue 1 */
    g_vnet.tx_packets++;
    return 1;
}

static void virtio_net_send_arp_req(const uint8_t target_ip[4]) {
    uint8_t pkt[42];
    for (int i = 0; i < 6; i++) pkt[i] = 0xFF; /* Broadcast */
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_vnet.mac[i];
    pkt[12] = 0x08; pkt[13] = 0x06; /* EtherType ARP */
    pkt[14] = 0x00; pkt[15] = 0x01; /* Ethernet */
    pkt[16] = 0x08; pkt[17] = 0x00; /* IPv4 */
    pkt[18] = 6; pkt[19] = 4;
    pkt[20] = 0x00; pkt[21] = 0x01; /* ARP Request */
    for (int i = 0; i < 6; i++) pkt[22 + i] = g_vnet.mac[i];
    for (int i = 0; i < 4; i++) pkt[28 + i] = g_vnet.our_ip[i];
    for (int i = 0; i < 6; i++) pkt[32 + i] = 0x00;
    for (int i = 0; i < 4; i++) pkt[38 + i] = target_ip[i];
    virtio_net_send_eth(pkt, 42);
}

static void virtio_net_send_ping_gw(uint64_t now_tsc) {
    if (!g_vnet.gw_arp_resolved) {
        virtio_net_send_arp_req(g_vnet.gw_ip);
        return;
    }
    uint8_t pkt[14 + 20 + 16];
    for (int i = 0; i < 6; i++) pkt[i] = g_vnet.gw_mac[i];
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_vnet.mac[i];
    pkt[12] = 0x08; pkt[13] = 0x00; /* IPv4 */

    uint8_t* ip = pkt + 14;
    ip[0] = 0x45; ip[1] = 0x00;
    ip[2] = 0x00; ip[3] = 36; /* Total len = 20 + 16 */
    ip[4] = 0x12; ip[5] = 0x34;
    ip[6] = 0x00; ip[7] = 0x00;
    ip[8] = 64;   ip[9] = 1;  /* ICMP */
    ip[10] = 0;   ip[11] = 0;
    for (int i = 0; i < 4; i++) ip[12 + i] = g_vnet.our_ip[i];
    for (int i = 0; i < 4; i++) ip[16 + i] = g_vnet.gw_ip[i];
    uint16_t ipcs = inet_checksum(ip, 20);
    ip[10] = (uint8_t)(ipcs >> 8); ip[11] = (uint8_t)(ipcs & 0xFF);

    uint8_t* icmp = pkt + 34;
    icmp[0] = 8; icmp[1] = 0; icmp[2] = 0; icmp[3] = 0; /* Echo Request */
    icmp[4] = 0x54; icmp[5] = 0x4B; /* ID "TK" */
    icmp[6] = 0x00; icmp[7] = (uint8_t)(g_vnet.tx_packets & 0xFF);
    for (int i = 8; i < 16; i++) icmp[i] = (uint8_t)('A' + i);
    uint16_t iccs = inet_checksum(icmp, 16);
    icmp[2] = (uint8_t)(iccs >> 8); icmp[3] = (uint8_t)(iccs & 0xFF);

    g_vnet.ping_sent_tsc = now_tsc;
    virtio_net_send_eth(pkt, sizeof(pkt));
}

static void virtio_net_poll(uint64_t now_tsc) {
    if (!g_vnet.ready) return;
    __asm__ volatile ("lfence" ::: "memory");
    while (g_vnet.last_rx_used != g_vq_rx.used.idx) {
        uint16_t slot = g_vnet.last_rx_used % g_vnet.qsize_rx;
        uint32_t desc_id = g_vq_rx.used.ring[slot].id;
        uint32_t pkt_len = g_vq_rx.used.ring[slot].len;
        g_vnet.last_rx_used++;

        if (desc_id < VNET_RX_BUFS && pkt_len > sizeof(virtio_net_hdr_t) + 14) {
            const uint8_t* eth = g_rx_bufs[desc_id] + sizeof(virtio_net_hdr_t);
            uint16_t etype = (uint16_t)(((uint16_t)eth[12] << 8) | eth[13]);
            g_vnet.rx_packets++;

            /* ARP Reply (0x0806, op=2) */
            if (etype == 0x0806 && pkt_len >= sizeof(virtio_net_hdr_t) + 42) {
                uint16_t op = (uint16_t)(((uint16_t)eth[20] << 8) | eth[21]);
                if (op == 2 && eth[28] == g_vnet.gw_ip[0] && eth[29] == g_vnet.gw_ip[1] &&
                    eth[30] == g_vnet.gw_ip[2] && eth[31] == g_vnet.gw_ip[3]) {
                    for (int i = 0; i < 6; i++) g_vnet.gw_mac[i] = eth[22 + i];
                    g_vnet.gw_arp_resolved = 1;
                }
            }
            /* ICMP Echo Reply (0x0800, proto=1, type=0) */
            else if (etype == 0x0800 && eth[23] == 1 && eth[34] == 0) {
                g_vnet.icmp_replies++;
                if (g_vnet.ping_sent_tsc > 0 && now_tsc > g_vnet.ping_sent_tsc) {
                    g_vnet.last_ping_cycles = now_tsc - g_vnet.ping_sent_tsc;
                }
            }
        }

        /* Re-post RX descriptor back into available ring */
        if (desc_id < VNET_RX_BUFS) {
            uint16_t aidx = g_vq_rx.avail.idx % g_vnet.qsize_rx;
            g_vq_rx.avail.ring[aidx] = (uint16_t)desc_id;
            __asm__ volatile ("mfence" ::: "memory");
            g_vq_rx.avail.idx++;
            v_outw((uint16_t)(g_vnet.io_base + 0x10), 0);
        }
    }
}

static int virtio_net_init(void) {
    /* Locate VirtIO-Net PCIe device (vendor 0x1AF4, device 0x1000) */
    for (uint8_t slot = 0; slot < 32; slot++) {
        uint32_t id = vnet_pci_r32(0, slot, 0);
        if ((id & 0xFFFF) != 0x1AF4 || (id >> 16) != 0x1000) continue;

        /* Enable I/O Space + Bus Master DMA in PCI Command register */
        uint32_t cmd = vnet_pci_r32(0, slot, 0x04);
        vnet_pci_w32(0, slot, 0x04, cmd | 0x05u);

        uint32_t bar0 = vnet_pci_r32(0, slot, 0x10);
        if (!(bar0 & 1u)) continue; /* Expect Legacy I/O BAR0 */
        uint16_t io = (uint16_t)(bar0 & ~3u);
        g_vnet.io_base = io;

        /* 1. Reset + Acknowledge + Driver */
        v_outb((uint16_t)(io + 0x12), 0x00);
        v_outb((uint16_t)(io + 0x12), 0x01 | 0x02);

        /* 2. Negotiate VIRTIO_NET_F_MAC (bit 5) only */
        uint32_t host_feat = v_inl((uint16_t)(io + 0x00));
        v_outl((uint16_t)(io + 0x04), host_feat & (1u << 5));

        /* 3. Read real hardware MAC address */
        for (int i = 0; i < 6; i++) g_vnet.mac[i] = v_inb((uint16_t)(io + 0x14 + i));

        /* 4. Setup RX Queue 0 */
        v_outw((uint16_t)(io + 0x0E), 0);
        uint16_t qrx = v_inw((uint16_t)(io + 0x0C));
        if (qrx == 0) return 0;
        g_vnet.qsize_rx = (qrx < VQ_SIZE) ? qrx : VQ_SIZE;
        v_outl((uint16_t)(io + 0x08), (uint32_t)((uintptr_t)&g_vq_rx >> 12));

        /* 5. Setup TX Queue 1 */
        v_outw((uint16_t)(io + 0x0E), 1);
        uint16_t qtx = v_inw((uint16_t)(io + 0x0C));
        if (qtx == 0) return 0;
        g_vnet.qsize_tx = (qtx < VQ_SIZE) ? qtx : VQ_SIZE;
        v_outl((uint16_t)(io + 0x08), (uint32_t)((uintptr_t)&g_vq_tx >> 12));

        /* 6. Pre-post RX DMA buffers */
        for (uint16_t i = 0; i < VNET_RX_BUFS; i++) {
            g_vq_rx.desc[i].addr  = (uint64_t)(uintptr_t)g_rx_bufs[i];
            g_vq_rx.desc[i].len   = VNET_BUF_SZ;
            g_vq_rx.desc[i].flags = 2; /* VRING_DESC_F_WRITE (device writes RX packet) */
            g_vq_rx.desc[i].next  = 0;
            g_vq_rx.avail.ring[i] = i;
        }
        __asm__ volatile ("mfence" ::: "memory");
        g_vq_rx.avail.idx = VNET_RX_BUFS;

        /* 7. Mark DRIVER_OK and kick RX queue */
        v_outb((uint16_t)(io + 0x12), 0x01 | 0x02 | 0x04);
        v_outw((uint16_t)(io + 0x10), 0);

        g_vnet.ready = 1;
        /* Send real ARP request to resolve QEMU gateway 10.0.2.2 immediately */
        virtio_net_send_arp_req(g_vnet.gw_ip);
        return 1;
    }
    return 0;
}
