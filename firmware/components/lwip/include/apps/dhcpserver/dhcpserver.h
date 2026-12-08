/*
 * SPDX-FileCopyrightText: 2015-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef __DHCPS_H__
#define __DHCPS_H__

#include "sdkconfig.h"
#include <stdbool.h>
#include <stddef.h>
#include "lwip/ip_addr.h"
#include "lwip/err.h"

#ifndef CONFIG_LWIP_DHCPS_LEASE_UNIT
#define CONFIG_LWIP_DHCPS_LEASE_UNIT 60
#endif

#ifndef CONFIG_LWIP_DHCPS_MAX_STATION_NUM
#define CONFIG_LWIP_DHCPS_MAX_STATION_NUM 8
#endif

#ifndef CONFIG_LWIP_DHCPS_MAX_HOSTNAME_LEN
#define CONFIG_LWIP_DHCPS_MAX_HOSTNAME_LEN 32
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dhcps_state {
    s16_t state;
} dhcps_state;

typedef struct dhcps_msg {
    u8_t op, htype, hlen, hops;
    u8_t xid[4];
    u16_t secs, flags;
    u8_t ciaddr[4];
    u8_t yiaddr[4];
    u8_t siaddr[4];
    u8_t giaddr[4];
    u8_t chaddr[16];
    u8_t sname[64];
    u8_t file[128];
    u8_t options[312];
} dhcps_msg;

struct dhcps_lease {
    bool enable;
    ip4_addr_t start_ip;
    ip4_addr_t end_ip;
};

enum dhcps_offer_option {
    OFFER_START = 0x00,
    OFFER_ROUTER = 0x01,
    OFFER_DNS = 0x02,
    OFFER_END
};

typedef enum {
    DNS_TYPE_MAIN = 0, /**< DNS main server address */
    DNS_TYPE_BACKUP,   /**< DNS backup server address (Wi-Fi STA and Ethernet only) */
    DNS_TYPE_MAX
} dns_type_t;

#define DHCPS_COARSE_TIMER_SECS  1
#define DHCPS_MAX_LEASE 0x64
#define DHCPS_LEASE_TIME_DEF (120)
#define DHCPS_LEASE_UNIT CONFIG_LWIP_DHCPS_LEASE_UNIT

struct dhcps_pool {
    ip4_addr_t ip;
    u8_t mac[6];
    u32_t lease_timer;
#if CONFIG_LWIP_DHCPS_REPORT_CLIENT_HOSTNAME
    char hostname[CONFIG_LWIP_DHCPS_MAX_HOSTNAME_LEN];
#endif
};

typedef u32_t dhcps_time_t;
typedef u8_t dhcps_offer_t;

typedef struct {
    dhcps_offer_t dhcps_offer;
    dhcps_offer_t dhcps_dns;
    dhcps_time_t dhcps_time;
    struct dhcps_lease dhcps_poll;
} dhcps_options_t;

/* ESP8266_RTOS_SDK tcpip_adapter-compatible callback signature */
typedef void (*dhcps_cb_t)(u8_t client_ip[4]);

/* Extended callback signature with context argument and client MAC */
typedef void (*dhcps_cb_with_mac_t)(void *cb_arg, u8_t client_ip[4], u8_t client_mac[6]);

typedef struct dhcps_lease dhcps_lease_t;

/* Forward declarations */
struct netif;
struct dhcps_t;
typedef struct dhcps_t dhcps_t;

static inline bool dhcps_router_enabled(dhcps_offer_t offer)
{
    return (offer & OFFER_ROUTER) != 0;
}

static inline bool dhcps_dns_enabled(dhcps_offer_t offer)
{
    return (offer & OFFER_DNS) != 0;
}

/* ESP8266_RTOS_SDK tcpip_adapter-compatible singleton API */
void dhcps_start(struct netif *netif, ip4_addr_t ip);
void dhcps_stop(struct netif *netif);
void *dhcps_option_info(u8_t op_id, u32_t opt_len);
void dhcps_set_option_info(u8_t op_id, void *opt_info, u32_t opt_len);
bool dhcp_search_ip_on_mac(u8_t *mac, ip4_addr_t *ip);
void dhcps_dns_setserver(const ip_addr_t *dnsserver);
ip4_addr_t dhcps_dns_getserver(void);
void dhcps_set_new_lease_cb(dhcps_cb_t cb);
void dhcps_coarse_tmr(void);

/* Extended ESP-IDF features available on ESP8266 */
err_t dhcps_dns_setserver_by_type(const ip_addr_t *dnsserver, dns_type_t type);
err_t dhcps_dns_getserver_by_type(ip4_addr_t *dnsserver, dns_type_t type);
bool dhcps_get_hostname_on_mac(const u8_t *mac, char *out, size_t out_len);
err_t dhcps_set_new_lease_cb_with_mac(dhcps_cb_with_mac_t cb, void *cb_arg);

/* Multi-instance handle API (for custom netifs) */
dhcps_t *dhcps_new(void);
void dhcps_delete(dhcps_t *dhcps);
err_t dhcps_handle_start(dhcps_t *dhcps, struct netif *netif, ip4_addr_t ip);
err_t dhcps_handle_stop(dhcps_t *dhcps, struct netif *netif);

#ifdef __cplusplus
}
#endif

#endif /* __DHCPS_H__ */
