/* SPDX-License-Identifier: GPL-3.0-only */
#include "smk_rtp_midi.h"
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int ports[2] = {-1, -1};
static volatile sig_atomic_t stopping;

static void stop(int signal)
{
    (void)signal;
    stopping=1;
}

static uint64_t ticks(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC,&now);
    return (uint64_t)now.tv_sec*10000u + now.tv_nsec/100000u;
}

static void transmit(void *context,unsigned port,SmkRtpPeer peer,const uint8_t *packet,size_t size)
{
    (void)context;
    struct sockaddr_in target={.sin_family=AF_INET,.sin_port=htons(peer.port)};
    target.sin_addr.s_addr=peer.address;
    sendto(ports[port],packet,size,0,(const struct sockaddr *)&target,sizeof target);
}

static bool open_ports(unsigned port)
{
    for (unsigned i=0;i<2;i++) {
        ports[i]=socket(AF_INET,SOCK_DGRAM,0);
        struct sockaddr_in address={.sin_family=AF_INET,.sin_port=htons(port+i)};
        if (ports[i]<0 || bind(ports[i],(const struct sockaddr *)&address,sizeof address)<0)
            return false;
    }
    return true;
}

static void show_addresses(unsigned port)
{
    struct ifaddrs *interfaces;
    if (getifaddrs(&interfaces)!=0) return;
    for (struct ifaddrs *it=interfaces;it;it=it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family!=AF_INET) continue;
        const struct sockaddr_in *address=(const struct sockaddr_in *)it->ifa_addr;
        if (ntohl(address->sin_addr.s_addr)>>24!=127)
            printf("  %s  %s:%u\n",it->ifa_name,inet_ntoa(address->sin_addr),port);
    }
    freeifaddrs(interfaces);
}

int main(int argc,char **argv)
{
    unsigned port=5004;
    if (argc==2) {
        char *end;
        unsigned long value=strtoul(argv[1],&end,10);
        if (*end || !value || value>=65535) return 2;
        port=value;
    } else if (argc>2) return 2;
    if (!open_ports(port)) {
        perror("Não foi possível abrir as portas UDP");
        return 1;
    }
    printf("No Pocket Studio, abra SYS e informe o endereço do Mac. Ctrl+C encerra.\n");
    show_addresses(port);
    printf("Aguardando conexão nas portas UDP %u/%u.\n",port,port+1);
    fflush(stdout);
    signal(SIGINT,stop);
    signal(SIGTERM,stop);
    const uint64_t origin=ticks();
    SmkRtpMidi rtp={.send=transmit,.identity=(uint32_t)origin ^ 0x534d4b54};
    struct pollfd waiting[]={{ports[0],POLLIN,0},{ports[1],POLLIN,0}};
    bool was_connected=false;
    uint64_t next_note=0;
    unsigned step=0;
    static const uint8_t phrase[]={60,64,67,72};
    while (!stopping) {
        if (poll(waiting,2,20)<0 && errno!=EINTR) break;
        const uint64_t now=ticks()-origin;
        for (unsigned i=0;i<2;i++) if (waiting[i].revents&POLLIN) {
            uint8_t packet[2048];
            struct sockaddr_in peer;
            socklen_t length=sizeof peer;
            const ssize_t size=recvfrom(ports[i],packet,sizeof packet,MSG_DONTWAIT,
                                        (struct sockaddr *)&peer,&length);
            if (size>0 && length>=sizeof peer)
                smk_rtp_receive(&rtp,i,(SmkRtpPeer){peer.sin_addr.s_addr,ntohs(peer.sin_port)},
                                packet,size,now/10,now);
        }
        smk_rtp_poll(&rtp,now/10);
        if (rtp.connected!=was_connected) {
            puts(rtp.connected ? "Conectado. Enviando uma frase de teste no canal 1." : "Desconectado.");
            fflush(stdout);
            next_note=now;
            step=0;
            was_connected=rtp.connected;
        }
        if (rtp.connected && now>=next_note) {
            const unsigned note=phrase[(step/2)%4];
            const bool on=!(step%2);
            smk_rtp_message(&rtp,on ? 0x90 : 0x80,note,on ? 100 : 0,now);
            next_note=now+(on ? 2800 : step%8==7 ? 14500 : 1000);
            step++;
        }
    }
    smk_rtp_stop(&rtp);
    close(ports[0]);
    close(ports[1]);
    return 0;
}
