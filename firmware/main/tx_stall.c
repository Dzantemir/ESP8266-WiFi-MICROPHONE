/*
 * tx_stall.c — ESP8266 LMAC data-TX wedge detector.
 *
 * The closed WiFi lib (libpp.a esf_buf_alloc / esf_buf_recycle, called from
 * libnet80211 ieee80211_output.o) queues frames that sendto() has already
 * accepted. When the ROM TX state machine sticks, those buffers stop being
 * recycled, RX and beacons keep working, and nothing else but a full chip
 * reset clears it. Same approach as mongoose-os esp_esf_buf_monitor
 * (cesanta, Apache-2.0): --wrap the two symbols, reboot if pending buffers
 * make no progress.
 *
 * The wrappers only record pointers. They do not log, allocate, or take
 * locks: recycle can run from the WiFi task.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_system.h"

#include "stream_control.h"
#include "tx_stall.h"

static const char *TAG = "tx_stall";

struct pbuf;
struct esf_buf;

/* How many in-flight buffers we remember. The hardware queue is small;
 * once TX is stuck these slots stop clearing. */
#define TX_STALL_SLOTS 8
/* Poll period and how many quiet periods before reboot (~2 s). */
#define TX_STALL_POLL_MS 1000
#define TX_STALL_STRIKES 2
/* Ignore the bring-up window (assoc, DHCP, first beacons). */
#define TX_STALL_BOOT_GRACE_MS 8000

static struct esf_buf *volatile s_pending[TX_STALL_SLOTS];
static volatile uint32_t s_canary;

extern struct esf_buf *__real_esf_buf_alloc(struct pbuf *p, uint32_t type,
                                            uint32_t extra);
extern void __real_esf_buf_recycle(struct esf_buf *eb, uint32_t type);

struct esf_buf *__wrap_esf_buf_alloc(struct pbuf *p, uint32_t type,
                                     uint32_t extra)
{
    struct esf_buf *eb = __real_esf_buf_alloc(p, type, extra);
    if (eb != NULL)
    {
        for (int i = 0; i < TX_STALL_SLOTS; i++)
        {
            if (s_pending[i] == NULL)
            {
                s_pending[i] = eb;
                break;
            }
        }
    }
    return eb;
}

void __wrap_esf_buf_recycle(struct esf_buf *eb, uint32_t type)
{
    if (eb != NULL)
    {
        for (int i = 0; i < TX_STALL_SLOTS; i++)
        {
            if (s_pending[i] == eb)
            {
                s_pending[i] = NULL;
                s_canary++;
                break;
            }
        }
    }
    __real_esf_buf_recycle(eb, type);
}

void tx_stall_poll(void)
{
    static TickType_t s_last_poll;
    static TickType_t s_boot;
    static bool s_boot_valid;
    static uint32_t s_prev_canary;
    static uint8_t s_strikes;

    TickType_t now = xTaskGetTickCount();
    if (!s_boot_valid)
    {
        s_boot = now;
        s_boot_valid = true;
    }
    if ((now - s_boot) < pdMS_TO_TICKS(TX_STALL_BOOT_GRACE_MS))
        return;
    if ((now - s_last_poll) < pdMS_TO_TICKS(TX_STALL_POLL_MS))
        return;
    s_last_poll = now;

    int pending = 0;
    for (int i = 0; i < TX_STALL_SLOTS; i++)
    {
        if (s_pending[i] != NULL)
            pending++;
    }

    uint32_t canary = s_canary;
    if (pending == 0 || canary != s_prev_canary)
    {
        s_prev_canary = canary;
        s_strikes = 0;
        return;
    }

    /* Counter frozen and buffers still held. One idle management frame is
     * not the audio wedge; a live stream (or a backed-up queue) is. */
    if (!streaming_is_active() && pending < 3)
    {
        s_strikes = 0;
        return;
    }

    if (++s_strikes < TX_STALL_STRIKES)
    {
        ESP_LOGW(TAG, "TX not draining (pending=%d strike %u/%u)",
                 pending, (unsigned)s_strikes, (unsigned)TX_STALL_STRIKES);
        return;
    }

    ESP_LOGE(TAG, "WiFi TX stalled (esf_buf pending=%d, no recycle) — "
                  "full chip restart",
             pending);
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
}
