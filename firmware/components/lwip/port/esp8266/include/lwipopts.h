/*
 * SPDX-FileCopyrightText: 2001-2003 Swedish Institute of Computer Science
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * SPDX-FileContributor: 2015-2026 Espressif Systems (Shanghai) CO LTD
 */

#ifndef LWIP_HDR_ESP_LWIPOPTS_H
#define LWIP_HDR_ESP_LWIPOPTS_H

#include "sdkconfig.h"

#include <stdbool.h>
#include <string.h>     // For memcpy
#include <stdlib.h>     // For malloc/free
#include <time.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/fcntl.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/select.h>
#include <sys/poll.h>
#include "esp_task.h"
#include "esp_libc.h"
#include "esp_system.h"
#include "sntp/sntp_get_set_time.h"
#include "sockets_ext.h"
#include "arch/sys_arch.h"
#include "netif/dhcp_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Backward-compatibility fallbacks when building against a legacy ESP8266 sdkconfig.h
 * that has not yet been regenerated with the updated lwIP Kconfig.
 */
#ifndef CONFIG_LWIP_ENABLE
#ifndef CONFIG_LWIP_IPV4
#define CONFIG_LWIP_IPV4 1
#endif
#ifndef CONFIG_LWIP_ICMP
#define CONFIG_LWIP_ICMP 1
#endif
#ifndef CONFIG_LWIP_DHCPS
#define CONFIG_LWIP_DHCPS 1
#endif
#ifndef CONFIG_LWIP_HOOK_TCP_ISN_DEFAULT
#define CONFIG_LWIP_HOOK_TCP_ISN_DEFAULT 1
#endif
#ifndef CONFIG_LWIP_HOOK_IP6_ROUTE_NONE
#define CONFIG_LWIP_HOOK_IP6_ROUTE_NONE 1
#endif
#ifndef CONFIG_LWIP_HOOK_ND6_GET_GW_NONE
#define CONFIG_LWIP_HOOK_ND6_GET_GW_NONE 1
#endif
#ifndef CONFIG_LWIP_HOOK_IP6_SELECT_SRC_ADDR_NONE
#define CONFIG_LWIP_HOOK_IP6_SELECT_SRC_ADDR_NONE 1
#endif
#ifndef CONFIG_LWIP_HOOK_NETCONN_EXT_RESOLVE_NONE
#define CONFIG_LWIP_HOOK_NETCONN_EXT_RESOLVE_NONE 1
#endif
#ifndef CONFIG_LWIP_HOOK_IP6_INPUT_NONE
#define CONFIG_LWIP_HOOK_IP6_INPUT_NONE 1
#endif
#ifndef CONFIG_LWIP_HOOK_DHCP_EXTRA_OPTION_NONE
#define CONFIG_LWIP_HOOK_DHCP_EXTRA_OPTION_NONE 1
#endif
#endif /* !CONFIG_LWIP_ENABLE */

#ifndef CONFIG_LWIP_LOCAL_HOSTNAME
#define CONFIG_LWIP_LOCAL_HOSTNAME "espressif"
#endif
#ifndef CONFIG_LWIP_IP_DEFAULT_TTL
#define CONFIG_LWIP_IP_DEFAULT_TTL 64
#endif
#ifndef CONFIG_LWIP_IP_REASS_MAX_PBUFS
#define CONFIG_LWIP_IP_REASS_MAX_PBUFS 10
#endif
#ifndef CONFIG_LWIP_DNS_MAX_HOST_IP
#define CONFIG_LWIP_DNS_MAX_HOST_IP 1
#endif
#ifndef CONFIG_LWIP_DNS_MAX_SERVERS
#define CONFIG_LWIP_DNS_MAX_SERVERS 3
#endif
#ifndef CONFIG_LWIP_DHCP_OPTIONS_LEN
#define CONFIG_LWIP_DHCP_OPTIONS_LEN 68
#endif
#ifndef CONFIG_LWIP_DHCP_COARSE_TIMER_SECS
#define CONFIG_LWIP_DHCP_COARSE_TIMER_SECS 1
#endif
#ifndef CONFIG_LWIP_TCP_FIN_WAIT_TIMEOUT
#define CONFIG_LWIP_TCP_FIN_WAIT_TIMEOUT 20000
#endif
#ifndef CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS
#define CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS 4
#endif
#ifndef CONFIG_LWIP_TCP_OOSEQ_TIMEOUT
#define CONFIG_LWIP_TCP_OOSEQ_TIMEOUT 6
#endif
#ifndef CONFIG_LWIP_IPV6_NUM_ADDRESSES
#define CONFIG_LWIP_IPV6_NUM_ADDRESSES 3
#endif
#ifndef CONFIG_LWIP_IPV6_RDNSS_MAX_DNS_SERVERS
#define CONFIG_LWIP_IPV6_RDNSS_MAX_DNS_SERVERS 0
#endif
#ifndef CONFIG_LWIP_IPV6_ND6_NUM_PREFIXES
#define CONFIG_LWIP_IPV6_ND6_NUM_PREFIXES 5
#endif
#ifndef CONFIG_LWIP_IPV6_ND6_NUM_ROUTERS
#define CONFIG_LWIP_IPV6_ND6_NUM_ROUTERS 3
#endif
#ifndef CONFIG_LWIP_IPV6_ND6_NUM_DESTINATIONS
#define CONFIG_LWIP_IPV6_ND6_NUM_DESTINATIONS 10
#endif
#ifndef CONFIG_LWIP_IPV6_DUP_DETECT_ATTEMPTS
#define CONFIG_LWIP_IPV6_DUP_DETECT_ATTEMPTS 1
#endif
#ifndef CONFIG_LWIP_IPV6_ND6_NUM_ROUTE_INFO
#define CONFIG_LWIP_IPV6_ND6_NUM_ROUTE_INFO 0
#endif
#ifndef CONFIG_LWIP_GARP_TMR_INTERVAL
#define CONFIG_LWIP_GARP_TMR_INTERVAL 60
#endif
#ifndef CONFIG_LWIP_SNTP_MAX_SERVERS
#define CONFIG_LWIP_SNTP_MAX_SERVERS CONFIG_LWIP_DHCP_MAX_NTP_SERVERS
#endif
#ifndef CONFIG_LWIP_TCP_ACCEPTMBOX_SIZE
#define CONFIG_LWIP_TCP_ACCEPTMBOX_SIZE 6
#endif
#ifndef CONFIG_LWIP_TCP_HIGH_SPEED_RETRANSMISSION
#define CONFIG_LWIP_TCP_HIGH_SPEED_RETRANSMISSION 1
#endif

/*
   -----------------------------------------------
   ---------- Platform specific locking ----------
   -----------------------------------------------
*/

#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING
#define LWIP_TCPIP_CORE_LOCKING         1
#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING_INPUT
#define LWIP_TCPIP_CORE_LOCKING_INPUT   1
#else
#define LWIP_TCPIP_CORE_LOCKING_INPUT   0
#endif
#define LOCK_TCPIP_CORE()     do { sys_mutex_lock(&lock_tcpip_core); sys_thread_tcpip(LWIP_CORE_LOCK_MARK_HOLDER); } while(0)
#define UNLOCK_TCPIP_CORE()   do { sys_thread_tcpip(LWIP_CORE_LOCK_UNMARK_HOLDER); sys_mutex_unlock(&lock_tcpip_core);  } while(0)
#ifdef CONFIG_LWIP_CHECK_THREAD_SAFETY
#define LWIP_ASSERT_CORE_LOCKED() do { LWIP_ASSERT("Required to lock TCPIP core functionality!", sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER)); } while(0)
#endif /* CONFIG_LWIP_CHECK_THREAD_SAFETY */
#else
#define LWIP_TCPIP_CORE_LOCKING         0
#define LWIP_TCPIP_CORE_LOCKING_INPUT   0
#ifdef CONFIG_LWIP_CHECK_THREAD_SAFETY
#define LWIP_ASSERT_CORE_LOCKED()     do { LWIP_ASSERT("Required to run in TCPIP context!", sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER)); } while(0)
#endif /* CONFIG_LWIP_CHECK_THREAD_SAFETY */
#endif /* CONFIG_LWIP_TCPIP_CORE_LOCKING */

#define LWIP_MARK_TCPIP_THREAD() sys_thread_tcpip(LWIP_CORE_MARK_TCPIP_TASK)

/**
 * SYS_LIGHTWEIGHT_PROT==1: if you want inter-task protection for certain
 * critical regions during buffer allocation, deallocation and memory
 * allocation and deallocation.
 */
#define SYS_LIGHTWEIGHT_PROT            1

#define MEMCPY(dst,src,len)             memcpy(dst,src,len)
#define SMEMCPY(dst,src,len)            memcpy(dst,src,len)

#define LWIP_RAND                       esp_random

/*
   ------------------------------------
   ---------- Memory options ----------
   ------------------------------------
*/

#define MEM_LIBC_MALLOC                 1
#define MEMP_MEM_MALLOC                 1
#define MEM_ALIGNMENT                   4

#define mem_clib_free(s)                heap_caps_free(s)
#define mem_clib_malloc(s)              heap_caps_malloc(s, MALLOC_CAP_8BIT)
#define mem_clib_calloc(n, s)           heap_caps_calloc(n, s, MALLOC_CAP_8BIT)

/*
   ------------------------------------------------
   ---------- Internal Memory Pool Sizes ----------
   ------------------------------------------------
*/

#define MEMP_NUM_NETCONN                CONFIG_LWIP_MAX_SOCKETS
#define MEMP_NUM_RAW_PCB                CONFIG_LWIP_MAX_RAW_PCBS
#define MEMP_NUM_TCP_PCB                CONFIG_LWIP_MAX_ACTIVE_TCP
#define MEMP_NUM_TCP_PCB_LISTEN         CONFIG_LWIP_MAX_LISTENING_TCP
#define MEMP_NUM_UDP_PCB                CONFIG_LWIP_MAX_UDP_PCBS

/*
   --------------------------------
   ---------- ARP options ---------
   --------------------------------
*/

#define ARP_QUEUEING                    1

#ifdef CONFIG_LWIP_DHCPS_STATIC_ENTRIES
#define ETHARP_SUPPORT_STATIC_ENTRIES   1
#else
#define ETHARP_SUPPORT_STATIC_ENTRIES   0
#endif

#ifdef CONFIG_LWIP_ETHARP_TRUST_IP_MAC
#define ETHARP_TRUST_IP_MAC             CONFIG_LWIP_ETHARP_TRUST_IP_MAC
#else
#define ETHARP_TRUST_IP_MAC             1
#endif

/*
   --------------------------------
   ---------- IP options ----------
   --------------------------------
*/

#if CONFIG_LWIP_IPV4
#define LWIP_IPV4                       1
#else
#define LWIP_IPV4                       0
#endif

#if CONFIG_LWIP_IP4_REASSEMBLY
#define IP_REASSEMBLY                   1
#else
#define IP_REASSEMBLY                   0
#endif

#if CONFIG_LWIP_IP4_FRAG
#define IP_FRAG                         1
#else
#define IP_FRAG                         0
#endif

#if CONFIG_LWIP_IP_FORWARD
#define IP_FORWARD                      1
#else
#define IP_FORWARD                      0
#endif

#if CONFIG_LWIP_IPV4_NAPT && IP_FORWARD
#define IP_NAPT                         1
#ifdef CONFIG_LWIP_IPV4_NAPT_PORTMAP
#define IP_NAPT_PORTMAP                 1
#else
#define IP_NAPT_PORTMAP                 0
#endif
#else
#define IP_NAPT                         0
#endif

#define IP_REASS_MAXAGE                 3
#define IP_REASS_MAX_PBUFS              CONFIG_LWIP_IP_REASS_MAX_PBUFS
#define IP_DEFAULT_TTL                  CONFIG_LWIP_IP_DEFAULT_TTL

/*
   ----------------------------------
   ---------- ICMP options ----------
   ----------------------------------
*/

#if CONFIG_LWIP_ICMP
#define LWIP_ICMP                       1
#else
#define LWIP_ICMP                       0
#endif

#if CONFIG_LWIP_BROADCAST_PING
#define LWIP_BROADCAST_PING             1
#else
#define LWIP_BROADCAST_PING             0
#endif

#if CONFIG_LWIP_MULTICAST_PING
#define LWIP_MULTICAST_PING             1
#else
#define LWIP_MULTICAST_PING             0
#endif

/*
   ---------------------------------
   ---------- RAW options ----------
   ---------------------------------
*/

#define LWIP_RAW                        1

/*
   ----------------------------------
   ---------- DHCP options ----------
   ----------------------------------
*/

#if LWIP_IPV4
#define LWIP_DHCP                       1

#ifdef CONFIG_LWIP_DHCP_DOES_ARP_CHECK
#define DHCP_DOES_ARP_CHECK             1
#define LWIP_DHCP_DOES_ACD_CHECK        1
#elif defined(CONFIG_LWIP_DHCP_DOES_ACD_CHECK)
#define DHCP_DOES_ARP_CHECK             0
#define LWIP_DHCP_DOES_ACD_CHECK        1
#else
#define DHCP_DOES_ARP_CHECK             0
#define LWIP_DHCP_DOES_ACD_CHECK        0
#endif

#ifdef CONFIG_LWIP_DHCP_GET_NTP_SRV
#define LWIP_DHCP_GET_NTP_SRV           1
#else
#define LWIP_DHCP_GET_NTP_SRV           0
#endif

#ifdef CONFIG_LWIP_DHCP_DISABLE_CLIENT_ID
#define ESP_DHCP_DISABLE_CLIENT_ID      1
#else
#define ESP_DHCP_DISABLE_CLIENT_ID      0
#endif

#if CONFIG_LWIP_DHCP_RESTORE_LAST_IP
#define LWIP_DHCP_IP_ADDR_RESTORE()     dhcp_ip_addr_restore(netif)
#define LWIP_DHCP_IP_ADDR_STORE()       dhcp_ip_addr_store(netif)
#define LWIP_DHCP_IP_ADDR_ERASE()       dhcp_ip_addr_erase(esp_netif[tcpip_if])
#define LWIP_HOOK_DHCP_POST_INIT(netif, result) \
    (dhcp_ip_addr_restore(netif) ? ( dhcp_set_state(dhcp, DHCP_STATE_BOUND), \
                                     dhcp_network_changed_link_up(netif), \
                                     (result) = ERR_OK , \
        true ) : \
        false)
#else
#define LWIP_HOOK_DHCP_PRE_DISCOVERY(netif, result) (false)
#endif /* CONFIG_LWIP_DHCP_RESTORE_LAST_IP */

#define LWIP_DHCP_MAX_NTP_SERVERS       CONFIG_LWIP_DHCP_MAX_NTP_SERVERS
#define DHCP_OPTIONS_LEN                CONFIG_LWIP_DHCP_OPTIONS_LEN

#ifdef CONFIG_LWIP_DHCP_DISABLE_VENDOR_CLASS_ID
#define ESP_DHCP_DISABLE_VENDOR_CLASS_IDENTIFIER 1
#else
#define ESP_DHCP_DISABLE_VENDOR_CLASS_IDENTIFIER 0
#endif

#define DHCP_DEFINE_CUSTOM_TIMEOUTS     1
#define DHCP_COARSE_TIMER_SECS          CONFIG_LWIP_DHCP_COARSE_TIMER_SECS
#define DHCP_NEXT_TIMEOUT_THRESHOLD     (3)
#define DHCP_REQUEST_BACKOFF_SEQUENCE(state, tries)   ((uint16_t)(((tries) < 5 ? 1 << (tries) : 16) * 250))
#define DHCP_TIMEOUT_SIZE_T             u32_t

static inline uint32_t timeout_from_offered(uint32_t lease, uint32_t min)
{
    uint32_t timeout = lease;
    if (timeout == 0) {
        timeout = min;
    }
    timeout = (timeout + DHCP_COARSE_TIMER_SECS - 1) / DHCP_COARSE_TIMER_SECS;
    return timeout;
}

#define DHCP_SET_TIMEOUT_FROM_OFFERED_T0_LEASE(tout, dhcp)  do {    \
        (tout) = timeout_from_offered((dhcp)->offered_t0_lease, 120); } while(0)

#define DHCP_SET_TIMEOUT_FROM_OFFERED_T1_RENEW(tout, dhcp)  do {    \
        (tout) = timeout_from_offered((dhcp)->offered_t1_renew, (dhcp)->t0_timeout>>1 /* 50% */ );  } while(0)

#define DHCP_SET_TIMEOUT_FROM_OFFERED_T2_REBIND(tout, dhcp) do {    \
        (tout) = timeout_from_offered((dhcp)->offered_t2_rebind, ((dhcp)->t0_timeout/8)*7 /* 87.5% */ );  } while(0)

#define LWIP_HOOK_DHCP_PARSE_OPTION(netif, dhcp, state, msg, msg_type, option, len, pbuf, offset)   \
        do {    LWIP_UNUSED_ARG(msg);                                           \
                dhcp_parse_extra_opts(dhcp, state, option, len, pbuf, offset);  \
            } while(0)

#define LWIP_HOOK_DHCP_APPEND_OPTIONS(netif, dhcp, state, msg, msg_type, options_len_ptr) \
        dhcp_append_extra_opts(netif, state, msg, options_len_ptr);

#endif /* LWIP_IPV4 */

/*
   ------------------------------------
   ---------- AUTOIP options ----------
   ------------------------------------
*/

#ifdef CONFIG_LWIP_AUTOIP
#define LWIP_AUTOIP                     1
#define LWIP_DHCP_AUTOIP_COOP           1
#define LWIP_DHCP_AUTOIP_COOP_TRIES     CONFIG_LWIP_AUTOIP_TRIES
#define LWIP_AUTOIP_MAX_CONFLICTS       CONFIG_LWIP_AUTOIP_MAX_CONFLICTS
#define LWIP_AUTOIP_RATE_LIMIT_INTERVAL CONFIG_LWIP_AUTOIP_RATE_LIMIT_INTERVAL
#endif /* CONFIG_LWIP_AUTOIP */

/*
   ----------------------------------
   ---------- IGMP options ----------
   ----------------------------------
*/

#define LWIP_IGMP                       1

/*
   ----------------------------------
   ---------- DNS options -----------
   ----------------------------------
*/

#define LWIP_DNS                        1
#define DNS_MAX_HOST_IP                 CONFIG_LWIP_DNS_MAX_HOST_IP
#define DNS_MAX_SERVERS                 CONFIG_LWIP_DNS_MAX_SERVERS
#define DNS_FALLBACK_SERVER_INDEX       (DNS_MAX_SERVERS - 1)

#ifdef CONFIG_LWIP_FALLBACK_DNS_SERVER_SUPPORT
#define FALLBACK_DNS_SERVER_ADDRESS(address)                           \
        do {    ip_addr_t *server_dns = address;                            \
                char server_ip[] = CONFIG_LWIP_FALLBACK_DNS_SERVER_ADDRESS; \
                ipaddr_aton(server_ip, server_dns);                         \
        } while (0)
#endif /* CONFIG_LWIP_FALLBACK_DNS_SERVER_SUPPORT */

#ifdef CONFIG_LWIP_DNS_SUPPORT_MDNS_QUERIES
#define LWIP_DNS_SUPPORT_MDNS_QUERIES   1
#else
#define LWIP_DNS_SUPPORT_MDNS_QUERIES   0
#endif

#ifdef CONFIG_LWIP_DNS_SETSERVER_WITH_NETIF
#define LWIP_DNS_SETSERVER_WITH_NETIF   1
#else
#define LWIP_DNS_SETSERVER_WITH_NETIF   0
#endif

/*
   ---------------------------------
   ---------- UDP options ----------
   ---------------------------------
*/

#define LWIP_UDP                        1

#ifdef CONFIG_LWIP_NETBUF_RECVINFO
#define LWIP_NETBUF_RECVINFO            1
#else
#define LWIP_NETBUF_RECVINFO            0
#endif

/*
   ---------------------------------
   ---------- TCP options ----------
   ---------------------------------
*/

#define LWIP_TCP                        1
#define TCP_WND                         CONFIG_LWIP_TCP_WND_DEFAULT
#define TCP_MAXRTX                      CONFIG_LWIP_TCP_MAXRTX
#define TCP_SYNMAXRTX                   CONFIG_LWIP_TCP_SYNMAXRTX

#ifdef CONFIG_LWIP_TCP_QUEUE_OOSEQ
#define TCP_QUEUE_OOSEQ                 1
#else
#define TCP_QUEUE_OOSEQ                 0
#endif

#if TCP_QUEUE_OOSEQ
#define TCP_OOSEQ_MAX_PBUFS             CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS
#define TCP_OOSEQ_TIMEOUT               CONFIG_LWIP_TCP_OOSEQ_TIMEOUT
#endif

#ifdef CONFIG_LWIP_TCP_SACK_OUT
#define LWIP_TCP_SACK_OUT               1
#else
#define LWIP_TCP_SACK_OUT               0
#endif

#define TCP_MSS                         CONFIG_LWIP_TCP_MSS
#define TCP_SND_BUF                     CONFIG_LWIP_TCP_SND_BUF_DEFAULT
#define TCP_LISTEN_BACKLOG              1

#ifdef CONFIG_LWIP_TCP_OVERSIZE_MSS
#define TCP_OVERSIZE                    TCP_MSS
#endif
#ifdef CONFIG_LWIP_TCP_OVERSIZE_QUARTER_MSS
#define TCP_OVERSIZE                    (TCP_MSS/4)
#endif
#ifdef CONFIG_LWIP_TCP_OVERSIZE_DISABLE
#define TCP_OVERSIZE                    0
#endif
#ifndef TCP_OVERSIZE
#define TCP_OVERSIZE                    TCP_MSS
#endif

#define LWIP_EVENT_API                  0
#define LWIP_CALLBACK_API               1

#define TCP_TMR_INTERVAL                CONFIG_LWIP_TCP_TMR_INTERVAL
#define TCP_MSL                         CONFIG_LWIP_TCP_MSL
#define TCP_FIN_WAIT_TIMEOUT            CONFIG_LWIP_TCP_FIN_WAIT_TIMEOUT

#ifdef CONFIG_LWIP_WND_SCALE
#define LWIP_WND_SCALE                  1
#define TCP_RCV_SCALE                   CONFIG_LWIP_TCP_RCV_SCALE
#else
#define LWIP_WND_SCALE                  0
#define TCP_RCV_SCALE                   0
#endif

#define LWIP_TCP_RTO_TIME               CONFIG_LWIP_TCP_RTO_TIME

#ifdef CONFIG_LWIP_TCP_KEEP_CONNECTION_WHEN_IP_CHANGES
#define ESP_TCP_KEEP_CONNECTION_WHEN_IP_CHANGES 1
#else
#define ESP_TCP_KEEP_CONNECTION_WHEN_IP_CHANGES 0
#endif

/*
   ----------------------------------
   ---------- Pbuf options ----------
   ----------------------------------
*/

#define PBUF_LINK_ENCAPSULATION_HLEN    36u
#define LWIP_SUPPORT_CUSTOM_PBUF        1

/*
   ------------------------------------------------
   ---------- Network Interfaces options ----------
   ------------------------------------------------
*/

#define LWIP_NETIF_HOSTNAME             1
#define LWIP_DHCP_DISCOVER_ADD_HOSTNAME 1
#define LWIP_NETIF_API                  1

#ifdef CONFIG_LWIP_NETIF_STATUS_CALLBACK
#define LWIP_NETIF_STATUS_CALLBACK      1
#else
#define LWIP_NETIF_STATUS_CALLBACK      0
#endif

#ifdef CONFIG_LWIP_NETIF_LINK_CALLBACK
#define LWIP_NETIF_LINK_CALLBACK        1
#else
#define LWIP_NETIF_LINK_CALLBACK        0
#endif

#define LWIP_NETIF_EXT_STATUS_CALLBACK  1
#define LWIP_NETIF_TX_SINGLE_PBUF       1

#ifndef CONFIG_LWIP_NUM_NETIF_CLIENT_DATA
#define CONFIG_LWIP_NUM_NETIF_CLIENT_DATA 0
#endif
#if defined(CONFIG_LWIP_PPP_SUPPORT)
#define LWIP_ESP_NETIF_DATA             (1)
#else
#define LWIP_ESP_NETIF_DATA             (0)
#endif
#define LWIP_NUM_NETIF_CLIENT_DATA      (LWIP_ESP_NETIF_DATA + CONFIG_LWIP_NUM_NETIF_CLIENT_DATA)

#ifdef CONFIG_LWIP_BRIDGEIF_MAX_PORTS
#define BRIDGEIF_MAX_PORTS              CONFIG_LWIP_BRIDGEIF_MAX_PORTS
#endif

/*
   ------------------------------------
   ---------- LOOPIF options ----------
   ------------------------------------
*/

#ifdef CONFIG_LWIP_NETIF_LOOPBACK
#define LWIP_HAVE_LOOPIF                1
#define LWIP_NETIF_LOOPBACK             1
#define LWIP_LOOPBACK_MAX_PBUFS         CONFIG_LWIP_LOOPBACK_MAX_PBUFS
#else
#define LWIP_HAVE_LOOPIF                0
#endif

/*
   ------------------------------------
   ---------- SLIPIF options ----------
   ------------------------------------
*/

#ifdef CONFIG_LWIP_SLIP_SUPPORT
#define SLIP_RX_FROM_ISR                1
#define SLIP_USE_RX_THREAD              0
#ifdef CONFIG_LWIP_SLIP_DEBUG_ON
#define SLIP_DEBUG                      LWIP_DBG_ON
#else
#define SLIP_DEBUG                      LWIP_DBG_OFF
#endif
#endif /* CONFIG_LWIP_SLIP_SUPPORT */

/*
   ------------------------------------
   ---------- Thread options ----------
   ------------------------------------
*/

#define TCPIP_THREAD_NAME               "tiT"
#define TCPIP_THREAD_STACKSIZE          ESP_TASK_TCPIP_STACK
#if defined(CONFIG_LWIP_TCPIP_TASK_PRIO) && (CONFIG_LWIP_TCPIP_TASK_PRIO > 0)
#define TCPIP_THREAD_PRIO               CONFIG_LWIP_TCPIP_TASK_PRIO
#else
#define TCPIP_THREAD_PRIO               ESP_TASK_TCPIP_PRIO
#endif
#define TCPIP_MBOX_SIZE                 CONFIG_LWIP_TCPIP_RECVMBOX_SIZE
#define DEFAULT_UDP_RECVMBOX_SIZE       CONFIG_LWIP_UDP_RECVMBOX_SIZE
#define DEFAULT_TCP_RECVMBOX_SIZE       CONFIG_LWIP_TCP_RECVMBOX_SIZE
#define DEFAULT_ACCEPTMBOX_SIZE         CONFIG_LWIP_TCP_ACCEPTMBOX_SIZE
#define DEFAULT_THREAD_STACKSIZE        TCPIP_THREAD_STACKSIZE
#define DEFAULT_THREAD_PRIO             TCPIP_THREAD_PRIO
#define DEFAULT_RAW_RECVMBOX_SIZE       6

/*
   ----------------------------------------------
   ---------- Sequential layer options ----------
   ----------------------------------------------
*/

#define LWIP_NETCONN                    1
#define LWIP_NETCONN_SEM_PER_THREAD     1
#define LWIP_NETCONN_FULLDUPLEX         1

/*
   ------------------------------------
   ---------- Socket options ----------
   ------------------------------------
*/

#define LWIP_SOCKET                     1
#define LWIP_COMPAT_SOCKETS             0
#define LWIP_POSIX_SOCKETS_IO_NAMES     0
#define LWIP_SOCKET_OFFSET              (FD_SETSIZE - CONFIG_LWIP_MAX_SOCKETS)
#define LWIP_SO_SNDTIMEO                1
#define LWIP_SO_RCVTIMEO                1
#define LWIP_TCP_KEEPALIVE              1

#ifdef CONFIG_LWIP_SO_LINGER
#define LWIP_SO_LINGER                  1
#else
#define LWIP_SO_LINGER                  0
#endif

#ifdef CONFIG_LWIP_SO_RCVBUF
#define LWIP_SO_RCVBUF                  1
#else
#define LWIP_SO_RCVBUF                  0
#endif

#ifdef CONFIG_LWIP_SO_REUSE
#define SO_REUSE                        1
#else
#define SO_REUSE                        0
#endif

#ifdef CONFIG_LWIP_SO_REUSE_RXTOALL
#define SO_REUSE_RXTOALL                1
#else
#define SO_REUSE_RXTOALL                0
#endif

#define LWIP_TIMEVAL_PRIVATE            0

/*
   ----------------------------------------
   ---------- Statistics options ----------
   ----------------------------------------
*/

#ifdef CONFIG_LWIP_STATS
#define LWIP_STATS                      1
#define ESP_STATS_MEM                   1
#define ESP_STATS_DROP                  1
#define LWIP_STATS_DISPLAY              1
#else
#define LWIP_STATS                      0
#define ESP_STATS_MEM                   0
#define ESP_STATS_DROP                  0
#endif /* CONFIG_LWIP_STATS */

/*
   ---------------------------------
   ---------- PPP options ----------
   ---------------------------------
*/

#ifdef CONFIG_LWIP_PPP_SUPPORT
#define PPP_SUPPORT                     1
#ifdef CONFIG_LWIP_PPP_ENABLE_IPV6
#define PPP_IPV6_SUPPORT                1
#else
#define PPP_IPV6_SUPPORT                0
#endif
#ifdef CONFIG_LWIP_PPP_ENABLE_IPV4
#define PPP_IPV4_SUPPORT                1
#else
#define PPP_IPV4_SUPPORT                0
#endif
#ifdef CONFIG_LWIP_PPP_NOTIFY_PHASE_SUPPORT
#define PPP_NOTIFY_PHASE                1
#else
#define PPP_NOTIFY_PHASE                0
#endif
#ifdef CONFIG_LWIP_PPP_PAP_SUPPORT
#define PAP_SUPPORT                     1
#else
#define PAP_SUPPORT                     0
#endif
#ifdef CONFIG_LWIP_PPP_CHAP_SUPPORT
#define CHAP_SUPPORT                    1
#else
#define CHAP_SUPPORT                    0
#endif
#ifdef CONFIG_LWIP_PPP_MSCHAP_SUPPORT
#define MSCHAP_SUPPORT                  1
#else
#define MSCHAP_SUPPORT                  0
#endif
#ifdef CONFIG_LWIP_PPP_MPPE_SUPPORT
#define MPPE_SUPPORT                    1
#else
#define MPPE_SUPPORT                    0
#endif
#ifdef CONFIG_LWIP_PPP_SERVER_SUPPORT
#define PPP_SERVER                      1
#else
#define PPP_SERVER                      0
#endif
#ifdef CONFIG_LWIP_PPP_VJ_HEADER_COMPRESSION
#define VJ_SUPPORT                      1
#else
#define VJ_SUPPORT                      0
#endif
#define PPP_MAXIDLEFLAG                 0

#ifdef CONFIG_LWIP_ENABLE_LCP_ECHO
#define LCP_ECHOINTERVAL                CONFIG_LWIP_LCP_ECHOINTERVAL
#define LCP_MAXECHOFAILS                CONFIG_LWIP_LCP_MAXECHOFAILS
#endif /* CONFIG_LWIP_ENABLE_LCP_ECHO */

#ifdef CONFIG_LWIP_PPP_DEBUG_ON
#define PPP_DEBUG                       LWIP_DBG_ON
#define PRINTPKT_SUPPORT                1
#define PPP_PROTOCOLNAME                1
#else
#define PPP_DEBUG                       LWIP_DBG_OFF
#endif
#else
#define PPP_SUPPORT                     0
#endif /* CONFIG_LWIP_PPP_SUPPORT */

#ifdef CONFIG_LWIP_USE_EXTERNAL_MBEDTLS
#define LWIP_USE_EXTERNAL_MBEDTLS       1
#else
#define LWIP_USE_EXTERNAL_MBEDTLS       0
#endif

/*
   --------------------------------------
   ---------- Checksum options ----------
   --------------------------------------
*/

#ifdef CONFIG_LWIP_CHECKSUM_CHECK_IP
#define CHECKSUM_CHECK_IP               1
#else
#define CHECKSUM_CHECK_IP               0
#endif

#ifdef CONFIG_LWIP_CHECKSUM_CHECK_UDP
#define CHECKSUM_CHECK_UDP              1
#else
#define CHECKSUM_CHECK_UDP              0
#endif

#ifdef CONFIG_LWIP_CHECKSUM_CHECK_ICMP
#define CHECKSUM_CHECK_ICMP             1
#else
#define CHECKSUM_CHECK_ICMP             0
#endif

/*
   ---------------------------------------
   ---------- IPv6 options ---------------
   ---------------------------------------
*/

#ifdef CONFIG_LWIP_IPV6
#define LWIP_IPV6                       1
#else
#define LWIP_IPV6                       0
#endif

#ifdef CONFIG_LWIP_ND6
#define LWIP_ND6                        1
#else
#if LWIP_IPV6 && !defined(CONFIG_LWIP_ENABLE)
#define LWIP_ND6                        1
#else
#define LWIP_ND6                        0
#endif
#endif

#ifdef CONFIG_LWIP_ND6_SUPPORT_STATIC_ENTRIES
#define LWIP_ND6_SUPPORT_STATIC_ENTRIES 1
#else
#define LWIP_ND6_SUPPORT_STATIC_ENTRIES 0
#endif

#ifdef CONFIG_LWIP_FORCE_ROUTER_FORWARDING
#define LWIP_FORCE_ROUTER_FORWARDING    1
#else
#define LWIP_FORCE_ROUTER_FORWARDING    0
#endif

#define LWIP_IPV6_NUM_ADDRESSES         CONFIG_LWIP_IPV6_NUM_ADDRESSES

#ifdef CONFIG_LWIP_IPV6_FORWARD
#define LWIP_IPV6_FORWARD               1
#else
#define LWIP_IPV6_FORWARD               0
#endif

#ifdef CONFIG_LWIP_IP6_FRAG
#define LWIP_IPV6_FRAG                  1
#else
#define LWIP_IPV6_FRAG                  0
#endif

#ifdef CONFIG_LWIP_IP6_REASSEMBLY
#define LWIP_IPV6_REASS                 1
#else
#define LWIP_IPV6_REASS                 0
#endif

#ifdef CONFIG_LWIP_IPV6_AUTOCONFIG
#define ESP_IPV6_AUTOCONFIG             1
#else
#define ESP_IPV6_AUTOCONFIG             0
#endif

#define LWIP_ND6_RDNSS_MAX_DNS_SERVERS  CONFIG_LWIP_IPV6_RDNSS_MAX_DNS_SERVERS

#ifdef CONFIG_LWIP_IPV6_DHCP6
#define LWIP_IPV6_DHCP6                 1
#else
#define LWIP_IPV6_DHCP6                 0
#endif

#define MEMP_NUM_ND6_QUEUE              CONFIG_LWIP_IPV6_MEMP_NUM_ND6_QUEUE
#define LWIP_ND6_NUM_NEIGHBORS          CONFIG_LWIP_IPV6_ND6_NUM_NEIGHBORS
#define LWIP_ND6_NUM_PREFIXES           CONFIG_LWIP_IPV6_ND6_NUM_PREFIXES
#define LWIP_ND6_NUM_ROUTERS            CONFIG_LWIP_IPV6_ND6_NUM_ROUTERS
#define LWIP_ND6_NUM_DESTINATIONS       CONFIG_LWIP_IPV6_ND6_NUM_DESTINATIONS
#define LWIP_IPV6_DUP_DETECT_ATTEMPTS   CONFIG_LWIP_IPV6_DUP_DETECT_ATTEMPTS

#ifdef CONFIG_LWIP_IPV6_ND6_ROUTE_INFO_OPTION_SUPPORT
#define LWIP_ND6_SUPPORT_RIO            1
#else
#define LWIP_ND6_SUPPORT_RIO            0
#endif

#define LWIP_ND6_NUM_ROUTES             CONFIG_LWIP_IPV6_ND6_NUM_ROUTE_INFO

/*
   ---------------------------------------
   ---------- Hook options ---------------
   ---------------------------------------
*/
#ifdef LWIP_HOOK_FILENAME
#warning LWIP_HOOK_FILENAME is used for default hooks. Please use ESP_IDF_LWIP_HOOK_FILENAME to insert additional hook
#endif
#define LWIP_HOOK_FILENAME              "lwip_default_hooks.h"
#define LWIP_HOOK_IP4_ROUTE_SRC         ip4_route_src_hook

#if LWIP_NETCONN_FULLDUPLEX
#define LWIP_DONE_SOCK(sock)            done_socket(sock)
#else
#define LWIP_DONE_SOCK(sock)            ((void)1)
#endif

#define LWIP_HOOK_SOCKETS_GETSOCKOPT(s, sock, level, optname, optval, optlen, err)    \
        lwip_getsockopt_impl_ext(sock, level, optname, optval, optlen, err)?(LWIP_DONE_SOCK(sock), true): false

#define LWIP_HOOK_SOCKETS_SETSOCKOPT(s, sock, level, optname, optval, optlen, err)    \
        lwip_setsockopt_impl_ext(sock, level, optname, optval, optlen, err)?(LWIP_DONE_SOCK(sock), true): false

/*
   ---------------------------------------
   ---------- Debugging options ----------
   ---------------------------------------
*/

#ifdef CONFIG_LWIP_DEBUG
#define LWIP_DEBUG                      LWIP_DBG_ON
#endif

#ifdef CONFIG_LWIP_ETHARP_DEBUG
#define ETHARP_DEBUG                    LWIP_DBG_ON
#else
#define ETHARP_DEBUG                    LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_NETIF_DEBUG
#define NETIF_DEBUG                     LWIP_DBG_ON
#else
#define NETIF_DEBUG                     LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_PBUF_DEBUG
#define PBUF_DEBUG                      LWIP_DBG_ON
#else
#define PBUF_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_API_LIB_DEBUG
#define API_LIB_DEBUG                   LWIP_DBG_ON
#else
#define API_LIB_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_API_MSG_DEBUG
#define API_MSG_DEBUG                   LWIP_DBG_ON
#else
#define API_MSG_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_SOCKETS_DEBUG
#define SOCKETS_DEBUG                   LWIP_DBG_ON
#else
#define SOCKETS_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_ICMP_DEBUG
#define ICMP_DEBUG                      LWIP_DBG_ON
#else
#define ICMP_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_ICMP6_DEBUG
#define ICMP6_DEBUG                     LWIP_DBG_ON
#else
#define ICMP6_DEBUG                     LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_IGMP_DEBUG
#define IGMP_DEBUG                      LWIP_DBG_ON
#else
#define IGMP_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_INET_DEBUG
#define INET_DEBUG                      LWIP_DBG_ON
#else
#define INET_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_DHCP_DEBUG
#define DHCP_DEBUG                      LWIP_DBG_ON
#else
#define DHCP_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_DHCP_STATE_DEBUG
#define ESP_DHCP_DEBUG                  LWIP_DBG_ON
#else
#define ESP_DHCP_DEBUG                  LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_IP_DEBUG
#define IP_DEBUG                        LWIP_DBG_ON
#else
#define IP_DEBUG                        LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_IP_REASS_DEBUG
#define IP_REASS_DEBUG                  LWIP_DBG_ON
#else
#define IP_REASS_DEBUG                  LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_IP6_DEBUG
#define IP6_DEBUG                       LWIP_DBG_ON
#else
#define IP6_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_RAW_DEBUG
#define RAW_DEBUG                       LWIP_DBG_ON
#else
#define RAW_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_MEM_DEBUG
#define MEM_DEBUG                       LWIP_DBG_ON
#else
#define MEM_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_MEMP_DEBUG
#define MEMP_DEBUG                      LWIP_DBG_ON
#else
#define MEMP_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_SYS_DEBUG
#define SYS_DEBUG                       LWIP_DBG_ON
#else
#define SYS_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TIMERS_DEBUG
#define TIMERS_DEBUG                    LWIP_DBG_ON
#else
#define TIMERS_DEBUG                    LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_DEBUG
#define TCP_DEBUG                       LWIP_DBG_ON
#else
#define TCP_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_INPUT_DEBUG
#define TCP_INPUT_DEBUG                 LWIP_DBG_ON
#else
#define TCP_INPUT_DEBUG                 LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_FR_DEBUG
#define TCP_FR_DEBUG                    LWIP_DBG_ON
#else
#define TCP_FR_DEBUG                    LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_RTO_DEBUG
#define TCP_RTO_DEBUG                   LWIP_DBG_ON
#else
#define TCP_RTO_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_CWND_DEBUG
#define TCP_CWND_DEBUG                  LWIP_DBG_ON
#else
#define TCP_CWND_DEBUG                  LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_WND_DEBUG
#define TCP_WND_DEBUG                   LWIP_DBG_ON
#else
#define TCP_WND_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_OUTPUT_DEBUG
#define TCP_OUTPUT_DEBUG                LWIP_DBG_ON
#else
#define TCP_OUTPUT_DEBUG                LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_RST_DEBUG
#define TCP_RST_DEBUG                   LWIP_DBG_ON
#else
#define TCP_RST_DEBUG                   LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_QLEN_DEBUG
#define TCP_QLEN_DEBUG                  LWIP_DBG_ON
#else
#define TCP_QLEN_DEBUG                  LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_UDP_DEBUG
#define UDP_DEBUG                       LWIP_DBG_ON
#else
#define UDP_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCPIP_DEBUG
#define TCPIP_DEBUG                     LWIP_DBG_ON
#else
#define TCPIP_DEBUG                     LWIP_DBG_OFF
#endif

#ifndef SLIP_DEBUG
#ifdef CONFIG_LWIP_SLIP_DEBUG
#define SLIP_DEBUG                      LWIP_DBG_ON
#else
#define SLIP_DEBUG                      LWIP_DBG_OFF
#endif
#endif

#ifdef CONFIG_LWIP_AUTOIP_DEBUG
#define AUTOIP_DEBUG                    LWIP_DBG_ON
#else
#define AUTOIP_DEBUG                    LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_SNTP_DEBUG
#define SNTP_DEBUG                      LWIP_DBG_ON
#else
#define SNTP_DEBUG                      LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_DNS_DEBUG
#define DNS_DEBUG                       LWIP_DBG_ON
#else
#define DNS_DEBUG                       LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_NAPT_DEBUG
#define NAPT_DEBUG                      LWIP_DBG_ON
#else
#define NAPT_DEBUG                      LWIP_DBG_OFF
#endif

#define TCP_OOSEQ_DEBUG                 LWIP_DBG_OFF

#ifdef CONFIG_LWIP_BRIDGEIF_DEBUG
#define BRIDGEIF_DEBUG                  LWIP_DBG_ON
#endif

#ifdef CONFIG_LWIP_BRIDGEIF_FDB_DEBUG
#define BRIDGEIF_FDB_DEBUG              LWIP_DBG_ON
#endif

#ifdef CONFIG_LWIP_BRIDGEIF_FW_DEBUG
#define BRIDGEIF_FW_DEBUG               LWIP_DBG_ON
#endif

#ifdef CONFIG_LWIP_THREAD_SAFE_DEBUG
#define ESP_THREAD_SAFE_DEBUG           LWIP_DBG_ON
#else
#define ESP_THREAD_SAFE_DEBUG           LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_PBUF_CACHE_DEBUG
#define PBUF_CACHE_DEBUG                LWIP_DBG_ON
#else
#define PBUF_CACHE_DEBUG                LWIP_DBG_OFF
#endif

#ifdef CONFIG_LWIP_TCP_TXRX_PBUF_DEBUG
#define ESP_TCP_TXRX_PBUF_DEBUG         LWIP_DBG_ON
#define LWIP_SEND_DATA_TO_WIFI                           1
#define LWIP_RESEND_DATA_TO_WIFI_WHEN_WIFI_SEND_FAILED   2
#define LWIP_RECV_DATA_FROM_WIFI                         3
#define LWIP_RETRY_DATA_WHEN_RECV_ACK_TIMEOUT            4
#define LWIP_FETCH_DATA_AT_TCPIP_THREAD                  5
#define WIFI_SEND_DATA_FAILED                            6
void tcp_print_status(int status, void* p, uint32_t tmp1, uint32_t tmp2, uint32_t tmp3);
#else
#define ESP_TCP_TXRX_PBUF_DEBUG         LWIP_DBG_OFF
#endif

/*
   --------------------------------------
   ------------ SNTP options ------------
   --------------------------------------
*/

#define SNTP_MAX_SERVERS                CONFIG_LWIP_SNTP_MAX_SERVERS
#define SNTP_SERVER_DNS                 1
#define SNTP_SUPPRESS_DELAY_CHECK
#define SNTP_UPDATE_DELAY               (sntp_get_sync_interval())
#define SNTP_SET_SYSTEM_TIME_US(sec, us)  (sntp_set_system_time(sec, us))
#define SNTP_GET_SYSTEM_TIME(sec, us)     (sntp_get_system_time(&(sec), &(us)))

#ifdef CONFIG_LWIP_SNTP_STARTUP_DELAY
#define SNTP_STARTUP_DELAY              1
#ifdef CONFIG_LWIP_SNTP_MAXIMUM_STARTUP_DELAY
#define SNTP_STARTUP_DELAY_FUNC         (LWIP_RAND() % CONFIG_LWIP_SNTP_MAXIMUM_STARTUP_DELAY)
#endif /* CONFIG_LWIP_SNTP_MAXIMUM_STARTUP_DELAY */
#else
#define SNTP_STARTUP_DELAY              0
#endif /* CONFIG_LWIP_SNTP_STARTUP_DELAY */

/*
   ---------------------------------------
   --------- ESP specific options --------
   ---------------------------------------
*/

#ifdef CONFIG_LWIP_TIMERS_ONDEMAND
#define ESP_LWIP_IGMP_TIMERS_ONDEMAND             1
#define ESP_LWIP_MLD6_TIMERS_ONDEMAND             1
#define ESP_LWIP_DHCP_FINE_TIMERS_ONDEMAND        1
#define ESP_LWIP_DNS_TIMERS_ONDEMAND              1
#if IP_REASSEMBLY
#define ESP_LWIP_IP4_REASSEMBLY_TIMERS_ONDEMAND   1
#endif
#if LWIP_IPV6_REASS
#define ESP_LWIP_IP6_REASSEMBLY_TIMERS_ONDEMAND   1
#endif
#else
#define ESP_LWIP_IGMP_TIMERS_ONDEMAND             0
#define ESP_LWIP_MLD6_TIMERS_ONDEMAND             0
#define ESP_LWIP_DHCP_FINE_TIMERS_ONDEMAND        0
#define ESP_LWIP_DNS_TIMERS_ONDEMAND              0
#if IP_REASSEMBLY
#define ESP_LWIP_IP4_REASSEMBLY_TIMERS_ONDEMAND   0
#endif
#if LWIP_IPV6_REASS
#define ESP_LWIP_IP6_REASSEMBLY_TIMERS_ONDEMAND   0
#endif
#endif

#ifdef CONFIG_LWIP_ESP_GRATUITOUS_ARP
#define ESP_GRATUITOUS_ARP              1
#define ESP_GRATUITOUS_ARP_INTERVAL     (CONFIG_LWIP_GARP_TMR_INTERVAL*1000UL)
#else
#define ESP_GRATUITOUS_ARP              0
#endif

#ifdef CONFIG_LWIP_ESP_MLDV6_REPORT
#define ESP_MLDV6_REPORT                1
#else
#define ESP_MLDV6_REPORT                0
#endif

#define ESP_LWIP                        1
#define ESP_LWIP_ARP                    1
#define ESP_PER_SOC_TCP_WND             0
#define ESP_THREAD_SAFE                 1
#define ESP_DHCP                        1
#define ESP_DNS                         1
#define ESP_PERF                        0
#define ESP_RANDOM_TCP_PORT             1
#define ESP_IP4_ATON                    1
#define ESP_LIGHT_SLEEP                 1
#ifdef CONFIG_LWIP_L2_TO_L3_COPY
#define ESP_L2_TO_L3_COPY               1
#else
#define ESP_L2_TO_L3_COPY               0
#endif
#define ESP_STATS_TCP                   0
#define ESP_LWIP_LOGI(...)              ESP_LOGI("lwip", __VA_ARGS__)
#define ESP_PING                        1
#define ESP_HAS_SELECT                  1
#define ESP_AUTO_RECV                   1
#define ESP_IP4_ROUTE                   1
#define ESP_AUTO_IP                     1
#define ESP_PBUF                        1
#define ESP_PPP                         1
#define ESP_IPV6                        LWIP_IPV6
#define ESP_SOCKET                      1
#define ESP_LWIP_SELECT                 1
#define ESP_LWIP_LOCK                   1
#define ESP_THREAD_PROTECTION           1
#define ESP_LWIP_FALLBACK_DNS_PREFER_IPV4 0

#ifdef ESP_IRAM_ATTR
#undef ESP_IRAM_ATTR
#endif
#define ESP_IRAM_ATTR

/*
   -----------------------------------------
   ---------- DHCP Server options ----------
   -----------------------------------------
*/

#if CONFIG_LWIP_DHCPS
#define ESP_DHCPS                       1
#define ESP_DHCPS_TIMER                 0
#else
#define ESP_DHCPS                       0
#define ESP_DHCPS_TIMER                 0
#endif /* CONFIG_LWIP_DHCPS */

#ifndef LWIP_DHCPS_TEST_PARSE_OPTIONS
#define LWIP_DHCPS_TEST_PARSE_OPTIONS   0
#endif

#if LWIP_NETCONN_SEM_PER_THREAD
#define LWIP_NETCONN_THREAD_SEM_GET()   sys_thread_sem_get()
#define LWIP_NETCONN_THREAD_SEM_ALLOC() sys_thread_sem_init()
#define LWIP_NETCONN_THREAD_SEM_FREE()  sys_thread_sem_deinit()
#endif

/* Check if the lwIP configuration is sane */
#if !LWIP_IPV4 && !LWIP_IPV6
#error "Please enable at least one IP stack (either IPv4 or IPv6 or both)"
#endif

#ifdef __cplusplus
}
#endif

#endif /* LWIP_HDR_ESP_LWIPOPTS_H */
