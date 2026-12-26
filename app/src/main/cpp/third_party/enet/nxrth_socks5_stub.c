#include "nxrth_socks5.h"

int nxrth_socks5_relay_for(intptr_t socket_handle, struct sockaddr_storage* out_addr, int* out_len) {
    (void)socket_handle;
    (void)out_addr;
    (void)out_len;
    return 0;
}

int nxrth_socks5_build_header(const struct sockaddr* target, unsigned char* out, int cap) {
    (void)target;
    (void)out;
    (void)cap;
    return -1;
}

int nxrth_socks5_parse_header(const unsigned char* data, int len, struct sockaddr_storage* src,
                              int* src_len, int* payload_off) {
    (void)data;
    (void)len;
    (void)src;
    (void)src_len;
    (void)payload_off;
    return -1;
}
