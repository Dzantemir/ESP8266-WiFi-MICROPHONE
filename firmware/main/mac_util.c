/*
 * MAC address helpers — see include/mac_util.h.
 *
 * Deliberately dependency-free (no esp_*, no logging) so the same code can
 * be unit-tested on the host: tests/host/run_tests.sh compiles this file
 * directly instead of copying the logic.
 */

#include "mac_util.h"

bool mac_parse(const char *s, size_t len, uint8_t out[6])
{
    int parsed = 0;
    int hi = -1; /* -1 = waiting for the high nibble of the current byte */

    if (!s)
        return false;

    for (size_t i = 0; i < len; i++)
    {
        char c = s[i];
        int nib;
        if (c >= '0' && c <= '9')
            nib = c - '0';
        else if (c >= 'a' && c <= 'f')
            nib = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            nib = c - 'A' + 10;
        else if (c == ':' || c == '-' || c == '.')
        {
            if (hi != -1)
                return false; /* separator inside a byte */
            continue;
        }
        else
            return false; /* not hex, not a separator */

        if (hi < 0)
        {
            hi = nib;
        }
        else
        {
            if (parsed >= 6)
                return false; /* more than 6 bytes */
            if (out)
                out[parsed] = (uint8_t)((hi << 4) | nib);
            parsed++;
            hi = -1;
        }
    }
    return (hi == -1 && parsed == 6);
}

void mac_format(const uint8_t mac[6], char out[WIFI_BSSID_STR_MAX])
{
    static const char *hex = "0123456789abcdef";
    int o = 0;
    if (!mac || !out)
        return;
    for (int i = 0; i < 6; i++)
    {
        out[o++] = hex[mac[i] >> 4];
        out[o++] = hex[mac[i] & 0x0F];
        if (i != 5)
            out[o++] = ':';
    }
    out[o] = '\0';
}

bool mac_is_zero(const uint8_t mac[6])
{
    if (!mac)
        return false;
    for (int i = 0; i < 6; i++)
        if (mac[i] != 0)
            return false;
    return true;
}

bool mac_is_multicast(const uint8_t mac[6])
{
    return mac ? ((mac[0] & 0x01) != 0) : false;
}
