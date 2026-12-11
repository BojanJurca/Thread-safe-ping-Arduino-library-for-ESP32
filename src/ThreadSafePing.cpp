/*
    ThreadSafePing.cpp

    This file is part of the ThreadSafe ESP32 Ping class: https://github.com

    The library is based on the work of Jaume Olivé: https://github.com
    and D. Varrel, whose implementation is included in the Arduino Library Manager: https://github.com

    These libraries lack some features:

      - true ThreadSafe support
      - intermediate result reporting
      - IPv6 support (experimental; full IPv6 functionality on Arduino is still limited)

    This library was created to address these limitations and provide a more robust, 
    task-safe ping implementation for ESP32-based ThreadSafe environments.

    Dec 11, 2026, Bojan Jurca

*/

#include "ThreadSafePing.h"
#include <fcntl.h>
#include <string.h>

// constructor with specified target (the one without target specified is in ThreadSafePing.h)
ThreadSafePing_t::ThreadSafePing_t (const char *pingTarget) {
    __errText__ = __resolveTargetName__ (pingTarget);
}

// constructor with specified target (the one without target specified is in ThreadSafePing.h)
ThreadSafePing_t::ThreadSafePing_t (const IPAddress& pingTarget) {
    snprintf (__pingTargetIp__, sizeof (__pingTargetIp__), "%u.%u.%u.%u", pingTarget [0], pingTarget [1], pingTarget [2], pingTarget [3]);
    __errText__ = __resolveTargetName__ (__pingTargetIp__);
}

// returns true if STA is connected or SoftAP is active (prevents LwIP crash when WiFi is not ready)
bool ThreadSafePing_t::__isNetworkAvailable__ () {
    wifi_mode_t mode;
    if (esp_wifi_get_mode (&mode) != ESP_OK)
        return false;

    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA)
        return true;

    return WiFi.isConnected () && WiFi.localIP () != IPAddress (0, 0, 0, 0);
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::__resolveTargetName__ (const char *pingTarget) {
    if (!pingTarget || !*pingTarget)
        return "invalid target";

    if (!__isNetworkAvailable__ ()) // esp32 can crash without this check
        return "not connected";

    // fast path: check if pingTarget is already a numeric IPv4 address (no DNS lookup needed)
    __target_addr_IPv4__ = {};
    __target_addr_IPv4__.sin_family = AF_INET;
    __target_addr_IPv4__.sin_len = sizeof (__target_addr_IPv4__);
    if (inet_pton (AF_INET, pingTarget, &__target_addr_IPv4__.sin_addr) == 1) {
        __isIPv6__ = false;
        strncpy (__pingTargetIp__, pingTarget, sizeof (__pingTargetIp__) - 1);
        __pingTargetIp__ [sizeof (__pingTargetIp__) - 1] = 0;
        return NULL; // OK
    }

    // fast path: check if pingTarget is already a numeric IPv6 address (no DNS lookup needed)
    __target_addr_IPv6__ = {};
    __target_addr_IPv6__.sin6_family = AF_INET6;
    __target_addr_IPv6__.sin6_len = sizeof (__target_addr_IPv6__);
    if (inet_pton (AF_INET6, pingTarget, &__target_addr_IPv6__.sin6_addr) == 1) {
        __isIPv6__ = true;
        strncpy (__pingTargetIp__, pingTarget, sizeof (__pingTargetIp__) - 1);
        __pingTargetIp__ [sizeof (__pingTargetIp__) - 1] = 0;
        return NULL; // OK
    }

    // hostname resolution via DNS
    struct addrinfo hints, *res, *p;
    memset (&hints, 0, sizeof (hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;

    xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
        int e = getaddrinfo (pingTarget, NULL, &hints, &res);
    xSemaphoreGive (getLwIpMutex ());
    if (e)
        return gai_strerror (e);

    bool resolved = false;
    for (p = res; p != NULL; p = p->ai_next) {
        void *addr;
        if (p->ai_family == AF_INET) {
            __isIPv6__ = false;
            struct sockaddr_in *ipv4 = (struct sockaddr_in*) p->ai_addr;
            addr = &(ipv4->sin_addr);
        } else if (p->ai_family == AF_INET6) {
            __isIPv6__ = true;
            struct sockaddr_in6 *ipv6 = (struct sockaddr_in6 *) p->ai_addr;
            addr = &(ipv6->sin6_addr);
        } else {
            continue;
        }
        inet_ntop (p->ai_family, addr, __pingTargetIp__, sizeof (__pingTargetIp__));
        resolved = true;
        break;
    }

    xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
        freeaddrinfo (res);
    xSemaphoreGive (getLwIpMutex ());

    if (!resolved)
        return "invalid network address";

    if (__isIPv6__) {
        __target_addr_IPv6__ = {};
        __target_addr_IPv6__.sin6_family = AF_INET6;
        __target_addr_IPv6__.sin6_len = sizeof (__target_addr_IPv6__);
        if (inet_pton (AF_INET6, __pingTargetIp__, &__target_addr_IPv6__.sin6_addr) <= 0)
            return "invalid network address";
    } else {
        __target_addr_IPv4__ = {};
        __target_addr_IPv4__.sin_family = AF_INET;
        __target_addr_IPv4__.sin_len = sizeof (__target_addr_IPv4__);
        if (inet_pton (AF_INET, __pingTargetIp__, &__target_addr_IPv4__.sin_addr) <= 0)
            return "invalid network address";
    }

    return NULL; // OK
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::ping (const char *pingTarget, int count, int interval, int size, int timeout) {
    __errText__ = __resolveTargetName__ (pingTarget);
    if (__errText__)
        return __errText__;
    return ping (count, interval, size, timeout);
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::ping (const IPAddress& pingTarget, int count, int interval, int size, int timeout) {
    snprintf (__pingTargetIp__, sizeof (__pingTargetIp__), "%u.%u.%u.%u", pingTarget [0], pingTarget [1], pingTarget [2], pingTarget [3]);
    __errText__ = __resolveTargetName__ (__pingTargetIp__);
    if (__errText__)
        return __errText__;
    return ping (count, interval, size, timeout);
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::ping (int count, int interval, int size, int timeout) {
    if (!__isNetworkAvailable__ ())
        return "not connected";

    // check argument values
    if (count < 0) return "invalid value";
    if (interval < 1 || interval > 3600) return "invalid value";
    if (size < (int) sizeof (unsigned long) || size > PING_MAX_SIZE) return "invalid value";
    if (timeout < 1 || timeout > 30) return "invalid value";

    // initialize measuring variables
    __size__ = size;
    __sent__ = __received__ = __lost__ = 0;
    __stopped__ = false;
    __elapsed_time__ = 0;
    __min_time__ = 1e9; // FLT_MAX;
    __max_time__ = 0;
    __mean_time__ = 0;
    __var_time__ = 0;
    __last_mean_time__ = 0;

    // create socket
    xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
        int sockfd = __isIPv6__ ? socket (AF_INET6, SOCK_RAW, IPPROTO_ICMPV6) : socket (AF_INET, SOCK_RAW, IPPROTO_ICMP);
        
        if (sockfd < 0) {
            __errText__ = strerror (errno);
            xSemaphoreGive (getLwIpMutex ());
            return __errText__;
        }

        // make the socket non-blocking, so we can detect time-out later     
        if (fcntl (sockfd, F_SETFL, O_NONBLOCK) == -1) {
            __errText__ = strerror (errno);
            closesocket (sockfd);
            xSemaphoreGive (getLwIpMutex ());
            return __errText__;
        }
    xSemaphoreGive (getLwIpMutex ());

    // begin ping ...
    for (uint16_t seqno = 1; (seqno <= count || count == 0) && !__stopped__; seqno++) {
        unsigned long sendMillis = millis ();

        __errText__ = __ping_send__ (sockfd, seqno, size);
        if (__errText__) {
            xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
                closesocket (sockfd);
            xSemaphoreGive (getLwIpMutex ());
            return __errText__;
        }

        __sent__++;

        int bytesReceived = 0;
        __ping_recv__ (sockfd, &bytesReceived, 1000000UL * timeout);

        if (__getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].received) {
            // Update statistics
            __received__++;
            __elapsed_time__ = (float) __getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].elapsed_time / 1000.0f;

            if (__elapsed_time__ < __min_time__) __min_time__ = __elapsed_time__;
            if (__elapsed_time__ > __max_time__) __max_time__ = __elapsed_time__;

            __last_mean_time__ = __mean_time__;
            __mean_time__ = (((__received__ - 1) * __mean_time__) + __elapsed_time__) / __received__;

            if (__received__ > 1)
                __var_time__ += (__elapsed_time__ - __last_mean_time__) * (__elapsed_time__ - __mean_time__);

        } else {
            __lost__++;
            __elapsed_time__ = 0;
            bytesReceived = 0;
        }

        // report intermediate results 
        onReceive (bytesReceived);

        if (seqno < count || count == 0) {
            while ((millis () - sendMillis < 1000UL * interval) && !__stopped__) {
                // report waiting 
                onWait ();
                delay (10);
            }
        }
    }

    xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
        closesocket (sockfd);
    xSemaphoreGive (getLwIpMutex ());

    if (__received__ == 0)
        __min_time__ = 0;

    return NULL; // OK
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::__ping_send__ (int sockfd, uint16_t seqno, int size) {
    int sent;
    int ping_size;

    if (__isIPv6__) {
        uint8_t packet [sizeof (struct icmp6_echo_hdr) + PING_MAX_SIZE];
        struct icmp6_echo_hdr *iecho = (struct icmp6_echo_hdr *) packet;
        ping_size = sizeof (struct icmp6_echo_hdr) + size;

        // initialize the data structure where the reply information will be stored when it arrives
        __getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET] = { seqno, false, 0 };

        // prepare echo packet
        iecho->type = ICMP6_ECHO_REQUEST;
        iecho->code = 0;
        iecho->chksum = 0;
        iecho->id = sockfd;
        iecho->seqno = seqno;

        // store micros as they are at send time (alignment-safe)
        unsigned long sendMicros = micros ();
        memcpy (packet + sizeof (struct icmp6_echo_hdr), &sendMicros, sizeof (sendMicros));

        // fill the additional data buffer with some data
        for (int i = sizeof (sendMicros); i < size; i++)
            packet [sizeof (struct icmp6_echo_hdr) + i] = (uint8_t) i;

        // calculate checksum
        iecho->chksum = inet_chksum (iecho, ping_size);

        // send the packet
        xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
            sent = sendto (sockfd, iecho, ping_size, 0, (struct sockaddr *) &__target_addr_IPv6__, sizeof (__target_addr_IPv6__));
        xSemaphoreGive (getLwIpMutex ());

    } else {
        uint8_t packet [sizeof (struct icmp_echo_hdr) + PING_MAX_SIZE];
        struct icmp_echo_hdr *iecho = (struct icmp_echo_hdr *) packet;
        ping_size = sizeof (struct icmp_echo_hdr) + size;

        // initialize the structure where the reply information will be stored when it arrives
        __getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET] = { seqno, false, 0 };

        // prepare echo packet
        iecho->type = ICMP_ECHO;
        iecho->code = 0;
        iecho->chksum = 0;
        iecho->id = sockfd;
        iecho->seqno = seqno;

        // store micros as they are at send time (alignment-safe)
        unsigned long sendMicros = micros ();
        memcpy (packet + sizeof (struct icmp_echo_hdr), &sendMicros, sizeof (sendMicros));

        // fill the additional data buffer with some data
        for (int i = sizeof (sendMicros); i < size; i++)
            packet [sizeof (struct icmp_echo_hdr) + i] = (uint8_t) i;

        // calculate checksum
        iecho->chksum = inet_chksum (iecho, ping_size);

        // send the packet
        xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
            sent = sendto (sockfd, iecho, ping_size, 0, (struct sockaddr *) &__target_addr_IPv4__, sizeof (__target_addr_IPv4__));
        xSemaphoreGive (getLwIpMutex ());
    }

    if (sent != ping_size)
        return "couldn't sendto";

    return NULL; // OK
}

// returns error text or NULL if OK
const char *ThreadSafePing_t::__ping_recv__ (int sockfd, int *bytes, unsigned long timeoutMicros) {
    char buf [sizeof (struct ip_hdr) + 40 + sizeof (struct icmp6_echo_hdr) + PING_MAX_SIZE];

    struct sockaddr_in  from_addr_IPv4;
    struct sockaddr_in6 from_addr_IPv6;
    socklen_t fromlen;

    unsigned long startMicros = micros ();

    // receive the echo packet
    while (true) {

        // did some other process pick up our echo reply and already done the job for us? 
        if (__getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].received)
            return NULL; // OK

        // read echo packet without waiting
        xSemaphoreTake (getLwIpMutex (), portMAX_DELAY);
            if (__isIPv6__) {
                fromlen = sizeof (from_addr_IPv6);
                *bytes = recvfrom (sockfd, buf, sizeof (buf), 0, (struct sockaddr *) &from_addr_IPv6, &fromlen);
            } else {
                fromlen = sizeof (from_addr_IPv4);
                *bytes = recvfrom (sockfd, buf, sizeof (buf), 0, (struct sockaddr *) &from_addr_IPv4, &fromlen);
            }
        xSemaphoreGive (getLwIpMutex ());

        if (*bytes <= 0) {
            if ((errno == EAGAIN || errno == ENAVAIL) && (micros () - startMicros < timeoutMicros)) {
                delay (1);
                continue;
            }
            return "timeout";
        }

        // did we get at least all the data that we need?
        byte type;
        int id;
        uint16_t seqno;
        unsigned long sentMicros;

        if (__isIPv6__) {
            if (*bytes < (int) (40 + sizeof (struct icmp6_echo_hdr) + sizeof (unsigned long)))
                continue;

            // get the echo
            struct icmp6_echo_hdr *iecho = (struct icmp6_echo_hdr *) (buf + 40);

            type = iecho->type;
            id = iecho->id;
            seqno = iecho->seqno;
            memcpy (&sentMicros, ((char *) iecho) + sizeof (struct icmp6_echo_hdr), sizeof (sentMicros));

            // subtract IPv6 internet header and struct icmp6_echo_hdr header from *bytes
            *bytes -= (40 + sizeof (struct icmp6_echo_hdr));

        } else {
            struct ip_hdr *iphdr = (struct ip_hdr*) buf;
            int iphdr_len = IPH_HL (iphdr) * 4;

            if (*bytes < (int) (iphdr_len + sizeof (struct icmp_echo_hdr) + sizeof (unsigned long)))
                continue;

            // get the echo
            struct icmp_echo_hdr *iecho = (struct icmp_echo_hdr *) (buf + iphdr_len);

            type = iecho->type;
            id = iecho->id;
            seqno = iecho->seqno;
            memcpy (&sentMicros, ((char *) iecho) + sizeof (struct icmp_echo_hdr), sizeof (sentMicros));

            // subtract IPv4 internet header and icmp_echo_hdr from *bytes
            *bytes -= (iphdr_len + sizeof (struct icmp_echo_hdr));
        }

        // check if this is a reply we expected
        if (id < LWIP_SOCKET_OFFSET || id >= LWIP_SOCKET_OFFSET + MEMP_NUM_NETCONN || !(type == ICMP_ER || type == ICMP6_ECHO_REPLY))
            continue;

        // now we should consider several options:

        // did we pick up the echo packet that was sent through the socket sockfd?
        if (id == sockfd) {

            // did we pick up the echo packet with the latest sequence number?
            if (__getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].seqno == seqno) {
                // write information about the reply in the data structure
                __getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].elapsed_time = micros () - sentMicros;
                __getPingReplies__ () [sockfd - LWIP_SOCKET_OFFSET].received = true;
                return NULL; // OK
            } // else the sequence numbers do not match, ignore this echo packet, its time-out has probably already been reported
        } else {    // we picked up an echo packet that was sent from another socket
            // did we pick up the echo packet with the latest sequence number?
            if (__getPingReplies__ () [id - LWIP_SOCKET_OFFSET].seqno == seqno) {
                // write information about the reply in the data structure
                __getPingReplies__ () [id - LWIP_SOCKET_OFFSET].elapsed_time = micros () - sentMicros;
                __getPingReplies__ () [id - LWIP_SOCKET_OFFSET].received = true;
                // do not return now, continue waiting for the right echo packet
            } // else the sequence numbers do not match, ignore this echo packet, its time-out has probably already been reported
        }
    }
}
