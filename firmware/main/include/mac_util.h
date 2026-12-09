#ifndef MAC_UTIL_H
#define MAC_UTIL_H

/*
 * Small MAC-address helpers shared by config_mgr (BSSID validation) and
 * wifi_sta (BSSID pin). Keeping one parser means AT+BSSID, the NVS loader
 * and the WiFi layer can never disagree about what a valid MAC is.
 *
 * Accepted input: 6 hex bytes with ':', '-' or '.' separators ("aa:bb:cc:
 * dd:ee:ff", "AA-BB-CC-DD-EE-FF", "aabb.ccdd.eeff") or 12 hex digits with
 * no separators at all. Separators must sit between whole bytes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_BSSID_STR_MAX 18 /* "aa:bb:cc:dd:ee:ff" + NUL */

/* Parse exactly `len` characters of `s` as one MAC. Returns true when the
 * whole range is a valid MAC (and fills `out`, if not NULL). */
bool mac_parse(const char *s, size_t len, uint8_t out[6]);

/* Format as lower-case "aa:bb:cc:dd:ee:ff" (WIFI_BSSID_STR_MAX bytes). */
void mac_format(const uint8_t mac[6], char out[WIFI_BSSID_STR_MAX]);

/* 00:00:00:00:00:00 */
bool mac_is_zero(const uint8_t mac[6]);

/* Bit 0 of the first byte: group/multicast address (never an AP or a
 * unicast client). */
bool mac_is_multicast(const uint8_t mac[6]);

#endif /* MAC_UTIL_H */
