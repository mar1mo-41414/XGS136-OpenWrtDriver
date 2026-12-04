// pcapdump: AF_PACKET で指定 IF のフレームを数件ダンプする
// Usage: pcapdump <ifname> <count>
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <net/ethernet.h>
#include <arpa/inet.h>

int main(int argc, char **argv) { setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) { fprintf(stderr, "usage: %s <ifname> <count>\n", argv[0]); return 2; }
    const char *ifname = argv[1];
    int want = atoi(argv[2]);

    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd < 0) { perror("socket"); return 1; }

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) { perror("SIOCGIFINDEX"); return 1; }

    struct sockaddr_ll sll;
    memset(&sll, 0, sizeof(sll));
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(ETH_P_ALL);
    sll.sll_ifindex = ifr.ifr_ifindex;
    if (bind(fd, (struct sockaddr *)&sll, sizeof(sll)) < 0) { perror("bind"); return 1; }

    struct timeval tv = { .tv_sec = 15, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    unsigned char buf[4096];
    int got = 0;
    while (got < want) {
        struct sockaddr_ll from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) { printf("(timeout)\n"); break; }
            perror("recvfrom"); break;
        }
        printf("frame %d len=%zd dir=%s proto=0x%04x src=%02x:%02x:%02x:%02x:%02x:%02x dst=%02x:%02x:%02x:%02x:%02x:%02x\n",
               got, n, from.sll_pkttype == PACKET_OUTGOING ? "OUT" : "IN",
               ntohs(from.sll_protocol),
               buf[6], buf[7], buf[8], buf[9], buf[10], buf[11],
               buf[0], buf[1], buf[2], buf[3], buf[4], buf[5]);
        size_t show = n < 64 ? (size_t)n : 64;
        for (size_t i = 0; i < show; i += 16) {
            printf("  %04zx  ", i);
            for (size_t j = 0; j < 16 && i + j < show; j++) printf("%02x ", buf[i + j]);
            printf("\n");
        }
        got++;
    }
    close(fd);
    return 0;
}
