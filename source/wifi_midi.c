/* SPDX-License-Identifier: GPL-3.0-only */
#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>
#include "wifi_midi.h"

enum { SOC_BYTES = 0x100000, DATAGRAM_LIMIT = 2048, PACKETS_PER_FRAME = 12 };
static struct {
    RtpMidi session;
    struct sockaddr_in peer[2];
    int socket[2];
    void *buffer;
    bool soc, show_address;
    char detail[58];
} wifi = {.socket = {-1, -1}};

static bool parse_endpoint(const char *text, struct in_addr *address, unsigned *port)
{
    char ip[16];
    int consumed = 0;
    *port = 5004;
    if (sscanf(text, "%15[0-9.]%n", ip, &consumed) != 1 ||
        inet_pton(AF_INET, ip, address) != 1 || !address->s_addr) return false;
    const char *suffix = text + consumed;
    if (!*suffix) return true;
    if (*suffix++ != ':' || *suffix < '0' || *suffix > '9') return false;
    char *end;
    unsigned long value = strtoul(suffix, &end, 10);
    if (*end || !value || value >= 65535) return false;
    *port = value;
    return true;
}

bool wifi_midi_endpoint(const char *text)
{
    struct in_addr address;
    unsigned port;
    return parse_endpoint(text, &address, &port);
}

const char *wifi_midi_detail(void)
{
    return wifi.detail;
}

static uint64_t clock_ticks(void)
{
    const uint64_t ticks = svcGetSystemTick();
    return ticks / (SYSCLOCK_ARM11 / 10000u);
}

static void send_packet(void *context, RtpPort port, const uint8_t *bytes, size_t size)
{
    (void)context;
    if (sendto(wifi.socket[port], bytes, size, 0,
               (const struct sockaddr *)&wifi.peer[port], sizeof wifi.peer[port])<0)
        snprintf(wifi.detail,sizeof wifi.detail,"UDP TX %s: errno %d",port ? "data" : "control",errno);
    else if (wifi.session.state!=RTP_CONNECTED)
        snprintf(wifi.detail,sizeof wifi.detail,"Waiting for %s reply",port ? "data" : "control");
}

static bool open_peer(RtpPort port, struct in_addr address, unsigned number,unsigned local_port)
{
    wifi.peer[port] = (struct sockaddr_in){.sin_family = AF_INET, .sin_addr = address,
                                         .sin_port = htons(number)};
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    wifi.socket[port] = fd;
    if (fd<0) {
        snprintf(wifi.detail,sizeof wifi.detail,"UDP socket: errno %d",errno);
        return false;
    }
    struct sockaddr_in local = {.sin_family = AF_INET, .sin_port = htons(local_port)};
    if (bind(fd,(const struct sockaddr *)&local,sizeof local)<0) {
        snprintf(wifi.detail,sizeof wifi.detail,"UDP bind %u: errno %d",local_port,errno);
        return false;
    }
    const int flags=fcntl(fd,F_GETFL,0);
    fcntl(fd,F_SETFL,(flags<0 ? 0 : flags)|O_NONBLOCK);
    return true;
}

void wifi_midi_stop(void)
{
    rtp_midi_stop(&wifi.session);
    for (unsigned port = 0; port < 2; port++) {
        if (wifi.socket[port] >= 0) close(wifi.socket[port]);
        wifi.socket[port] = -1;
    }
    if (wifi.soc) socExit();
    wifi.soc = false;
    wifi.show_address=false;
    free(wifi.buffer);
    wifi.buffer = NULL;
}

bool wifi_midi_start(const char *text, RtpCallbacks callbacks)
{
    struct in_addr address;
    unsigned port;
    if (!parse_endpoint(text, &address, &port)) {
        snprintf(wifi.detail,sizeof wifi.detail,"Invalid peer IPv4 address");
        return false;
    }
    wifi_midi_stop();
    wifi.buffer = memalign(0x1000, SOC_BYTES);
    if (!wifi.buffer) {
        snprintf(wifi.detail,sizeof wifi.detail,"SOC: no memory for network buffer");
        return false;
    }
    const Result result=socInit(wifi.buffer,SOC_BYTES);
    wifi.soc=R_SUCCEEDED(result);
    if (!wifi.soc) {
        snprintf(wifi.detail,sizeof wifi.detail,"SOC init: %08lX",(unsigned long)(uint32_t)result);
        wifi_midi_stop();
        return false;
    }
    bool ports_open=false;
    /* On libctru, use explicit local ports as FM13DS does. Keep them
     * consecutive without depending on ephemeral bind or getsockname. */
    for (unsigned control=5004;control<5020 && !ports_open;control+=2) {
        ports_open=open_peer(RTP_CONTROL,address,port,control) &&
                   open_peer(RTP_DATA,address,port+1,control+1);
        if (!ports_open)
            for (unsigned slot=0;slot<2;slot++) {
                if (wifi.socket[slot]>=0) close(wifi.socket[slot]);
                wifi.socket[slot]=-1;
            }
    }
    if (!ports_open) {
        wifi_midi_stop();
        return false;
    }
    callbacks.send = send_packet;
    const uint64_t seed = svcGetSystemTick();
    rtp_midi_start(&wifi.session, callbacks, (uint32_t)(seed >> 7) ^ 0x534d4b33u,
                   (uint32_t)seed, clock_ticks());
    return true;
}

bool wifi_midi_open(void)
{
    return wifi.soc;
}

const char *wifi_midi_poll(void)
{
    if (!wifi.soc) return "OFF";
    const uint64_t now = clock_ticks();
    for (int port = RTP_CONTROL; port <= RTP_DATA; port++) {
        for (int i = 0; i < PACKETS_PER_FRAME; i++) {
            uint8_t bytes[DATAGRAM_LIMIT];
            struct sockaddr_in from;
            socklen_t length = sizeof from;
            const int size = recvfrom(wifi.socket[port], bytes, sizeof bytes, MSG_DONTWAIT,
                                      (struct sockaddr *)&from, &length);
            if (size <= 0) break;
            if ((size_t)size < sizeof bytes && length >= sizeof from &&
                from.sin_addr.s_addr == wifi.peer[port].sin_addr.s_addr &&
                from.sin_port == wifi.peer[port].sin_port)
                rtp_midi_receive(&wifi.session, port, bytes, size, now);
        }
    }
    rtp_midi_poll(&wifi.session, now);
    if (wifi.session.state == RTP_FAILED) {
        wifi_midi_stop();
        return "RETRYING";
    }
    if (wifi.session.state==RTP_CONNECTED) {
        if (!wifi.show_address) {
            const struct in_addr local={.s_addr=(uint32_t)gethostid()};
            snprintf(wifi.detail,sizeof wifi.detail,"3DS IP %s",inet_ntoa(local));
            wifi.show_address=true;
        }
        return "CONNECTED";
    }
    return "CONNECTING";
}
