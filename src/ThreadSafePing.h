/*
    ThreadSafePing.h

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

#ifndef __ThreadSafePing_H__
    #define __ThreadSafePing_H__

    #include <WiFi.h>
    #include <esp_wifi.h>
    #include <errno.h>
    #include <lwip/netdb.h>
    #include <lwip/inet_chksum.h>
    #include <lwip/ip.h>
    #include <lwip/icmp.h>
    #include <LwIpMutex.h>
    #include <gai_strerror.h>

    #ifndef ICMP6_TYPES_H
        #define ICMP6_ECHO_REQUEST 128
        #define ICMP6_ECHO_REPLY   129
    #endif

    #ifndef EAGAIN
        #define EAGAIN 11
    #endif
    #ifndef ENAVAIL
        #define ENAVAIL 119
    #endif

    #ifndef PING_DEFAULT_COUNT
        #define PING_DEFAULT_COUNT     10
    #endif
    #ifndef PING_DEFAULT_INTERVAL
        #define PING_DEFAULT_INTERVAL  1
    #endif
    #ifndef PING_DEFAULT_SIZE
        #define PING_DEFAULT_SIZE     32
    #endif
    #ifndef PING_DEFAULT_TIMEOUT
        #define PING_DEFAULT_TIMEOUT   1
    #endif

    #ifndef PING_MAX_SIZE
        #define PING_MAX_SIZE        256
    #endif

    class ThreadSafePing_t {

        private:
            bool __isIPv6__ = false;
            char __pingTargetIp__ [INET6_ADDRSTRLEN] = "";

            struct sockaddr_in  __target_addr_IPv4__ = {};
            struct sockaddr_in6 __target_addr_IPv6__ = {};

            const char *__errText__ = nullptr;

            int __size__ = 0;
            uint32_t __sent__ = 0;
            uint32_t __received__ = 0;
            uint32_t __lost__ = 0;
            bool __stopped__ = false;

            float __elapsed_time__ = 0;
            float __min_time__ = 0;
            float __max_time__ = 0;
            float __mean_time__ = 0;
            float __var_time__ = 0;
            float __last_mean_time__ = 0;

            struct __pingReply_t__ {
                uint16_t seqno;
                bool received;
                unsigned long elapsed_time;
            };

            // internal data structure - one record per each available socket - Meyers singleton
            inline __pingReply_t__* __getPingReplies__ () {
                static __pingReply_t__ pingReplies [MEMP_NUM_NETCONN] = {};
                return pingReplies;
            }

            bool __isNetworkAvailable__ ();
            const char *__resolveTargetName__ (const char *pingTarget);
            const char *__ping_send__ (int sockfd, uint16_t seqno, int size);
            const char *__ping_recv__ (int sockfd, int *bytes, unsigned long timeoutMicros);

        public:
            ThreadSafePing_t () {}
            ThreadSafePing_t (const char *pingTarget);
            ThreadSafePing_t (const IPAddress& pingTarget);

            const char *ping (const char *pingTarget, int count = PING_DEFAULT_COUNT,
                              int interval = PING_DEFAULT_INTERVAL,
                              int size = PING_DEFAULT_SIZE,
                              int timeout = PING_DEFAULT_TIMEOUT);

            const char *ping (const IPAddress& pingTarget, int count = PING_DEFAULT_COUNT,
                              int interval = PING_DEFAULT_INTERVAL,
                              int size = PING_DEFAULT_SIZE,
                              int timeout = PING_DEFAULT_TIMEOUT);

            // if the target is set by constructor
            const char *ping (int count = PING_DEFAULT_COUNT,
                              int interval = PING_DEFAULT_INTERVAL,
                              int size = PING_DEFAULT_SIZE,
                              int timeout = PING_DEFAULT_TIMEOUT);

            inline char *target () { return __pingTargetIp__; }
            inline int size () { return __size__; }
            inline void stop () { __stopped__ = true; }

            inline uint32_t sent () { return __sent__; }
            inline uint32_t received () { return __received__; }
            inline uint32_t lost () { return __lost__; }
            inline float elapsed_time () { return __elapsed_time__; }
            inline float min_time () { return __min_time__; }
            inline float max_time () { return __max_time__; }
            inline float mean_time () { return __mean_time__; }
            inline float var_time () { return __var_time__; }

            inline const char *errText () { return __errText__; }

            virtual void onReceive (int bytes) {}
            virtual void onWait () {}
    };

#endif