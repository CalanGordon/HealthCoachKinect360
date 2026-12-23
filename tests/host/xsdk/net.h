// Stands in for xsdk's net.h where src/link.c is tested on GitHub's machine (tests/link_host.c).
#ifndef HOST_XSDK_NET_H
#define HOST_XSDK_NET_H

#include <netinet/in.h>
#include <stdint.h>

typedef struct {
	uint8_t stream_sockets;
	uint8_t datagram_sockets;
	uint8_t receive_kb;
	uint8_t send_kb;
} XsdkNetworkLimits;

extern const XsdkNetworkLimits xsdk_network_limits;

int xsdk_net_address(struct in_addr *address);

#endif
