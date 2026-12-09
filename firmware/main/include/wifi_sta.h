#ifndef WIFI_STA_H
#define WIFI_STA_H

#include "esp_err.h"
#include "esp_wifi_types.h" /* wifi_ap_record_t (wifi_sta_ap_info) */
#include <stdint.h>
#include <stdbool.h>

/*
 * WiFi STA mode with disconnect recovery.
 *
 * On disconnect, a dedicated background task (wifi_reconnect_task) performs
 * the reconnection — all esp_wifi_connect/disconnect/stop/start calls run in
 * that task's context, never from timer callbacks or event handlers (which
 * would deadlock the timer/WiFi tasks; see esp-idf issue #3458).
 *
 * Disconnect reasons are categorized:
 *   - temporary (BEACON_TIMEOUT, NO_AP_FOUND, ...): exponential backoff
 *     from WIFI_RECONNECT_BACKOFF_MIN_MS to WIFI_RECONNECT_BACKOFF_MAX_MS,
 *     reset to MIN on successful GOT_IP or SSID change.
 *   - auth failure (AUTH_FAIL, 4WAY_HANDSHAKE_TIMEOUT, ...): long delay.
 *   - connection failure (CONNECTION_FAIL, ASSOC_FAIL) or too many consecutive
 *     failures: full esp_wifi_stop()+start()+connect() to reset driver state.
 *   - intentional (ASSOC_LEAVE/AUTH_LEAVE): no reconnect (would loop).
 *
 * An IP-watchdog timer fires if DHCP doesn't deliver an IP within
 * IP_WATCHDOG_TIMEOUT_MS after STA_CONNECTED; its callback only sets an
 * event bit (non-blocking), and the reconnect task performs the recovery
 * (disconnect + lwIP DHCP reset + reconnect).
 */

/* Join an AP. `bssid` (may be NULL/empty) pins the station to ONE access
 * point: needed when several APs broadcast the same SSID (e.g. two open
 * networks with the same name) and the device must not end up on the wrong
 * one. Accepts "aa:bb:cc:dd:ee:ff" (also '-', '.' or no separators); empty
 * or all-zero = join any AP with that SSID. A malformed value is logged and
 * ignored (SSID-only connect) so a bad NVS entry can never brick the boot. */
esp_err_t wifi_sta_init(const char *ssid, const char *password,
                        const char *bssid, const char *hostname,
                        uint8_t tx_power);
esp_err_t wifi_sta_init_raw(uint8_t channel, uint8_t tx_power);
esp_err_t wifi_sta_deinit(void);
/* Re-apply credentials AND the BSSID pin (pass the new/current bssid).
 * AT+WIFI / AT+BSSID use this to switch networks without a reboot. */
esp_err_t wifi_sta_reconfigure(const char *ssid, const char *password,
                               const char *bssid);
esp_err_t wifi_sta_wait_connected(uint32_t timeout_ms);
bool wifi_sta_is_connected(void);
esp_err_t wifi_sta_set_tx_power(uint8_t tx_power);

/* Diagnostic for the "which of the identically named APs am I on" problem:
 * returns true and fills `info` when the station is associated. */
bool wifi_sta_ap_info(wifi_ap_record_t *info);
/* The BSSID pin currently applied to the radio. `bssid` may be NULL when
 * the caller only wants to know whether a pin is active. */
bool wifi_sta_bssid_pin(uint8_t bssid[6]);

#endif /* WIFI_STA_H */
