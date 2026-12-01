// Copyright 2018-2025 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// =============================================================================
// REFACTORED DRIVER — full concurrency-safe architecture
// =============================================================================
//
// Key model:
//   * i2s_drv_state_t: UNINIT / INSTALLING / STOPPED / RUNNING /
//                      RECONFIGURING / STOPPING / UNINSTALLING
//   * api_lock:        serialises control operations
//   * tx_users/rx_users: reference count of tasks inside write/read
//   * tx_waiters/rx_waiters: count of tasks blocked on DMA queue
//   * life_refs:        lifetime reference count for public API calls
//   * NULL sentinel:   pushed into DMA queue to wake blocked waiters
//
// Fixed issues:
//   * No recursive api_lock deadlock during waiter wake-up.
//   * set_clk() allocates new queues before stopping and never uninstalls.
//   * set_clk() preserves RUNNING/STOPPED state correctly.
//   * Task-context drain checks actual EOF status flags.
//   * Event queue is deleted by uninstall (driver-owned, as in original SDK).
//   * ISR does not process EOF descriptors on DMA error.
//   * ISR uses IRAM zero loop instead of memset().
//
// Additional fixes:
//   * write/read hold the data mux for the whole copy loop — no race
//     between concurrent writers/readers over curr_ptr. zero_dma_buffer()
//     deliberately does not take the mux and may overlap data access.
//   * set_clk() derives fifo_mod deterministically from (bits, channel)
//     instead of +/-2 arithmetic on the live register (removes the
//     uint32 underflow hazard and the dead ">5" clamps).
//   * install-failure cleanup nulls both obj->i2s_queue and the
//     caller-supplied *i2s_queue so neither dangles; no double
//     vQueueDelete() on a caller-visible handle.
//   * enable/disable_*_intr helpers no longer nest a redundant
//     critical section (callers already hold one).
//   * i2s_driver_uninstall(): state check, life_refs++ and the
//     INSTALLING/RUNNING -> UNINSTALLING transition happen in ONE
//     critical section (double-uninstall / use-after-free window closed).
//   * Event queue has a single policy: created by install, deleted by
//     uninstall (as in the original SDK). Install-failure paths rely on
//     i2s_cleanup_on_install_fail() only — no duplicated vQueueDelete().
//   * i2s_write/i2s_read/i2s_write_expand treat ticks_to_wait as a TOTAL
//     budget (mux + every queue wait) and return ESP_ERR_INVALID_STATE
//     when 0 bytes moved because the driver stopped underneath them.
//   * i2s_write_expand() expands in 256-byte stack chunks; no heap
//     allocation, so large inputs no longer fail with ESP_ERR_NO_MEM.
//
// Known limitations (inherited from the original SDK design, documented
// rather than "fixed", because changing them is a behavioural break):
//   * tx_desc_auto_clear zeroes an evicted TX buffer one DMA cycle late.
//     Stop resets the TX software cursor; any incomplete write is abandoned
//     and its bytes are not guaranteed to be submitted or replayed.
//     If silence on underrun is critical, feed zero-filled buffers.
//   * An I2S_EVENT_DMA_ERROR is reported, but drv_state stays RUNNING:
//     the driver does not auto-stop on descriptor errors. Treat the
//     event as "restart the stream" in the application.
//   * DMA free-queue capacity is dma_buf_count - 1 on purpose: a full
//     queue is how TX underrun (DMA outrunning the writer) is detected.
// =============================================================================

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <assert.h>
#include <math.h>
#include <float.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"

#include "esp8266/eagle_soc.h"
#include "esp8266/pin_mux_register.h"
#include "esp8266/i2s_register.h"
#include "esp8266/i2s_struct.h"
#include "esp8266/slc_register.h"
#include "esp8266/slc_struct.h"

#include "rom/ets_sys.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#include "driver/i2s.h"
#include "esp_wifi_types.h"
#include "esp_wifi.h"

static const char *I2S_TAG = "i2s";

extern void rom_i2c_writeReg_Mask(uint32_t block,
                                  uint32_t host_id,
                                  uint32_t reg_add,
                                  uint32_t msb,
                                  uint32_t lsb,
                                  uint32_t indata);

/* BBPLL block 0x67, host 4, register 4, bit 7: enable I2S audio-clock output.
 * This field is an output-gate setting, not a BBPLL lock/running status bit. */
#define I2S_BBPLL_BLOCK 0x67
#define I2S_BBPLL_HOST_ID 4
#define I2S_BBPLL_AUDIO_CLOCK_OUT_REG 4
#define I2S_BBPLL_AUDIO_CLOCK_OUT_BIT 7

#define I2S_MEMW() __asm__ __volatile__("memw" ::: "memory")

#define I2S_CHECK(a, str, ret_val)                                        \
    do                                                                    \
    {                                                                     \
        if (!(a))                                                         \
        {                                                                 \
            ESP_LOGE(I2S_TAG, "%s(%d): %s", __FUNCTION__, __LINE__, str); \
            return (ret_val);                                             \
        }                                                                 \
    } while (0)

#define dma_intr_enable() _xt_isr_unmask(1 << ETS_SLC_INUM)
#define dma_intr_disable() _xt_isr_mask(1 << ETS_SLC_INUM)
#define dma_intr_register(a, b) _xt_isr_attach(ETS_SLC_INUM, (a), (b))

#define I2S_MAX_BUFFER_SIZE (4 * 1024 * 1024)
#define I2S_BASE_CLK (2 * APB_CLK_FREQ)

#ifndef I2S_24BIT_FRAME_BCK
#define I2S_24BIT_FRAME_BCK 48
#endif

#define I2S_ENTER_CRITICAL() portENTER_CRITICAL()
#define I2S_EXIT_CRITICAL() portEXIT_CRITICAL()

/* Control-lock acquisition and active-user drain are bounded separately. */
#define I2S_API_LOCK_TIMEOUT_MS 2000
#define I2S_DRAIN_TIMEOUT_MS 2000

/* Single source of truth for the DMA buffer size limit (bytes).
 * SLC descriptor datalen/blocksize are 12-bit fields, but the driver
 * historically clamps to 4092 so the size stays a multiple of 4. */
#define I2S_DMA_BUF_MAX_BYTES 4092
#define I2S_PORT_VALID(port) (((int)(port) >= 0) && ((int)(port) < I2S_NUM_MAX))

/* Chunk size (samples) for i2s_write_expand(): expand in small pieces
 * instead of one huge heap allocation (ESP8266 heap is ~40 KB). */
#define I2S_EXPAND_CHUNK_SAMPLES 64   /* 64 samples * 4 B = 256 B of stack */

/* Locking invariant:
 *   Data paths use tx/rx mux; state admission, user counts and waiter counts
 *   are read/updated atomically in short critical sections. They never take
 *   api_lock. Control operations serialize with api_lock and release it before
 *   waiting for active users to drain. Do not introduce a reverse dependency. */

typedef struct lldesc
{
    uint32_t blocksize : 12;
    uint32_t datalen : 12;
    uint32_t unused : 5;
    uint32_t sub_sof : 1;
    uint32_t eof : 1;
    volatile uint32_t owner : 1;
    uint32_t *buf_ptr;
    struct lldesc *next_link_ptr;
} lldesc_t;

typedef struct
{
    char **buf;
    int buf_size;
    int buf_count;         /* number of buffers in this queue */
    int rw_pos;
    void *curr_ptr;
    SemaphoreHandle_t mux; /* protects curr_ptr / rw_pos only */
    QueueHandle_t queue;   /* holds buf pointers */
    lldesc_t **desc;
} i2s_dma_t;

/* Locking / state discipline (ESP8266 = single core):
 *  - drv_state is written under api_lock by control operations, or in a short
 *    critical section for install/uninstall publication. User admission and
 *    count updates use the same critical-section protocol. Drain waits happen
 *    with api_lock released.
 *  - Data paths acquire tx/rx mux and never acquire api_lock. Control paths
 *    may acquire api_lock and later a data mux, but only after active users
 *    reach zero. Never acquire api_lock beneath a held data mux.
 */
typedef struct
{
    i2s_port_t i2s_num;

    volatile i2s_drv_state_t drv_state;

    SemaphoreHandle_t api_lock;  /* serialises control operations */
    volatile bool install_failed; /* failed install retained for safe uninstall */

    volatile int tx_users; /* tasks inside TX API users, incl. write/zero */
    volatile int rx_users; /* tasks inside RX API users, incl. read/zero */

    volatile int tx_waiters; /* tasks blocked on tx->queue */
    volatile int rx_waiters; /* tasks blocked on rx->queue */

    volatile int life_refs; /* public API calls holding this object alive */

    int queue_size;
    QueueHandle_t i2s_queue; /* event queue — deleted by uninstall */

    int dma_buf_count;
    int dma_buf_len;
    int dma_buf_len_orig;

    i2s_dma_t *rx;
    i2s_dma_t *tx;

    int channel_num;
    int bytes_per_sample;
    int bits_per_sample;
    i2s_mode_t mode;
    uint32_t sample_rate;
    bool tx_desc_auto_clear;
    i2s_channel_fmt_t channel_format;

    volatile slc_struct_t *dma; /* SLC0 is volatile; keep the qualifier */
} i2s_obj_t;

static i2s_obj_t *p_i2s_obj[I2S_NUM_MAX] = {0};
static i2s_struct_t *I2S[I2S_NUM_MAX] = {&I2S0};

/* Type of the SLC int_st/int_clr bitfield union (typeof on a volatile lvalue would be volatile). */
typedef __typeof__(((slc_struct_t *)0)->int_st) i2s_slc_int_st_t;

/* Forward declarations. */
static i2s_dma_t *i2s_dma_queue_create(int dma_buf_count,
                                       int dma_buf_len,
                                       int sample_size);

static esp_err_t i2s_destroy_dma_queue(i2s_dma_t *dma);

static esp_err_t i2s_start_internal(i2s_port_t i2s_num);
static esp_err_t i2s_stop_internal(i2s_port_t i2s_num);

static void i2s_drain_pending_descriptors_task(i2s_port_t i2s_num,
                                               bool tx_done,
                                               bool rx_done,
                                               uint32_t rx_eof_des_addr,
                                               uint32_t tx_eof_des_addr);

static esp_err_t i2s_param_config(i2s_port_t i2s_num,
                                  const i2s_config_t *i2s_config);

static esp_err_t i2s_set_rate(i2s_port_t i2s_num,
                              uint32_t rate,
                              int bits_per_sample);

static esp_err_t i2s_set_clk_internal(i2s_obj_t *obj,
                                       uint32_t rate,
                                       i2s_bits_per_sample_t bits,
                                       i2s_channel_t ch,
                                       bool use_current_format,
                                       bool allow_installing);

static esp_err_t i2s_write_core(i2s_obj_t *obj,
                                const void *src,
                                size_t size,
                                size_t *bytes_written,
                                TickType_t ticks_to_wait);

/* ===========================================================================
 *  Lifetime / user accounting helpers.
 * ======================================================================== */

static i2s_obj_t *i2s_obj_acquire_internal(i2s_port_t i2s_num, bool allow_install_failed)
{
    if (!I2S_PORT_VALID(i2s_num))
        return NULL;

    i2s_obj_t *obj = NULL;

    I2S_ENTER_CRITICAL();
    if (p_i2s_obj[i2s_num] != NULL &&
        p_i2s_obj[i2s_num]->drv_state != I2S_DRV_UNINSTALLING &&
        (allow_install_failed || !p_i2s_obj[i2s_num]->install_failed))
    {
        obj = p_i2s_obj[i2s_num];
        obj->life_refs++;
    }
    I2S_EXIT_CRITICAL();

    return obj;
}

static i2s_obj_t *i2s_obj_acquire(i2s_port_t i2s_num)
{
    return i2s_obj_acquire_internal(i2s_num, false);
}

static void i2s_obj_release(i2s_obj_t *obj)
{
    if (obj == NULL)
        return;

    I2S_ENTER_CRITICAL();
    if (obj->life_refs > 0)
        obj->life_refs--;
    I2S_EXIT_CRITICAL();
}

static TickType_t i2s_ticks_remaining(TickType_t start_tick, TickType_t budget)
{
    if (budget == portMAX_DELAY)
        return portMAX_DELAY;
    TickType_t elapsed = xTaskGetTickCount() - start_tick;
    return (elapsed >= budget) ? 0 : (budget - elapsed);
}

static esp_err_t i2s_user_begin(i2s_obj_t *obj, bool is_tx)
{
    I2S_ENTER_CRITICAL();
    if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
    {
        I2S_EXIT_CRITICAL();
        return ESP_ERR_INVALID_STATE;
    }

    if (is_tx)
    {
        obj->tx_users++;
    }
    else
    {
        obj->rx_users++;
    }
    I2S_EXIT_CRITICAL();

    return ESP_OK;
}

static void i2s_user_end(i2s_obj_t *obj, bool is_tx)
{
    I2S_ENTER_CRITICAL();
    if (is_tx)
    {
        if (obj->tx_users > 0)
            obj->tx_users--;
    }
    else if (obj->rx_users > 0)
    {
        obj->rx_users--;
    }
    I2S_EXIT_CRITICAL();
}

static esp_err_t i2s_wait_dir_idle(i2s_obj_t *obj, bool is_tx)
{
    TickType_t start_tick = xTaskGetTickCount();
    const TickType_t limit_ticks = pdMS_TO_TICKS(I2S_DRAIN_TIMEOUT_MS);

    for (;;)
    {
        int users;
        I2S_ENTER_CRITICAL();
        users = is_tx ? obj->tx_users : obj->rx_users;
        I2S_EXIT_CRITICAL();

        if (users == 0)
            return ESP_OK;
        if ((xTaskGetTickCount() - start_tick) >= limit_ticks)
        {
            ESP_LOGE(I2S_TAG, "timeout waiting for %s users to drain",
                     is_tx ? "tx" : "rx");
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(1);
    }
}

static esp_err_t i2s_wait_tx_rx_idle(i2s_obj_t *obj)
{
    esp_err_t e;
    if (obj->mode & I2S_MODE_TX)
    {
        e = i2s_wait_dir_idle(obj, true);
        if (e != ESP_OK) return e;
    }
    if (obj->mode & I2S_MODE_RX)
    {
        e = i2s_wait_dir_idle(obj, false);
        if (e != ESP_OK) return e;
    }
    return ESP_OK;
}

/* Wake a blocked DMA-queue waiter without evicting real buffer pointers.
 * Returns ESP_ERR_TIMEOUT if the waiter or API lock does not drain in time. */
static esp_err_t i2s_wake_dir_waiters(i2s_obj_t *obj, bool is_tx, QueueHandle_t q)
{
    volatile int *waiters = is_tx ? &obj->tx_waiters : &obj->rx_waiters;

    if (q == NULL)
    {
        return ESP_OK;
    }

    /* NOTE: timeout is measured in ticks, not loop iterations.
     * pdMS_TO_TICKS(1) == 0 at the default 100 Hz tick rate, so
     * vTaskDelay(pdMS_TO_TICKS(1)) would be a bare yield and the
     * 2000-iteration loop would spin for milliseconds instead of
     * 2 seconds (and starve lower-priority waiters). Always delay
     * at least one tick. */
    TickType_t start_tick = xTaskGetTickCount();
    const TickType_t limit_ticks = pdMS_TO_TICKS(I2S_DRAIN_TIMEOUT_MS);
    bool wake_token_attempted = false;

    while ((xTaskGetTickCount() - start_tick) < limit_ticks)
    {
        int w;

        I2S_ENTER_CRITICAL();
        w = *waiters;
        I2S_EXIT_CRITICAL();

        if (w == 0)
        {
            return ESP_OK;
        }

        /* The direction data mutex permits at most one task to be blocked
         * in the DMA queue at a time. Send at most one token: repeating the
         * send while a waiter is merely slow to run can leave stale NULLs in
         * the queue after a failed stop/uninstall rollback. A real queued
         * buffer already suffices to wake the waiter. */
        if (!wake_token_attempted)
        {
            wake_token_attempted = true;
            if (uxQueueMessagesWaiting(q) == 0)
            {
                void *sentinel = NULL;
                (void)xQueueSend(q, &sentinel, 0);
            }
        }

        vTaskDelay(1);
    }

    return ESP_ERR_TIMEOUT;
}

/* Filter NULL wake tokens on rollback while a transitional state still
 * rejects new users. The helper proceeds only if the direction has no active
 * users and it can take the data mux. restore_intr is derived from the
 * pre-transition state: RUNNING implies this driver had SLC unmasked, while
 * STOPPED implies it was masked. */
static void i2s_clean_sentinels_if_idle(i2s_obj_t *obj, bool is_tx, bool restore_intr)
{
    if (obj == NULL)
        return;

    int users;
    i2s_dma_t *dma;
    I2S_ENTER_CRITICAL();
    users = is_tx ? obj->tx_users : obj->rx_users;
    dma = is_tx ? obj->tx : obj->rx;
    I2S_EXIT_CRITICAL();

    if (users != 0 || dma == NULL || dma->queue == NULL || dma->mux == NULL)
        return;
    if (xSemaphoreTake(dma->mux, 0) != pdTRUE)
        return;

    /* The queue capacity is dma_buf_count - 1 (at most 127). Since the
     * transitional state blocks new users and the data mux is held, rotate
     * the original number of entries in-place. Removing NULLs and appending
     * real pointers preserves their order without a large stack buffer. */
    dma_intr_disable();
    UBaseType_t count = uxQueueMessagesWaiting(dma->queue);
    for (UBaseType_t i = 0; i < count; ++i)
    {
        void *item = NULL;
        if (xQueueReceive(dma->queue, &item, 0) != pdPASS)
            break;
        if (item != NULL)
            (void)xQueueSend(dma->queue, &item, 0);
    }

    if (restore_intr)
        dma_intr_enable();
    xSemaphoreGive(dma->mux);
}

/* ===========================================================================
 *  Register-level helpers
 * ======================================================================== */

static esp_err_t i2s_reset_fifo(i2s_port_t i2s_num)
{
    if (!I2S_PORT_VALID(i2s_num))
        return ESP_ERR_INVALID_ARG;

    /* NOTE: i2s_start_internal() already holds a critical section when
     * calling this helper, so this is a nested ENTER. That matches the
     * original SDK (i2s_start -> i2s_reset_fifo / enable_*_intr) and is
     * safe on ESP8266 RTOS SDK. */
    I2S_ENTER_CRITICAL();
    I2S[i2s_num]->conf.rx_fifo_reset = 1;
    I2S[i2s_num]->conf.rx_fifo_reset = 0;
    I2S[i2s_num]->conf.tx_fifo_reset = 1;
    I2S[i2s_num]->conf.tx_fifo_reset = 0;
    I2S_EXIT_CRITICAL();

    return ESP_OK;
}

static esp_err_t i2s_enable_rx_intr(i2s_port_t i2s_num)
{
    if (!I2S_PORT_VALID(i2s_num))
        return ESP_ERR_INVALID_ARG;
    if (p_i2s_obj[i2s_num] == NULL)
        return ESP_FAIL;

    /* Called only from i2s_start_internal(), which already holds
     * a critical section — no nested lock needed here. */
    p_i2s_obj[i2s_num]->dma->int_ena.tx_suc_eof = 1;
    p_i2s_obj[i2s_num]->dma->int_ena.tx_dscr_err = 1;

    return ESP_OK;
}

static esp_err_t i2s_disable_rx_intr(i2s_port_t i2s_num)
{
    if (!I2S_PORT_VALID(i2s_num))
        return ESP_ERR_INVALID_ARG;
    if (p_i2s_obj[i2s_num] == NULL)
        return ESP_FAIL;

    /* Called only from i2s_stop_internal(), which already holds
     * a critical section — no nested lock needed here. */
    p_i2s_obj[i2s_num]->dma->int_ena.tx_suc_eof = 0;
    p_i2s_obj[i2s_num]->dma->int_ena.tx_dscr_err = 0;

    return ESP_OK;
}

static esp_err_t i2s_disable_tx_intr(i2s_port_t i2s_num)
{
    if (!I2S_PORT_VALID(i2s_num))
        return ESP_ERR_INVALID_ARG;
    if (p_i2s_obj[i2s_num] == NULL)
        return ESP_FAIL;

    /* Called only from i2s_stop_internal(), which already holds
     * a critical section — no nested lock needed here. */
    p_i2s_obj[i2s_num]->dma->int_ena.rx_eof = 0;
    p_i2s_obj[i2s_num]->dma->int_ena.rx_dscr_err = 0;

    return ESP_OK;
}

static esp_err_t i2s_enable_tx_intr(i2s_port_t i2s_num)
{
    if (!I2S_PORT_VALID(i2s_num))
        return ESP_ERR_INVALID_ARG;
    if (p_i2s_obj[i2s_num] == NULL)
        return ESP_FAIL;

    /* Called only from i2s_start_internal(), which already holds
     * a critical section — no nested lock needed here. */
    p_i2s_obj[i2s_num]->dma->int_ena.rx_eof = 1;
    p_i2s_obj[i2s_num]->dma->int_ena.rx_dscr_err = 1;

    return ESP_OK;
}

/* ===========================================================================
 *  ISR
 * ======================================================================== */

static void IRAM_ATTR i2s_zero_buffer_iram(void *buf, size_t len)
{
    volatile uint32_t *p = (volatile uint32_t *)buf;
    size_t words = len / 4;

    for (size_t i = 0; i < words; i++)
    {
        p[i] = 0;
    }
}

static void IRAM_ATTR i2s_intr_handler_default(void *arg)
{
    i2s_obj_t *p_i2s = (i2s_obj_t *)arg;
    volatile slc_struct_t *dma_reg = p_i2s->dma;

    i2s_event_t i2s_event = {0};
    void *discarded_buf = NULL;
    i2s_event_t discarded_event;

    BaseType_t high_priority_task_awoken = pdFALSE;
    lldesc_t *finish_desc;

    i2s_slc_int_st_t int_st_snap;
    int_st_snap.val = dma_reg->int_st.val;

    uint32_t rx_eof_des_addr_snap = dma_reg->rx_eof_des_addr;
    uint32_t tx_eof_des_addr_snap = dma_reg->tx_eof_des_addr;

    /* On DMA descriptor error: report event and do NOT parse EOF descriptors. */
    if (int_st_snap.tx_dscr_err || int_st_snap.rx_dscr_err)
    {
        if (p_i2s->i2s_queue)
        {
            i2s_event.type = I2S_EVENT_DMA_ERROR;
            i2s_event.size = 0;

            if (xQueueIsQueueFullFromISR(p_i2s->i2s_queue))
            {
                xQueueReceiveFromISR(p_i2s->i2s_queue, &discarded_event, &high_priority_task_awoken);
            }

            xQueueSendFromISR(p_i2s->i2s_queue, (void *)&i2s_event, &high_priority_task_awoken);
        }

        /* Clear ONLY the error bits before yielding so the SLC line is
         * deasserted even if the yield switches context immediately.
         * EOF bits (rx_eof / tx_suc_eof) stay pending and are handled by the
         * next ISR run. Clearing them here dropped the finished descriptor:
         * for RX its owner bit was never set back to 1, so DMA hit it again
         * on the next lap (another dscr_err) and that buffer was lost every
         * lap; for TX the buffer never returned to the free queue. */
        i2s_slc_int_st_t err_clr;
        err_clr.val = 0;
        err_clr.tx_dscr_err = 1;
        err_clr.rx_dscr_err = 1;
        dma_reg->int_clr.val = err_clr.val;
        I2S_MEMW();

        if (high_priority_task_awoken == pdTRUE)
        {
            portYIELD_FROM_ISR();
        }
        return;
    }

    /* TX done (DMA rx_eof) — return the finished buffer to the free queue. */
    if (int_st_snap.rx_eof && p_i2s->tx)
    {
        finish_desc = (lldesc_t *)rx_eof_des_addr_snap;

        if (finish_desc != NULL && finish_desc->buf_ptr != NULL)
        {
            if (xQueueIsQueueFullFromISR(p_i2s->tx->queue))
            {
                BaseType_t recv_ok = xQueueReceiveFromISR(p_i2s->tx->queue,
                                                          &discarded_buf,
                                                          &high_priority_task_awoken);

                if (recv_ok == pdPASS &&
                    p_i2s->tx_desc_auto_clear == true &&
                    discarded_buf != NULL)
                {
                    i2s_zero_buffer_iram(discarded_buf, (size_t)p_i2s->tx->buf_size);
                }
            }

            (void)xQueueSendFromISR(p_i2s->tx->queue,
                                    (void *)(&finish_desc->buf_ptr),
                                    &high_priority_task_awoken);

            if (p_i2s->i2s_queue)
            {
                i2s_event.type = I2S_EVENT_TX_DONE;
                i2s_event.size = (size_t)p_i2s->tx->buf_size;

                if (xQueueIsQueueFullFromISR(p_i2s->i2s_queue))
                {
                    (void)xQueueReceiveFromISR(p_i2s->i2s_queue,
                                               &discarded_event,
                                               &high_priority_task_awoken);
                }

                (void)xQueueSendFromISR(p_i2s->i2s_queue,
                                        (void *)&i2s_event,
                                        &high_priority_task_awoken);
            }
        }
    }

    /* RX done (DMA tx_suc_eof) — hand the filled buffer to the reader. */
    if (int_st_snap.tx_suc_eof && p_i2s->rx)
    {
        finish_desc = (lldesc_t *)tx_eof_des_addr_snap;

        if (finish_desc != NULL && finish_desc->buf_ptr != NULL)
        {
            finish_desc->owner = 1;

            if (xQueueIsQueueFullFromISR(p_i2s->rx->queue))
            {
                (void)xQueueReceiveFromISR(p_i2s->rx->queue,
                                           &discarded_buf,
                                           &high_priority_task_awoken);
            }

            (void)xQueueSendFromISR(p_i2s->rx->queue,
                                    (void *)(&finish_desc->buf_ptr),
                                    &high_priority_task_awoken);

            if (p_i2s->i2s_queue)
            {
                i2s_event.type = I2S_EVENT_RX_DONE;
                i2s_event.size = (size_t)p_i2s->rx->buf_size;

                if (xQueueIsQueueFullFromISR(p_i2s->i2s_queue))
                {
                    (void)xQueueReceiveFromISR(p_i2s->i2s_queue,
                                               &discarded_event,
                                               &high_priority_task_awoken);
                }

                (void)xQueueSendFromISR(p_i2s->i2s_queue,
                                        (void *)&i2s_event,
                                        &high_priority_task_awoken);
            }
        }
    }

    /* Clear the interrupt before yielding (see above). */
    dma_reg->int_clr.val = int_st_snap.val;
    I2S_MEMW();

    if (high_priority_task_awoken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}

/* ===========================================================================
 *  Task-context drain
 * ======================================================================== */

static void i2s_drain_pending_descriptors_task(i2s_port_t i2s_num,
                                                bool tx_done,
                                                bool rx_done,
                                                uint32_t rx_eof_des_addr,
                                                uint32_t tx_eof_des_addr)
{
    i2s_obj_t *obj = p_i2s_obj[i2s_num];

    if (obj == NULL)
        return;

    /* TX side: DMA rx_eof means a TX buffer finished transmitting. */
    if (tx_done && (obj->mode & I2S_MODE_TX) && obj->tx)
    {
        lldesc_t *finish_desc = (lldesc_t *)rx_eof_des_addr;

        if (finish_desc != NULL && finish_desc->buf_ptr != NULL)
        {
            QueueHandle_t queue = obj->tx->queue;

            if (uxQueueSpacesAvailable(queue) == 0)
            {
                void *discarded_buf = NULL;
                BaseType_t recv_ok = xQueueReceive(queue, &discarded_buf, 0);

                if (recv_ok == pdPASS &&
                    obj->tx_desc_auto_clear &&
                    discarded_buf != NULL)
                {
                    memset(discarded_buf, 0, obj->tx->buf_size);
                }
            }

            xQueueSend(queue, &finish_desc->buf_ptr, 0);
        }
    }

    /* RX side: DMA tx_suc_eof means an RX buffer finished receiving. */
    if (rx_done && (obj->mode & I2S_MODE_RX) && obj->rx)
    {
        lldesc_t *finish_desc = (lldesc_t *)tx_eof_des_addr;

        if (finish_desc != NULL && finish_desc->buf_ptr != NULL)
        {
            finish_desc->owner = 1;

            QueueHandle_t queue = obj->rx->queue;

            if (uxQueueSpacesAvailable(queue) == 0)
            {
                void *discarded_buf = NULL;
                (void)xQueueReceive(queue, &discarded_buf, 0);
            }

            xQueueSend(queue, &finish_desc->buf_ptr, 0);
        }
    }
}

/* ===========================================================================
 *  DMA queue create / destroy
 * ======================================================================== */

static esp_err_t i2s_destroy_dma_queue(i2s_dma_t *dma)
{
    int bux_idx;

    if (dma == NULL)
    {
        ESP_LOGE(I2S_TAG, "dma is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    for (bux_idx = 0; bux_idx < dma->buf_count; bux_idx++)
    {
        if (dma->desc && dma->desc[bux_idx])
        {
            heap_caps_free(dma->desc[bux_idx]);
        }

        if (dma->buf && dma->buf[bux_idx])
        {
            heap_caps_free(dma->buf[bux_idx]);
        }
    }

    if (dma->buf)
    {
        heap_caps_free(dma->buf);
    }

    if (dma->desc)
    {
        heap_caps_free(dma->desc);
    }

    if (dma->queue)
    {
        vQueueDelete(dma->queue);
    }

    if (dma->mux)
    {
        vSemaphoreDelete(dma->mux);
    }

    heap_caps_free(dma);

    return ESP_OK;
}

/* Decoupled creator: builds a complete DMA queue given explicit geometry.
 * Does not touch p_i2s_obj, so it is safe to call before switching state.
 */
static i2s_dma_t *i2s_dma_queue_create(int dma_buf_count,
                                       int dma_buf_len,
                                       int sample_size)
{
    int bux_idx;
    int buf_bytes = dma_buf_len * sample_size;

    if (sample_size <= 0 ||
        dma_buf_count < 2 ||
        dma_buf_count > 128 ||
        dma_buf_len <= 0 ||
        buf_bytes <= 0 ||
        buf_bytes > I2S_DMA_BUF_MAX_BYTES ||
        (buf_bytes % 4) != 0)
    {
        ESP_LOGE(I2S_TAG,
                 "Invalid DMA queue geometry: sample_size=%d, dma_buf_count=%d, dma_buf_len=%d, buf_bytes=%d",
                 sample_size,
                 dma_buf_count,
                 dma_buf_len,
                 buf_bytes);
        return NULL;
    }

    i2s_dma_t *dma = (i2s_dma_t *)heap_caps_zalloc(sizeof(i2s_dma_t), MALLOC_CAP_8BIT);
    if (dma == NULL)
    {
        ESP_LOGE(I2S_TAG, "Error malloc i2s_dma_t");
        return NULL;
    }

    dma->buf = (char **)heap_caps_zalloc(sizeof(char *) * dma_buf_count, MALLOC_CAP_8BIT);
    if (dma->buf == NULL)
    {
        ESP_LOGE(I2S_TAG, "Error malloc dma buffer pointer");
        heap_caps_free(dma);
        return NULL;
    }

    for (bux_idx = 0; bux_idx < dma_buf_count; bux_idx++)
    {
        dma->buf[bux_idx] = (char *)heap_caps_calloc(1, buf_bytes, MALLOC_CAP_8BIT);

        if (dma->buf[bux_idx] == NULL)
        {
            ESP_LOGE(I2S_TAG, "Error malloc dma buffer");

            for (int j = 0; j < bux_idx; j++)
            {
                if (dma->buf[j])
                    heap_caps_free(dma->buf[j]);
            }

            heap_caps_free(dma->buf);
            heap_caps_free(dma);
            return NULL;
        }

        if (((uintptr_t)dma->buf[bux_idx] & 3) != 0)
        {
            ESP_LOGE(I2S_TAG, "DMA buffer %d is not 4-byte aligned", bux_idx);

            for (int j = 0; j <= bux_idx; j++)
            {
                if (dma->buf[j])
                    heap_caps_free(dma->buf[j]);
            }

            heap_caps_free(dma->buf);
            heap_caps_free(dma);
            return NULL;
        }

        ESP_LOGD(I2S_TAG, "Addr[%d] = %p", bux_idx, dma->buf[bux_idx]);
    }

    dma->desc = (lldesc_t **)heap_caps_zalloc(sizeof(lldesc_t *) * dma_buf_count, MALLOC_CAP_8BIT);
    if (dma->desc == NULL)
    {
        ESP_LOGE(I2S_TAG, "Error malloc dma description");

        for (int j = 0; j < dma_buf_count; j++)
        {
            if (dma->buf[j])
                heap_caps_free(dma->buf[j]);
        }

        heap_caps_free(dma->buf);
        heap_caps_free(dma);
        return NULL;
    }

    for (bux_idx = 0; bux_idx < dma_buf_count; bux_idx++)
    {
        dma->desc[bux_idx] = (lldesc_t *)heap_caps_malloc(sizeof(lldesc_t), MALLOC_CAP_8BIT);

        if (dma->desc[bux_idx] == NULL)
        {
            ESP_LOGE(I2S_TAG, "Error malloc dma description entry");

            for (int j = 0; j < bux_idx; j++)
            {
                if (dma->desc[j])
                    heap_caps_free(dma->desc[j]);
            }

            heap_caps_free(dma->desc);

            for (int j = 0; j < dma_buf_count; j++)
            {
                if (dma->buf[j])
                    heap_caps_free(dma->buf[j]);
            }

            heap_caps_free(dma->buf);
            heap_caps_free(dma);
            return NULL;
        }

        if (((uintptr_t)dma->desc[bux_idx] & 3) != 0)
        {
            ESP_LOGE(I2S_TAG, "DMA descriptor %d is not 4-byte aligned", bux_idx);

            for (int j = 0; j <= bux_idx; j++)
            {
                if (dma->desc[j])
                    heap_caps_free(dma->desc[j]);
            }

            heap_caps_free(dma->desc);

            for (int j = 0; j < dma_buf_count; j++)
            {
                if (dma->buf[j])
                    heap_caps_free(dma->buf[j]);
            }

            heap_caps_free(dma->buf);
            heap_caps_free(dma);
            return NULL;
        }
    }

    for (bux_idx = 0; bux_idx < dma_buf_count; bux_idx++)
    {
        dma->desc[bux_idx]->owner = 1;
        dma->desc[bux_idx]->eof = 1;
        dma->desc[bux_idx]->sub_sof = 0;
        dma->desc[bux_idx]->datalen = buf_bytes;
        dma->desc[bux_idx]->blocksize = buf_bytes;
        dma->desc[bux_idx]->buf_ptr = (uint32_t *)dma->buf[bux_idx];
        dma->desc[bux_idx]->unused = 0;
        dma->desc[bux_idx]->next_link_ptr =
            (lldesc_t *)((bux_idx < (dma_buf_count - 1)) ? (dma->desc[bux_idx + 1]) : dma->desc[0]);
    }

    dma->queue = xQueueCreate(dma_buf_count - 1, sizeof(char *));
    dma->mux = xSemaphoreCreateMutex();

    if (dma->queue == NULL || dma->mux == NULL)
    {
        ESP_LOGE(I2S_TAG, "Error creating dma queue/mutex");

        if (dma->queue)
            vQueueDelete(dma->queue);

        if (dma->mux)
            vSemaphoreDelete(dma->mux);

        for (int j = 0; j < dma_buf_count; j++)
        {
            if (dma->desc[j])
                heap_caps_free(dma->desc[j]);

            if (dma->buf[j])
                heap_caps_free(dma->buf[j]);
        }

        heap_caps_free(dma->desc);
        heap_caps_free(dma->buf);
        heap_caps_free(dma);

        return NULL;
    }

    dma->rw_pos = 0;
    dma->buf_size = buf_bytes;
    dma->buf_count = dma_buf_count;
    dma->curr_ptr = NULL;

    ESP_LOGI(I2S_TAG,
             "DMA Malloc info, datalen=blocksize=%d, dma_buf_count=%d",
             buf_bytes,
             dma_buf_count);

    return dma;
}

/* ===========================================================================
 *  start / stop internal
 * ======================================================================== */

static esp_err_t i2s_start_internal(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK(p_i2s_obj[i2s_num], "i2s not installed yet", ESP_FAIL);

    i2s_obj_t *obj = p_i2s_obj[i2s_num];

    /* Initial start and explicit restart flush old queue entries and reset
     * cursors under the data mutex; queued RX frames are intentionally lost. */
    if (obj->tx)
    {
        xSemaphoreTake(obj->tx->mux, portMAX_DELAY);

        if (obj->tx->queue)
            xQueueReset(obj->tx->queue);

        obj->tx->curr_ptr = NULL;
        obj->tx->rw_pos = 0;

        xSemaphoreGive(obj->tx->mux);
    }

    if (obj->rx)
    {
        xSemaphoreTake(obj->rx->mux, portMAX_DELAY);

        if (obj->rx->queue)
            xQueueReset(obj->rx->queue);

        obj->rx->curr_ptr = NULL;
        obj->rx->rw_pos = 0;

        xSemaphoreGive(obj->rx->mux);
    }

    I2S_ENTER_CRITICAL();

    i2s_reset_fifo(i2s_num);

    obj->dma->conf0.rx_rst = 1;
    obj->dma->conf0.rx_rst = 0;
    obj->dma->conf0.tx_rst = 1;
    obj->dma->conf0.tx_rst = 0;
    I2S_MEMW();

    I2S[i2s_num]->conf.tx_reset = 1;
    I2S[i2s_num]->conf.tx_reset = 0;
    I2S[i2s_num]->conf.rx_reset = 1;
    I2S[i2s_num]->conf.rx_reset = 0;
    I2S_MEMW();

    dma_intr_disable();

    obj->dma->int_clr.val = 0xFFFFFFFF;
    I2S_MEMW();

    if (obj->tx)
    {
        for (int i = 0; i < obj->dma_buf_count; i++)
        {
            if (obj->tx->desc && obj->tx->desc[i])
                obj->tx->desc[i]->owner = 1;
        }
    }

    if (obj->rx)
    {
        for (int i = 0; i < obj->dma_buf_count; i++)
        {
            if (obj->rx->desc && obj->rx->desc[i])
                obj->rx->desc[i]->owner = 1;
        }
    }

    if ((obj->mode & I2S_MODE_TX) && obj->tx)
    {
        i2s_enable_tx_intr(i2s_num);
        obj->dma->rx_link.start = 1;
    }

    if ((obj->mode & I2S_MODE_RX) && obj->rx)
    {
        i2s_enable_rx_intr(i2s_num);
        obj->dma->tx_link.start = 1;
    }

    I2S_MEMW();

    /* ESP8266 I2S uses the same clock domain for TX and RX.
     * Keep both I2S units started together; DMA direction is controlled
     * independently through the SLC TX/RX links above. */
    I2S[i2s_num]->conf.val |= I2S_I2S_TX_START | I2S_I2S_RX_START;
    I2S_MEMW();

    I2S[i2s_num]->conf.val |= I2S_I2S_RESET_MASK;
    I2S_MEMW();

    I2S[i2s_num]->conf.val &= ~I2S_I2S_RESET_MASK;
    I2S_MEMW();

    /* Clear any stale DMA interrupt flags before enabling the interrupt. */
    obj->dma->int_clr.val = 0xFFFFFFFF;
    I2S_MEMW();

    dma_intr_enable();

    I2S_EXIT_CRITICAL();

    return ESP_OK;
}

static esp_err_t i2s_stop_internal(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK(p_i2s_obj[i2s_num], "i2s not installed yet", ESP_FAIL);

    i2s_obj_t *obj = p_i2s_obj[i2s_num];

    uint32_t int_st_snap_val;
    uint32_t rx_eof_des_addr_snap;
    uint32_t tx_eof_des_addr_snap;
    bool tx_done = false; /* DMA rx_eof: TX buffer finished */
    bool rx_done = false; /* DMA tx_suc_eof: RX buffer finished */

    I2S_ENTER_CRITICAL();

    dma_intr_disable();

    if (obj->mode & I2S_MODE_TX)
    {
        obj->dma->rx_link.stop = 1;
    }

    if (obj->mode & I2S_MODE_RX)
    {
        obj->dma->tx_link.stop = 1;
    }

    I2S[i2s_num]->conf.val &= ~(I2S_I2S_TX_START | I2S_I2S_RX_START);
    I2S_MEMW();

    /* Snapshot interrupt status BEFORE disabling int_ena.
     * Use the snapshot for ALL subsequent checks — do NOT re-read the register.
     * Per slc_struct.h: rx_eof = bit 17, tx_suc_eof = bit 15. */
    int_st_snap_val = obj->dma->int_st.val;
    rx_eof_des_addr_snap = obj->dma->rx_eof_des_addr;
    tx_eof_des_addr_snap = obj->dma->tx_eof_des_addr;
    i2s_slc_int_st_t int_st_snap;
    int_st_snap.val = int_st_snap_val;
    /* Do not trust EOF descriptor addresses when a descriptor error
     * is pending (same rule as in the ISR): the address may be stale. */
    if (int_st_snap.tx_dscr_err || int_st_snap.rx_dscr_err)
    {
        tx_done = false;
        rx_done = false;
    }
    else
    {
        tx_done = int_st_snap.rx_eof ? true : false;
        rx_done = int_st_snap.tx_suc_eof ? true : false;
    }

    /* Disable interrupt sources. */
    if (obj->mode & I2S_MODE_TX)
    {
        i2s_disable_tx_intr(i2s_num);
    }

    if (obj->mode & I2S_MODE_RX)
    {
        i2s_disable_rx_intr(i2s_num);
    }

    I2S_EXIT_CRITICAL();

    /* Task-context drain — regular queue API, not FromISR. */
    i2s_drain_pending_descriptors_task(i2s_num, tx_done, rx_done,
                                       rx_eof_des_addr_snap, tx_eof_des_addr_snap);

    I2S_ENTER_CRITICAL();
    obj->dma->int_clr.val = int_st_snap_val;
    I2S_MEMW();
    I2S_EXIT_CRITICAL();

    /* Reset read/write cursors under data mutex. */
    if (obj->tx)
    {
        xSemaphoreTake(obj->tx->mux, portMAX_DELAY);
        /* Stop abandons the incomplete TX software cursor. The partial write
         * is not guaranteed to be submitted or replayed after restart. */
        obj->tx->curr_ptr = NULL;
        obj->tx->rw_pos = 0;
        xSemaphoreGive(obj->tx->mux);
    }

    if (obj->rx)
    {
        xSemaphoreTake(obj->rx->mux, portMAX_DELAY);
        obj->rx->curr_ptr = NULL;
        obj->rx->rw_pos = 0;
        xSemaphoreGive(obj->rx->mux);
    }

    return ESP_OK;
}

/* ===========================================================================
 *  Public start / stop wrappers
 * ======================================================================== */

esp_err_t i2s_start(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);

    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "i2s_start: api_lock busy");
        i2s_obj_release(obj);
        return ESP_ERR_TIMEOUT;
    }

    if (obj->drv_state == I2S_DRV_RUNNING)
    {
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return ESP_OK;
    }
    if (obj->drv_state != I2S_DRV_STOPPED || obj->install_failed)
    {
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_STATE;
    }

    /* zero_dma_buffer() is permitted while STOPPED and pins queues with
     * user counters. Reserve the transition so no new zero call can enter,
     * then drain those users before start_internal resets queue/cursor state. */
    obj->drv_state = I2S_DRV_RECONFIGURING;
    xSemaphoreGive(obj->api_lock);

    esp_err_t drain_err = i2s_wait_tx_rx_idle(obj);
    if (drain_err != ESP_OK)
    {
        xSemaphoreTake(obj->api_lock, portMAX_DELAY);
        obj->drv_state = I2S_DRV_STOPPED;
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return drain_err;
    }

    xSemaphoreTake(obj->api_lock, portMAX_DELAY);
    if (obj->drv_state != I2S_DRV_RECONFIGURING)
    {
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = i2s_start_internal(i2s_num);
    if (ret == ESP_OK)
    {
        obj->drv_state = I2S_DRV_RUNNING;
    }
    else
    {
        /* Try to restore a known stopped hardware state before advertising it. */
        esp_err_t stop_err = i2s_stop_internal(i2s_num);
        obj->drv_state = (stop_err == ESP_OK) ? I2S_DRV_STOPPED : I2S_DRV_RUNNING;
        if (stop_err != ESP_OK)
            ESP_LOGE(I2S_TAG, "i2s_start: failed to roll back partially started hardware");
    }

    xSemaphoreGive(obj->api_lock);
    i2s_obj_release(obj);
    return ret;
}

esp_err_t i2s_stop(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);

    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "i2s_stop: api_lock busy");
        i2s_obj_release(obj);
        return ESP_ERR_TIMEOUT;
    }

    if (obj->drv_state == I2S_DRV_STOPPED)
    {
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return ESP_OK;
    }

    if (obj->drv_state != I2S_DRV_RUNNING)
    {
        /* STOPPING / RECONFIGURING / INSTALLING / UNINSTALLING:
         * the driver is not stopped yet, so ESP_OK would lie. */
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_STATE;
    }

    obj->drv_state = I2S_DRV_STOPPING;

    QueueHandle_t tq = obj->tx ? obj->tx->queue : NULL;
    QueueHandle_t rq = obj->rx ? obj->rx->queue : NULL;

    xSemaphoreGive(obj->api_lock);

    /* Wake blocked waiters OUTSIDE api_lock. */
    if (obj->mode & I2S_MODE_TX)
    {
        i2s_wake_dir_waiters(obj, true, tq);
    }

    if (obj->mode & I2S_MODE_RX)
    {
        i2s_wake_dir_waiters(obj, false, rq);
    }

    esp_err_t drain_err = i2s_wait_tx_rx_idle(obj);
    if (drain_err != ESP_OK)
    {
        ESP_LOGE(I2S_TAG, "i2s_stop: drain timeout, aborting stop to prevent corruption");
        i2s_clean_sentinels_if_idle(obj, true, true);
        i2s_clean_sentinels_if_idle(obj, false, true);
        xSemaphoreTake(obj->api_lock, portMAX_DELAY);
        obj->drv_state = I2S_DRV_RUNNING;
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return drain_err;
    }
    xSemaphoreTake(obj->api_lock, portMAX_DELAY);
    esp_err_t ret = i2s_stop_internal(i2s_num);
    obj->drv_state = (ret == ESP_OK) ? I2S_DRV_STOPPED : I2S_DRV_RUNNING;
    xSemaphoreGive(obj->api_lock);
    i2s_obj_release(obj);
    return ret;
}

/* ===========================================================================
 *  Pin config
 * ======================================================================== */

esp_err_t i2s_set_pin(i2s_port_t i2s_num, const i2s_pin_config_t *pin)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK(pin, "param null", ESP_ERR_INVALID_ARG);

    if (pin->bck_o_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_MTDO_U, FUNC_I2SO_BCK);
    }

    if (pin->ws_o_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO2_U, FUNC_I2SO_WS);
    }

    if (pin->data_out_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_U0RXD_U, FUNC_I2SO_DATA);
    }

    if (pin->bck_i_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_MTCK_U, FUNC_I2SI_BCK);
    }

    if (pin->ws_i_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_MTMS_U, FUNC_I2SI_WS);
    }

    if (pin->data_in_en > 0)
    {
        PIN_FUNC_SELECT(PERIPHS_IO_MUX_MTDI_U, FUNC_I2SI_DATA);
    }

    return ESP_OK;
}

/* ===========================================================================
 *  Clock divider calculation
 * ======================================================================== */

static esp_err_t i2s_set_rate(i2s_port_t i2s_num, uint32_t rate, int bits_per_sample)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK(p_i2s_obj[i2s_num], "i2s not installed yet", ESP_FAIL);
    I2S_CHECK((rate > 0), "rate must be > 0", ESP_ERR_INVALID_ARG);

    uint8_t bck_div = 1;
    uint8_t mclk_div = 1;

    /* BCK cycles per frame. bits_mod is written as (bits & 0xF): 16 -> 0,
     * 24 -> 8, i.e. the channel slot is `bits` BCK long, so a stereo frame is
     * 2*bits BCK: 32 for 16-bit, 48 for 24-bit. The stock SDK divides by 32
     * for both, which makes the real 24-bit sample rate 2/3 of the requested
     * one. Override with -DI2S_24BIT_FRAME_BCK=32 to get the SDK behaviour. */
    float scaled_base_freq =
        (float)I2S_BASE_CLK /
        (bits_per_sample == I2S_BITS_PER_SAMPLE_16BIT ? 32.0f : (float)I2S_24BIT_FRAME_BCK);

    float delta_best = FLT_MAX;

    for (uint8_t i = 1; i < 64; i++)
    {
        for (uint8_t j = i; j < 64; j++)
        {
            float new_delta = fabsf((scaled_base_freq / i / j) - (float)rate);

            if (new_delta < delta_best)
            {
                delta_best = new_delta;
                bck_div = i;
                mclk_div = j;

                if (new_delta == 0.0f)
                    goto done;
            }
        }
    }

done:
    I2S_ENTER_CRITICAL();
    I2S[i2s_num]->conf.bck_div_num = bck_div & 0x3F;
    I2S[i2s_num]->conf.clkm_div_num = mclk_div & 0x3F;
    I2S_MEMW();
    I2S_EXIT_CRITICAL();

    p_i2s_obj[i2s_num]->sample_rate = rate;

    return ESP_OK;
}

/* ===========================================================================
 *  i2s_set_clk
 * ======================================================================== */

static esp_err_t i2s_set_clk_internal(i2s_obj_t *obj,
                                       uint32_t rate,
                                       i2s_bits_per_sample_t bits,
                                       i2s_channel_t ch,
                                       bool use_current_format,
                                       bool allow_installing)
{
    I2S_CHECK(obj != NULL, "i2s object is NULL", ESP_ERR_INVALID_STATE);
    I2S_CHECK(rate > 0, "rate must be > 0", ESP_ERR_INVALID_ARG);

    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "i2s_set_clk: api_lock busy");
        return ESP_ERR_TIMEOUT;
    }

    if (use_current_format)
    {
        if (obj->bytes_per_sample <= 0)
        {
            xSemaphoreGive(obj->api_lock);
            ESP_LOGE(I2S_TAG, "bits_per_sample not set");
            return ESP_ERR_INVALID_ARG;
        }
        bits = (i2s_bits_per_sample_t)obj->bits_per_sample;
        ch = (i2s_channel_t)obj->channel_num;
    }

    if (ch != I2S_CHANNEL_MONO && ch != I2S_CHANNEL_STEREO)
    {
        xSemaphoreGive(obj->api_lock);
        ESP_LOGE(I2S_TAG, "channel must be 1 (mono) or 2 (stereo)");
        return ESP_ERR_INVALID_ARG;
    }

    if (bits % 8 != 0 ||
        bits > I2S_BITS_PER_SAMPLE_24BIT ||
        bits < I2S_BITS_PER_SAMPLE_16BIT)
    {
        xSemaphoreGive(obj->api_lock);
        ESP_LOGE(I2S_TAG, "Invalid bits per sample");
        return ESP_ERR_INVALID_ARG;
    }

    i2s_drv_state_t prev_state = obj->drv_state;
    if (prev_state != I2S_DRV_RUNNING &&
        prev_state != I2S_DRV_STOPPED &&
        !(allow_installing && prev_state == I2S_DRV_INSTALLING))
    {
        xSemaphoreGive(obj->api_lock);
        return ESP_ERR_INVALID_STATE;
    }

    int new_bytes_per_sample = (bits == I2S_BITS_PER_SAMPLE_16BIT) ? 2 : 4;
    int new_channel_num = (ch == I2S_CHANNEL_STEREO) ? 2 : 1;
    int new_sample_size = new_bytes_per_sample * new_channel_num;

    bool need_rebuild = (bits != obj->bits_per_sample) || (obj->channel_num != ch);
    int new_dma_buf_len = obj->dma_buf_len;

    /* A rate-only change must keep the geometry of the existing DMA queues.
     * Recomputing from dma_buf_len_orig here would make obj->dma_buf_len disagree
     * with the already allocated buffers when the original length was clamped. */
    if (need_rebuild)
    {
        new_dma_buf_len = obj->dma_buf_len_orig;
        if (new_dma_buf_len * new_sample_size > I2S_DMA_BUF_MAX_BYTES)
        {
            ESP_LOGW(I2S_TAG,
                     "dma_buf_len %d clamped to %d (max %d bytes per buffer)",
                     new_dma_buf_len,
                     I2S_DMA_BUF_MAX_BYTES / new_sample_size,
                     I2S_DMA_BUF_MAX_BYTES);
            new_dma_buf_len = I2S_DMA_BUF_MAX_BYTES / new_sample_size;
        }
    }

    int buf_size_chk = new_dma_buf_len * new_sample_size;
    while ((buf_size_chk % 4) != 0 && new_dma_buf_len > 1)
    {
        new_dma_buf_len--;
        buf_size_chk -= new_sample_size;
    }

    if ((buf_size_chk % 4) != 0 || buf_size_chk <= 0)
    {
        ESP_LOGE(I2S_TAG,
                 "DMA buffer size (%d bytes) must be a positive multiple of 4",
                 buf_size_chk);
        xSemaphoreGive(obj->api_lock);
        return ESP_ERR_INVALID_ARG;
    }

    i2s_dma_t *new_tx = NULL;
    i2s_dma_t *new_rx = NULL;

    if (need_rebuild)
    {
        if (obj->mode & I2S_MODE_TX)
        {
            new_tx = i2s_dma_queue_create(obj->dma_buf_count,
                                          new_dma_buf_len,
                                          new_sample_size);
            if (new_tx == NULL)
            {
                ESP_LOGE(I2S_TAG,
                         "Failed to allocate new tx dma queue (OOM) — old state preserved");
                xSemaphoreGive(obj->api_lock);
                return ESP_ERR_NO_MEM;
            }
        }

        if (obj->mode & I2S_MODE_RX)
        {
            new_rx = i2s_dma_queue_create(obj->dma_buf_count,
                                          new_dma_buf_len,
                                          new_sample_size);
            if (new_rx == NULL)
            {
                ESP_LOGE(I2S_TAG,
                         "Failed to allocate new rx dma queue (OOM) — old state preserved");
                if (new_tx)
                    i2s_destroy_dma_queue(new_tx);
                xSemaphoreGive(obj->api_lock);
                return ESP_ERR_NO_MEM;
            }
        }
    }

    /* Publish the transition while holding api_lock. New write/read/control
     * operations will reject RECONFIGURING; already-active users drain safely. */
    obj->drv_state = I2S_DRV_RECONFIGURING;
    QueueHandle_t tq = obj->tx ? obj->tx->queue : NULL;
    QueueHandle_t rq = obj->rx ? obj->rx->queue : NULL;
    xSemaphoreGive(obj->api_lock);

    if (obj->mode & I2S_MODE_TX)
        (void)i2s_wake_dir_waiters(obj, true, tq);
    if (obj->mode & I2S_MODE_RX)
        (void)i2s_wake_dir_waiters(obj, false, rq);

    esp_err_t drain_err = i2s_wait_tx_rx_idle(obj);
    if (drain_err != ESP_OK)
    {
        ESP_LOGE(I2S_TAG, "i2s_set_clk: drain timeout, aborting reconfiguration");
        i2s_clean_sentinels_if_idle(obj, true, prev_state == I2S_DRV_RUNNING);
        i2s_clean_sentinels_if_idle(obj, false, prev_state == I2S_DRV_RUNNING);
        if (new_tx)
            i2s_destroy_dma_queue(new_tx);
        if (new_rx)
            i2s_destroy_dma_queue(new_rx);
        xSemaphoreTake(obj->api_lock, portMAX_DELAY);
        obj->drv_state = prev_state;
        xSemaphoreGive(obj->api_lock);
        return drain_err;
    }

    /* No users remain. Reacquire the control lock and serialize all hardware,
     * queue-pointer and format changes through the final state publication. */
    xSemaphoreTake(obj->api_lock, portMAX_DELAY);
    (void)i2s_stop_internal(obj->i2s_num);

    if (obj->tx)
    {
        xSemaphoreTake(obj->tx->mux, portMAX_DELAY);
        if (obj->tx->queue)
            xQueueReset(obj->tx->queue);
        obj->tx->curr_ptr = NULL;
        obj->tx->rw_pos = 0;
        xSemaphoreGive(obj->tx->mux);
    }
    if (obj->rx)
    {
        xSemaphoreTake(obj->rx->mux, portMAX_DELAY);
        if (obj->rx->queue)
            xQueueReset(obj->rx->queue);
        obj->rx->curr_ptr = NULL;
        obj->rx->rw_pos = 0;
        xSemaphoreGive(obj->rx->mux);
    }

    esp_err_t rate_err = i2s_set_rate(obj->i2s_num, rate, bits);
    if (rate_err != ESP_OK)
    {
        if (new_tx)
            i2s_destroy_dma_queue(new_tx);
        if (new_rx)
            i2s_destroy_dma_queue(new_rx);
        esp_err_t restart_err = ESP_OK;
        if (prev_state == I2S_DRV_RUNNING)
            restart_err = i2s_start_internal(obj->i2s_num);
        if (prev_state == I2S_DRV_RUNNING && restart_err != ESP_OK)
        {
            /* A failed restart may have partially enabled DMA. Roll it back
             * before publishing STOPPED; if rollback also fails, retain the
             * conservative RUNNING state so callers do not assume quiescence. */
            esp_err_t rollback_err = i2s_stop_internal(obj->i2s_num);
            obj->drv_state = (rollback_err == ESP_OK) ? I2S_DRV_STOPPED
                                                       : I2S_DRV_RUNNING;
        }
        else if (prev_state == I2S_DRV_INSTALLING)
        {
            /* Failed-install cleanup owns the next transition. */
            obj->drv_state = I2S_DRV_INSTALLING;
        }
        else
        {
            obj->drv_state = (prev_state == I2S_DRV_RUNNING)
                                 ? I2S_DRV_RUNNING
                                 : I2S_DRV_STOPPED;
        }
        xSemaphoreGive(obj->api_lock);
        return rate_err;
    }

    i2s_channel_fmt_t cf = obj->channel_format;
    if (obj->channel_num != ch)
    {
        if (ch == I2S_CHANNEL_STEREO && cf >= I2S_CHANNEL_FMT_ONLY_RIGHT)
        {
            /* Mono-only formats have no remembered stereo partner. Restore
             * ordinary RIGHT_LEFT stereo rather than duplicating one channel. */
            cf = I2S_CHANNEL_FMT_RIGHT_LEFT;
            obj->channel_format = cf;
        }
        else if (ch == I2S_CHANNEL_MONO && cf < I2S_CHANNEL_FMT_ONLY_RIGHT)
        {
            cf = (cf == I2S_CHANNEL_FMT_ALL_LEFT) ? I2S_CHANNEL_FMT_ONLY_LEFT
                                                  : I2S_CHANNEL_FMT_ONLY_RIGHT;
            obj->channel_format = cf;
        }
    }

    /* Keep channel registers derived from the final channel format. */
    uint32_t chan_mod = (cf < I2S_CHANNEL_FMT_ONLY_RIGHT)
                            ? (uint32_t)cf
                            : (uint32_t)(cf >> 1);
    I2S[obj->i2s_num]->conf_chan.tx_chan_mod = chan_mod;
    I2S[obj->i2s_num]->conf_chan.rx_chan_mod = chan_mod;

    obj->channel_num = new_channel_num;
    obj->bits_per_sample = bits;
    obj->bytes_per_sample = new_bytes_per_sample;
    obj->dma_buf_len = new_dma_buf_len;

    if (need_rebuild)
    {
        i2s_dma_t *old_tx = obj->tx;
        i2s_dma_t *old_rx = obj->rx;

        if (new_tx)
        {
            obj->tx = new_tx;
            obj->dma->rx_link.addr = (uint32_t)obj->tx->desc[0];
        }
        if (new_rx)
        {
            obj->rx = new_rx;
            I2S[obj->i2s_num]->rx_eof_num =
                (obj->dma_buf_len * obj->channel_num * obj->bytes_per_sample) / 4;
            obj->dma->tx_link.addr = (uint32_t)obj->rx->desc[0];
        }
        if (old_tx)
            i2s_destroy_dma_queue(old_tx);
        if (old_rx)
            i2s_destroy_dma_queue(old_rx);
    }
    else if (obj->mode & I2S_MODE_RX)
    {
        I2S[obj->i2s_num]->rx_eof_num =
            (obj->dma_buf_len * obj->channel_num * obj->bytes_per_sample) / 4;
    }

    uint32_t fifo_mod = 0;
    if (bits >= I2S_BITS_PER_SAMPLE_24BIT)
        fifo_mod |= 2u;
    if (new_channel_num == I2S_CHANNEL_MONO)
        fifo_mod |= 1u;
    I2S[obj->i2s_num]->fifo_conf.tx_fifo_mod = fifo_mod;
    I2S[obj->i2s_num]->fifo_conf.rx_fifo_mod = fifo_mod;
    I2S[obj->i2s_num]->conf.bits_mod =
        (bits == I2S_BITS_PER_SAMPLE_16BIT) ? 0 : 8;
    I2S_MEMW();

    esp_err_t start_err = ESP_OK;
    if (prev_state == I2S_DRV_RUNNING)
        start_err = i2s_start_internal(obj->i2s_num);

    if (prev_state == I2S_DRV_RUNNING && start_err == ESP_OK)
    {
        obj->drv_state = I2S_DRV_RUNNING;
    }
    else if (prev_state == I2S_DRV_RUNNING)
    {
        /* Do not claim STOPPED after a partial hardware start unless the
         * best-effort rollback confirms that DMA was halted. */
        esp_err_t rollback_err = i2s_stop_internal(obj->i2s_num);
        obj->drv_state = (rollback_err == ESP_OK) ? I2S_DRV_STOPPED
                                                   : I2S_DRV_RUNNING;
        if (rollback_err != ESP_OK)
            ESP_LOGE(I2S_TAG, "i2s_set_clk: failed to roll back partial restart");
    }
    else if (prev_state == I2S_DRV_INSTALLING)
    {
        obj->drv_state = I2S_DRV_INSTALLING;
    }
    else
    {
        obj->drv_state = I2S_DRV_STOPPED;
    }
    xSemaphoreGive(obj->api_lock);

    return start_err;
}

esp_err_t i2s_set_clk(i2s_port_t i2s_num,
                      uint32_t rate,
                      i2s_bits_per_sample_t bits,
                      i2s_channel_t ch)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);
    esp_err_t ret = i2s_set_clk_internal(obj, rate, bits, ch, false, false);
    i2s_obj_release(obj);
    return ret;
}

esp_err_t i2s_set_sample_rates(i2s_port_t i2s_num, uint32_t rate)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);
    esp_err_t ret = i2s_set_clk_internal(obj, rate, 0, 0, true, false);
    i2s_obj_release(obj);
    return ret;
}

/* ===========================================================================
 *  param_config
 * ======================================================================== */

static esp_err_t i2s_param_config(i2s_port_t i2s_num, const i2s_config_t *i2s_config)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK(p_i2s_obj[i2s_num], "i2s not installed yet", ESP_FAIL);
    I2S_CHECK((i2s_config), "param null", ESP_ERR_INVALID_ARG);

    i2s_reset_fifo(i2s_num);
    I2S_MEMW();

    I2S[i2s_num]->conf.tx_reset = 1;
    I2S[i2s_num]->conf.tx_reset = 0;
    I2S[i2s_num]->conf.rx_reset = 1;
    I2S[i2s_num]->conf.rx_reset = 0;
    I2S_MEMW();

    I2S[i2s_num]->int_ena.val = 0;

    p_i2s_obj[i2s_num]->dma->conf0.rx_rst = 1;
    p_i2s_obj[i2s_num]->dma->conf0.rx_rst = 0;
    p_i2s_obj[i2s_num]->dma->conf0.tx_rst = 1;
    p_i2s_obj[i2s_num]->dma->conf0.tx_rst = 0;
    I2S_MEMW();

    p_i2s_obj[i2s_num]->dma->conf0.txdata_burst_en = 0;
    p_i2s_obj[i2s_num]->dma->conf0.txdscr_burst_en = 1;

    p_i2s_obj[i2s_num]->dma->rx_dscr_conf.rx_fill_mode = 0;
    p_i2s_obj[i2s_num]->dma->rx_dscr_conf.rx_eof_mode = 0;
    p_i2s_obj[i2s_num]->dma->rx_dscr_conf.rx_fill_en = 0;
    p_i2s_obj[i2s_num]->dma->rx_dscr_conf.token_no_replace = 1;
    p_i2s_obj[i2s_num]->dma->rx_dscr_conf.infor_no_replace = 1;
    I2S_MEMW();

    I2S[i2s_num]->fifo_conf.dscr_en = 0;
    I2S_MEMW();

    uint32_t tx_chan_mod_init =
        (i2s_config->channel_format < I2S_CHANNEL_FMT_ONLY_RIGHT)
            ? (uint32_t)i2s_config->channel_format
            : (uint32_t)(i2s_config->channel_format >> 1);

    uint32_t rx_chan_mod_init =
        (i2s_config->channel_format < I2S_CHANNEL_FMT_ONLY_RIGHT)
            ? (uint32_t)i2s_config->channel_format
            : (uint32_t)(i2s_config->channel_format >> 1);

    I2S[i2s_num]->conf_chan.tx_chan_mod = tx_chan_mod_init;
    I2S[i2s_num]->fifo_conf.tx_fifo_mod =
        (i2s_config->channel_format < I2S_CHANNEL_FMT_ONLY_RIGHT) ? 0 : 1;

    I2S[i2s_num]->conf_chan.rx_chan_mod = rx_chan_mod_init;
    I2S[i2s_num]->fifo_conf.rx_fifo_mod =
        (i2s_config->channel_format < I2S_CHANNEL_FMT_ONLY_RIGHT) ? 0 : 1;

    I2S_MEMW();

    I2S[i2s_num]->fifo_conf.dscr_en = 1;
    I2S_MEMW();

    I2S[i2s_num]->conf.tx_start = 0;
    I2S[i2s_num]->conf.rx_start = 0;
    I2S[i2s_num]->conf.msb_right = 1;
    I2S[i2s_num]->conf.right_first = 1;

    if (i2s_config->mode & I2S_MODE_TX)
    {
        I2S[i2s_num]->conf.tx_slave_mod = 0;

        if (i2s_config->mode & I2S_MODE_SLAVE)
        {
            I2S[i2s_num]->conf.tx_slave_mod = 1;
        }
    }

    if (i2s_config->mode & I2S_MODE_RX)
    {
        I2S[i2s_num]->conf.rx_slave_mod = 0;

        if (i2s_config->mode & I2S_MODE_SLAVE)
        {
            I2S[i2s_num]->conf.rx_slave_mod = 1;
        }
    }

    if (i2s_config->communication_format & I2S_COMM_FORMAT_I2S)
    {
        I2S[i2s_num]->conf.tx_msb_shift = 1;
        I2S[i2s_num]->conf.rx_msb_shift = 1;

        if (i2s_config->communication_format & I2S_COMM_FORMAT_I2S_LSB)
        {
            if (i2s_config->mode & I2S_MODE_TX)
            {
                I2S[i2s_num]->conf.tx_msb_shift = 0;
            }

            if (i2s_config->mode & I2S_MODE_RX)
            {
                I2S[i2s_num]->conf.rx_msb_shift = 0;
            }
        }
    }

    if ((p_i2s_obj[i2s_num]->mode & I2S_MODE_RX) &&
        (p_i2s_obj[i2s_num]->mode & I2S_MODE_TX))
    {
        if (p_i2s_obj[i2s_num]->mode & I2S_MODE_MASTER)
        {
            I2S[i2s_num]->conf.tx_slave_mod = 0;
            I2S[i2s_num]->conf.rx_slave_mod = 0;
        }
        else if (p_i2s_obj[i2s_num]->mode & I2S_MODE_SLAVE)
        {
            I2S[i2s_num]->conf.tx_slave_mod = 1;
            I2S[i2s_num]->conf.rx_slave_mod = 1;
        }
    }

    p_i2s_obj[i2s_num]->tx_desc_auto_clear = i2s_config->tx_desc_auto_clear;

    return ESP_OK;
}

/* ===========================================================================
 *  zero_dma_buffer
 * ======================================================================== */

esp_err_t i2s_zero_dma_buffer(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);

    /* Non-destructive, as in the original SDK: just zero the DMA buffers.
     * Do NOT stop the driver, reset queues or wake writers/readers.
     *
     * Concurrency: increment user counters atomically (also permitted in
     * STOPPED, matching the original API). These references prevent stop,
     * set_clk and uninstall from freeing/swapping the queues during memset.
     * Deliberately do not take the data mux: zeroing may overlap a copy/DMA
     * cycle, but must not block behind a writer waiting for DMA space. */
    I2S_ENTER_CRITICAL();
    if ((obj->drv_state != I2S_DRV_RUNNING && obj->drv_state != I2S_DRV_STOPPED) ||
        obj->install_failed)
    {
        I2S_EXIT_CRITICAL();
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_STATE;
    }

    bool tx_held = (obj->tx != NULL) && (obj->mode & I2S_MODE_TX);
    bool rx_held = (obj->rx != NULL) && (obj->mode & I2S_MODE_RX);
    if (tx_held)
        obj->tx_users++;
    if (rx_held)
        obj->rx_users++;

    i2s_dma_t *tx = tx_held ? obj->tx : NULL;
    i2s_dma_t *rx = rx_held ? obj->rx : NULL;
    int buf_count = obj->dma_buf_count;
    I2S_EXIT_CRITICAL();

    if (rx && rx->buf != NULL && rx->buf_size != 0)
    {
        for (int i = 0; i < buf_count; i++)
        {
            if (rx->buf[i])
                memset(rx->buf[i], 0, rx->buf_size);
        }
    }

    if (tx && tx->buf != NULL && tx->buf_size != 0)
    {
        for (int i = 0; i < buf_count; i++)
        {
            if (tx->buf[i])
                memset(tx->buf[i], 0, tx->buf_size);
        }
    }

    I2S_ENTER_CRITICAL();
    if (tx_held && obj->tx_users > 0)
        obj->tx_users--;
    if (rx_held && obj->rx_users > 0)
        obj->rx_users--;
    I2S_EXIT_CRITICAL();

    i2s_obj_release(obj);
    return ESP_OK;
}

/* ===========================================================================
 *  i2s_write / i2s_read
 * ======================================================================== */

static esp_err_t i2s_write_core_locked(i2s_obj_t *obj,
                                       const void *src,
                                       size_t size,
                                       size_t *bytes_written,
                                       TickType_t ticks_to_wait,
                                       TickType_t start_tick)
{
    const char *src_byte = (const char *)src;

    if (obj == NULL || obj->tx == NULL)
        return ESP_ERR_INVALID_ARG;

    while (size > 0)
    {
        if (obj->tx->curr_ptr == NULL || obj->tx->rw_pos >= obj->tx->buf_size)
        {
            void *buf = NULL;
            bool running;
            I2S_ENTER_CRITICAL();
            running = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed);
            if (running)
                obj->tx_waiters++;
            I2S_EXIT_CRITICAL();
            if (!running)
                break;

            BaseType_t ok = xQueueReceive(obj->tx->queue, &buf,
                                          i2s_ticks_remaining(start_tick, ticks_to_wait));
            I2S_ENTER_CRITICAL();
            if (obj->tx_waiters > 0)
                obj->tx_waiters--;
            I2S_EXIT_CRITICAL();
            if (ok != pdTRUE)
                break;

            if (buf == NULL)
            {
                if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
                    break;
                continue;
            }

            if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
            {
                /* Keep the dequeued buffer in the protected current slot. */
                obj->tx->curr_ptr = buf;
                obj->tx->rw_pos = 0;
                break;
            }
            obj->tx->curr_ptr = buf;
            obj->tx->rw_pos = 0;
            continue;
        }

        if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
            break;

        size_t bytes = (size_t)(obj->tx->buf_size - obj->tx->rw_pos);
        if (bytes > size)
            bytes = size;
        memcpy((char *)obj->tx->curr_ptr + obj->tx->rw_pos, src_byte, bytes);
        obj->tx->rw_pos += (int)bytes;
        src_byte += bytes;
        size -= bytes;
        *bytes_written += bytes;
    }

    if (*bytes_written == 0 &&
        (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed))
        return ESP_ERR_INVALID_STATE;
    return ESP_OK;
}

static esp_err_t i2s_write_core(i2s_obj_t *obj,
                                const void *src,
                                size_t size,
                                size_t *bytes_written,
                                TickType_t ticks_to_wait)
{
    if (obj == NULL || obj->tx == NULL)
        return ESP_ERR_INVALID_ARG;

    TickType_t start_tick = xTaskGetTickCount();
    if (xSemaphoreTake(obj->tx->mux, ticks_to_wait) != pdTRUE)
        return (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed)
                   ? ESP_ERR_TIMEOUT
                   : ESP_ERR_INVALID_STATE;

    esp_err_t ret = i2s_write_core_locked(obj, src, size, bytes_written,
                                           ticks_to_wait, start_tick);
    xSemaphoreGive(obj->tx->mux);
    return ret;
}

esp_err_t i2s_write(i2s_port_t i2s_num,
                    const void *src,
                    size_t size,
                    size_t *bytes_written,
                    TickType_t ticks_to_wait)
{
    I2S_CHECK(bytes_written, "bytes_written is NULL", ESP_ERR_INVALID_ARG);
    *bytes_written = 0;
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK((size < I2S_MAX_BUFFER_SIZE), "size is too large", ESP_ERR_INVALID_ARG);
    I2S_CHECK((src != NULL || size == 0), "src is NULL", ESP_ERR_INVALID_ARG);
    if (size == 0)
        return ESP_OK;

    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);
    /* mode is immutable after install, so checking it here avoids a
     * racy read of obj->tx (which set_clk may swap). The real tx
     * pointer is re-checked inside i2s_write_core under the mux. */
    if (!(obj->mode & I2S_MODE_TX))
    {
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }
    TickType_t start_tick = xTaskGetTickCount();
    esp_err_t begin_err = i2s_user_begin(obj, true);
    if (begin_err != ESP_OK)
    {
        i2s_obj_release(obj);
        return begin_err;
    }

    TickType_t remain = i2s_ticks_remaining(start_tick, ticks_to_wait);
    esp_err_t ret = i2s_write_core(obj, src, size, bytes_written, remain);
    if (ret == ESP_OK && *bytes_written == 0)
        ret = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed)
                  ? ESP_ERR_TIMEOUT
                  : ESP_ERR_INVALID_STATE;
    i2s_user_end(obj, true);
    i2s_obj_release(obj);
    return ret;
}

esp_err_t i2s_write_expand(i2s_port_t i2s_num,
                           const void *src,
                           size_t size,
                           size_t src_bits,
                           size_t aim_bits,
                           size_t *bytes_written,
                           TickType_t ticks_to_wait)
{
    I2S_CHECK(bytes_written, "bytes_written is NULL", ESP_ERR_INVALID_ARG);
    *bytes_written = 0;
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK((size < I2S_MAX_BUFFER_SIZE), "size is too large", ESP_ERR_INVALID_ARG);
    I2S_CHECK((src != NULL || size == 0), "src is NULL", ESP_ERR_INVALID_ARG);
    I2S_CHECK((src_bits == 8 || src_bits == 16 || src_bits == 24),
              "src_bits must be 8, 16 or 24", ESP_ERR_INVALID_ARG);
    I2S_CHECK((aim_bits == 16 || aim_bits == 32),
              "aim_bits must be 16 or 32 (24-bit DMA words are 32-bit aligned on ESP8266)",
              ESP_ERR_INVALID_ARG);
    I2S_CHECK((src_bits < aim_bits), "src_bits must be < aim_bits", ESP_ERR_INVALID_ARG);
    if (size == 0)
        return ESP_OK;

    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);
    if (!(obj->mode & I2S_MODE_TX))
    {
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }
    TickType_t start_tick = xTaskGetTickCount();
    esp_err_t begin_err = i2s_user_begin(obj, true);
    if (begin_err != ESP_OK)
    {
        i2s_obj_release(obj);
        return begin_err;
    }

    /* The user reference pins the selected queue across format reads and the
     * complete multi-chunk write. */
    if (obj->tx == NULL)
    {
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }
    int drv_bits = obj->bits_per_sample;

    if (!((drv_bits == I2S_BITS_PER_SAMPLE_16BIT && aim_bits == 16) ||
          (drv_bits == I2S_BITS_PER_SAMPLE_24BIT && aim_bits == 32)))
    {
        ESP_LOGE(I2S_TAG,
                 "i2s_write_expand: aim_bits=%u does not match driver bits=%d",
                 (unsigned)aim_bits, drv_bits);
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }

    size_t src_bytes = src_bits / 8;
    size_t aim_bytes = aim_bits / 8;
    if ((size % src_bytes) != 0)
    {
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }

    size_t n_samples = size / src_bytes;
    if (n_samples > SIZE_MAX / aim_bytes)
    {
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }

    size_t expanded_size = n_samples * aim_bytes;
    if (expanded_size >= I2S_MAX_BUFFER_SIZE)
    {
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }

    TickType_t mux_wait = i2s_ticks_remaining(start_tick, ticks_to_wait);
    if (xSemaphoreTake(obj->tx->mux, mux_wait) != pdTRUE)
    {
        bool running = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed);
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return running ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
    }
    if (obj->tx->curr_ptr != NULL && obj->tx->rw_pos < obj->tx->buf_size &&
        (obj->tx->rw_pos % (int)aim_bytes) != 0)
    {
        /* A prior raw byte write left an incomplete target frame. Do not
         * split an expanded sample across retry boundaries. */
        xSemaphoreGive(obj->tx->mux);
        i2s_user_end(obj, true);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_STATE;
    }

    /* Expand in small chunks on the stack instead of one huge heap
     * allocation (a 16 KB source expanded to 32-bit needs 32 KB
     * contiguous — more than the whole ESP8266 heap). Each chunk is
     * written with the remaining timeout budget. */
    uint8_t chunk[I2S_EXPAND_CHUNK_SAMPLES * 4];
    const uint8_t *src_byte = (const uint8_t *)src;
    int shift = (int)(aim_bits - src_bits);
    size_t written = 0;
    esp_err_t err = ESP_OK;

    size_t done_samples = 0;
    while (done_samples < n_samples)
    {
        size_t chunk_samples = n_samples - done_samples;
        if (chunk_samples > I2S_EXPAND_CHUNK_SAMPLES)
            chunk_samples = I2S_EXPAND_CHUNK_SAMPLES;

        uint8_t *dst_byte = chunk;
        for (size_t i = 0; i < chunk_samples; i++)
        {
            /* Left-justify the sample in aim_bits. Sign extension
             * before the left shift has no effect on the low
             * aim_bytes (the sign bits shift out), so it is omitted. */
            uint32_t sample = 0;
            for (size_t b = 0; b < src_bytes; b++)
                sample |= (uint32_t)src_byte[b] << (b * 8);

            uint32_t expanded_sample = sample << shift;
            for (size_t b = 0; b < aim_bytes; b++)
                dst_byte[b] = (uint8_t)((expanded_sample >> (b * 8)) & 0xFF);

            src_byte += src_bytes;
            dst_byte += aim_bytes;
        }

        size_t chunk_written = 0;
        err = i2s_write_core_locked(obj, chunk, chunk_samples * aim_bytes,
                                    &chunk_written, ticks_to_wait, start_tick);
        written += chunk_written;
        done_samples += chunk_written / aim_bytes;

        if (err != ESP_OK)
            break;
        if (chunk_written < chunk_samples * aim_bytes)
            break; /* timeout / stopped: partial write */
    }

    xSemaphoreGive(obj->tx->mux);
    *bytes_written = (written / aim_bytes) * src_bytes;
    /* A lower-level partial byte count is normally ESP_OK. If it contains
     * only a fraction of one target sample, however, the public source-byte
     * count is zero and the caller cannot account for it. Surface that case
     * as a failure instead of claiming success with no reported input. */
    if (*bytes_written == 0 && err == ESP_OK)
        err = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed)
                  ? ESP_ERR_TIMEOUT
                  : ESP_ERR_INVALID_STATE;

    i2s_user_end(obj, true);
    i2s_obj_release(obj);
    return (*bytes_written > 0) ? ESP_OK : err;
}

esp_err_t i2s_read(i2s_port_t i2s_num,
                   void *dest,
                   size_t size,
                   size_t *bytes_read,
                   TickType_t ticks_to_wait)
{
    I2S_CHECK(bytes_read, "bytes_read is NULL", ESP_ERR_INVALID_ARG);
    *bytes_read = 0;
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    I2S_CHECK((size < I2S_MAX_BUFFER_SIZE), "size is too large", ESP_ERR_INVALID_ARG);
    I2S_CHECK((dest != NULL || size == 0), "dest is NULL", ESP_ERR_INVALID_ARG);
    if (size == 0)
        return ESP_OK;

    i2s_obj_t *obj = i2s_obj_acquire(i2s_num);
    I2S_CHECK(obj, "i2s not installed or being uninstalled", ESP_ERR_INVALID_STATE);
    if (!(obj->mode & I2S_MODE_RX))
    {
        i2s_obj_release(obj);
        ESP_LOGE(I2S_TAG, "rx not enabled");
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t begin_err = i2s_user_begin(obj, false);
    if (begin_err != ESP_OK)
    {
        i2s_obj_release(obj);
        return begin_err;
    }
    if (obj->rx == NULL)
    {
        i2s_user_end(obj, false);
        i2s_obj_release(obj);
        return ESP_ERR_INVALID_ARG;
    }

    char *dst = (char *)dest;
    TickType_t start_tick = xTaskGetTickCount();
    if (xSemaphoreTake(obj->rx->mux, ticks_to_wait) != pdTRUE)
    {
        bool running = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed);
        i2s_user_end(obj, false);
        i2s_obj_release(obj);
        return running ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
    }

    while (size > 0)
    {
        if (obj->rx->curr_ptr == NULL || obj->rx->rw_pos >= obj->rx->buf_size)
        {
            void *buf = NULL;
            bool running;
            I2S_ENTER_CRITICAL();
            running = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed);
            if (running)
                obj->rx_waiters++;
            I2S_EXIT_CRITICAL();
            if (!running)
                break;

            BaseType_t ok = xQueueReceive(obj->rx->queue, &buf,
                                          i2s_ticks_remaining(start_tick, ticks_to_wait));
            I2S_ENTER_CRITICAL();
            if (obj->rx_waiters > 0)
                obj->rx_waiters--;
            I2S_EXIT_CRITICAL();
            if (ok != pdTRUE)
                break;
            if (buf == NULL)
            {
                if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
                    break;
                continue;
            }
            if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
            {
                /* Keep the received frame ahead of queued frames for rollback;
                 * do not send it to the back or race the DMA ISR for a slot. */
                obj->rx->curr_ptr = buf;
                obj->rx->rw_pos = 0;
                break;
            }
            obj->rx->curr_ptr = buf;
            obj->rx->rw_pos = 0;
            continue;
        }

        if (obj->drv_state != I2S_DRV_RUNNING || obj->install_failed)
            break;

        size_t bytes = (size_t)(obj->rx->buf_size - obj->rx->rw_pos);
        if (bytes > size)
            bytes = size;
        memcpy(dst, (char *)obj->rx->curr_ptr + obj->rx->rw_pos, bytes);
        dst += bytes;
        size -= bytes;
        obj->rx->rw_pos += (int)bytes;
        *bytes_read += bytes;
    }

    xSemaphoreGive(obj->rx->mux);
    esp_err_t ret = ESP_OK;
    if (*bytes_read == 0)
        ret = (obj->drv_state == I2S_DRV_RUNNING && !obj->install_failed)
                  ? ESP_ERR_TIMEOUT
                  : ESP_ERR_INVALID_STATE;
    i2s_user_end(obj, false);
    i2s_obj_release(obj);
    return ret;
}

/* ===========================================================================
 *  uninstall
 * ======================================================================== */

/* ===========================================================================
 *  Internal cleanup for failed installation
 * ======================================================================== */
static esp_err_t i2s_cleanup_on_install_fail(i2s_port_t i2s_num, i2s_obj_t *obj, void *user_queue)
{
    /* Serialize cleanup with state writers before closing the object to new
     * API references. If the lock remains busy, retain the object rather than
     * racing a transition or freeing resources under its owner. */
    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "install_cleanup: api_lock busy; retaining retryable object");
        I2S_ENTER_CRITICAL();
        obj->install_failed = true;
        obj->drv_state = I2S_DRV_STOPPED;
        I2S_EXIT_CRITICAL();
        return ESP_ERR_TIMEOUT;
    }
    I2S_ENTER_CRITICAL();
    obj->drv_state = I2S_DRV_UNINSTALLING;
    I2S_EXIT_CRITICAL();
    xSemaphoreGive(obj->api_lock);

    QueueHandle_t tq = obj->tx ? obj->tx->queue : NULL;
    QueueHandle_t rq = obj->rx ? obj->rx->queue : NULL;

    /* Defensive wake/drain in case an already-entered API reference exists. */
    if (obj->mode & I2S_MODE_TX)
    {
        i2s_wake_dir_waiters(obj, true, tq);
    }
    if (obj->mode & I2S_MODE_RX)
    {
        i2s_wake_dir_waiters(obj, false, rq);
    }

    if (i2s_wait_tx_rx_idle(obj) != ESP_OK)
    {
        /* Practically unreachable during install (no users can exist yet).
         * Leave the object alive in STOPPED state so the application can
         * recover via i2s_driver_uninstall(). */
        ESP_LOGE(I2S_TAG, "install_cleanup: user drain timeout, aborting cleanup");
        I2S_ENTER_CRITICAL();
        obj->install_failed = true;
        obj->drv_state = I2S_DRV_STOPPED;
        I2S_EXIT_CRITICAL();
        return ESP_ERR_TIMEOUT;
    }

    /* Wait for in-flight public API references to drain. The install call
     * itself holds no reference, so the counter must reach zero. */
    TickType_t start_tick = xTaskGetTickCount();
    for (;;)
    {
        int refs;

        I2S_ENTER_CRITICAL();
        refs = obj->life_refs;
        I2S_EXIT_CRITICAL();

        if (refs <= 0)
            break;

        if ((xTaskGetTickCount() - start_tick) >= pdMS_TO_TICKS(I2S_DRAIN_TIMEOUT_MS))
        {
            /* Practically unreachable during install. Leave the object alive
             * in STOPPED state instead of freeing it out from under an
             * in-flight caller. */
            ESP_LOGE(I2S_TAG, "install_cleanup: API reference drain timeout, aborting cleanup");
            I2S_ENTER_CRITICAL();
            obj->install_failed = true;
            obj->drv_state = I2S_DRV_STOPPED;
            I2S_EXIT_CRITICAL();
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(1);
    }

    /* Stop hardware while p_i2s_obj[i2s_num] is still published:
     * i2s_stop_internal() requires the object to be reachable. */
    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "install_cleanup: api_lock timeout; retaining retryable object");
        I2S_ENTER_CRITICAL();
        obj->install_failed = true;
        obj->drv_state = I2S_DRV_STOPPED;
        I2S_EXIT_CRITICAL();
        return ESP_ERR_TIMEOUT;
    }
    (void)i2s_stop_internal(i2s_num);
    xSemaphoreGive(obj->api_lock);

    dma_intr_register(NULL, NULL);

    /* Reset hardware to safe state */
    I2S[i2s_num]->conf.tx_reset = 1;
    I2S[i2s_num]->conf.tx_reset = 0;
    I2S[i2s_num]->conf.rx_reset = 1;
    I2S[i2s_num]->conf.rx_reset = 0;
    I2S_MEMW();
    SLC0.conf0.tx_rst = 1;
    SLC0.conf0.tx_rst = 0;
    SLC0.conf0.rx_rst = 1;
    SLC0.conf0.rx_rst = 0;
    I2S_MEMW();

    /* Free allocated resources */
    if (obj->tx != NULL) i2s_destroy_dma_queue(obj->tx);
    if (obj->rx != NULL) i2s_destroy_dma_queue(obj->rx);
    if (obj->i2s_queue != NULL)
    {
        vQueueDelete(obj->i2s_queue);
        obj->i2s_queue = NULL;
    }
    if (user_queue)
        *((QueueHandle_t *)user_queue) = NULL;

    SemaphoreHandle_t api_lock = obj->api_lock;

    /* Unpublish before freeing the object. */
    I2S_ENTER_CRITICAL();
    p_i2s_obj[i2s_num] = NULL;
    I2S_EXIT_CRITICAL();
    I2S_MEMW();

    heap_caps_free(obj);

    if (api_lock)
        vSemaphoreDelete(api_lock);
    return ESP_OK;
}

esp_err_t i2s_driver_uninstall(i2s_port_t i2s_num)
{
    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);

    i2s_obj_t *obj = i2s_obj_acquire_internal(i2s_num, true);
    if (obj == NULL)
    {
        ESP_LOGE(I2S_TAG, "uninstall: not installed or already uninstalling");
        return ESP_ERR_INVALID_STATE;
    }

    /* Take api_lock before publishing UNINSTALLING. This serializes with
     * start/stop/set_clk state writers; otherwise one already-running writer
     * could overwrite UNINSTALLING after uninstall has published it. The
     * acquire reference keeps obj alive while we wait for the lock. */
    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        i2s_obj_release(obj);
        ESP_LOGE(I2S_TAG, "uninstall: api_lock busy");
        return ESP_ERR_TIMEOUT;
    }

    i2s_drv_state_t prev_state;
    bool can_uninstall;
    I2S_ENTER_CRITICAL();
    prev_state = obj->drv_state;
    can_uninstall = (prev_state != I2S_DRV_UNINSTALLING) &&
                    (prev_state == I2S_DRV_RUNNING || prev_state == I2S_DRV_STOPPED ||
                     obj->install_failed);
    if (can_uninstall)
        obj->drv_state = I2S_DRV_UNINSTALLING;
    I2S_EXIT_CRITICAL();
    xSemaphoreGive(obj->api_lock);

    if (!can_uninstall)
    {
        i2s_obj_release(obj);
        ESP_LOGE(I2S_TAG, "uninstall: transition in progress");
        return ESP_ERR_INVALID_STATE;
    }

    QueueHandle_t tq = obj->tx ? obj->tx->queue : NULL;
    QueueHandle_t rq = obj->rx ? obj->rx->queue : NULL;

    if (obj->mode & I2S_MODE_TX)
    {
        i2s_wake_dir_waiters(obj, true, tq);
    }

    if (obj->mode & I2S_MODE_RX)
    {
        i2s_wake_dir_waiters(obj, false, rq);
    }

    esp_err_t drain_err = i2s_wait_tx_rx_idle(obj);
    if (drain_err != ESP_OK)
    {
        ESP_LOGE(I2S_TAG, "uninstall: drain timeout, aborting uninstall");
        if (obj->mode & I2S_MODE_TX)
            i2s_clean_sentinels_if_idle(obj, true, prev_state == I2S_DRV_RUNNING);
        if (obj->mode & I2S_MODE_RX)
            i2s_clean_sentinels_if_idle(obj, false, prev_state == I2S_DRV_RUNNING);
        xSemaphoreTake(obj->api_lock, portMAX_DELAY);
        I2S_ENTER_CRITICAL();
        obj->drv_state = prev_state;
        I2S_EXIT_CRITICAL();
        xSemaphoreGive(obj->api_lock);
        i2s_obj_release(obj);
        return drain_err;
    }

    /* Any public operation which was already in flight holds one reference. */
    TickType_t start_tick = xTaskGetTickCount();
    for (;;)
    {
        int refs;
        I2S_ENTER_CRITICAL();
        refs = obj->life_refs;
        I2S_EXIT_CRITICAL();

        if (refs <= 1)
            break;

        if ((xTaskGetTickCount() - start_tick) >= pdMS_TO_TICKS(I2S_DRAIN_TIMEOUT_MS))
        {
            ESP_LOGE(I2S_TAG, "uninstall: timeout waiting for API references to drain");
            if (obj->mode & I2S_MODE_TX)
                i2s_clean_sentinels_if_idle(obj, true, prev_state == I2S_DRV_RUNNING);
            if (obj->mode & I2S_MODE_RX)
                i2s_clean_sentinels_if_idle(obj, false, prev_state == I2S_DRV_RUNNING);
            xSemaphoreTake(obj->api_lock, portMAX_DELAY);
            I2S_ENTER_CRITICAL();
            obj->drv_state = prev_state;
            I2S_EXIT_CRITICAL();
            xSemaphoreGive(obj->api_lock);
            i2s_obj_release(obj);
            return ESP_ERR_TIMEOUT;
        }
       vTaskDelay(1);
    }

    xSemaphoreTake(obj->api_lock, portMAX_DELAY);
    (void)i2s_stop_internal(i2s_num);
    xSemaphoreGive(obj->api_lock);

    dma_intr_register(NULL, NULL);

    I2S[i2s_num]->conf.tx_reset = 1;
    I2S[i2s_num]->conf.tx_reset = 0;
    I2S[i2s_num]->conf.rx_reset = 1;
    I2S[i2s_num]->conf.rx_reset = 0;
    I2S_MEMW();

    SLC0.conf0.tx_rst = 1;
    SLC0.conf0.tx_rst = 0;
    SLC0.conf0.rx_rst = 1;
    SLC0.conf0.rx_rst = 0;
    I2S_MEMW();

    /* Free by pointer: a non-NULL queue is always owned by us, regardless
     * of the (immutable) mode bits. */
    if (obj->tx != NULL)
    {
        i2s_destroy_dma_queue(obj->tx);
        obj->tx = NULL;
    }
    if (obj->rx != NULL)
    {
        i2s_destroy_dma_queue(obj->rx);
        obj->rx = NULL;
    }

    /* Event queue: delete it here, exactly like the original SDK driver.
     * The caller-supplied handle (*i2s_queue) becomes invalid at this
     * point and must not be used or deleted again. */
    if (obj->i2s_queue != NULL)
    {
        vQueueDelete(obj->i2s_queue);
        obj->i2s_queue = NULL;
    }

    SemaphoreHandle_t api_lock = obj->api_lock;

    /* Remove publication while the uninstall call itself still owns a ref. */
    I2S_ENTER_CRITICAL();
    p_i2s_obj[i2s_num] = NULL;
    I2S_EXIT_CRITICAL();

    i2s_obj_release(obj);

    heap_caps_free(obj);

    if (api_lock)
        vSemaphoreDelete(api_lock);

    return ESP_OK;
}

/* ===========================================================================
 *  install
 * ======================================================================== */

esp_err_t i2s_driver_install(i2s_port_t i2s_num,
                             const i2s_config_t *i2s_config,
                             int queue_size,
                             void *i2s_queue)
{
    esp_err_t err;

    I2S_CHECK(I2S_PORT_VALID(i2s_num), "i2s_num error", ESP_ERR_INVALID_ARG);
    if (i2s_queue)
        *((QueueHandle_t *)i2s_queue) = NULL;
    I2S_CHECK((i2s_config != NULL), "I2S configuration must not NULL", ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->dma_buf_count >= 2 && i2s_config->dma_buf_count <= 128),
              "dma_buf_count must be 2..128",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->dma_buf_len >= 8 && i2s_config->dma_buf_len <= 1024),
              "dma_buf_len must be 8..1024",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->sample_rate > 0),
              "sample_rate must be > 0",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->mode & (I2S_MODE_TX | I2S_MODE_RX)),
              "mode must include TX and/or RX",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->channel_format <= I2S_CHANNEL_FMT_ONLY_LEFT),
              "channel_format invalid",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK((i2s_config->bits_per_sample == I2S_BITS_PER_SAMPLE_16BIT ||
               i2s_config->bits_per_sample == I2S_BITS_PER_SAMPLE_24BIT),
              "bits_per_sample must be 16 or 24",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK(((i2s_config->mode & I2S_MODE_MASTER) ||
               (i2s_config->mode & I2S_MODE_SLAVE)),
              "mode must include MASTER or SLAVE",
              ESP_ERR_INVALID_ARG);

    I2S_CHECK(!((i2s_config->mode & I2S_MODE_MASTER) &&
                (i2s_config->mode & I2S_MODE_SLAVE)),
              "mode must not include both MASTER and SLAVE",
              ESP_ERR_INVALID_ARG);

    /* One check instead of three contradictory ones: accept exactly the
     * bits this driver understands (I2S | MSB | LSB) and require I2S. */
    I2S_CHECK((i2s_config->communication_format & I2S_COMM_FORMAT_I2S) != 0 &&
              ((uint32_t)i2s_config->communication_format &
               ~(uint32_t)(I2S_COMM_FORMAT_I2S | I2S_COMM_FORMAT_I2S_MSB |
                           I2S_COMM_FORMAT_I2S_LSB)) == 0,
              "communication_format must include I2S and no unknown bits",
              ESP_ERR_INVALID_ARG);

    if (i2s_queue != NULL)
    {
        I2S_CHECK((queue_size > 0),
                  "queue_size must be > 0 when i2s_queue is provided",
                  ESP_ERR_INVALID_ARG);
    }

    I2S_ENTER_CRITICAL();
    bool already_installed = (p_i2s_obj[i2s_num] != NULL);
    I2S_EXIT_CRITICAL();
    if (already_installed)
    {
        /* Match the ESP8266 SDK's idempotent install contract. No new event
         * queue handle is created or published for an existing instance. */
        ESP_LOGW(I2S_TAG, "I2S driver already installed");
        return ESP_OK;
    }

    i2s_obj_t *obj = (i2s_obj_t *)heap_caps_zalloc(sizeof(i2s_obj_t), MALLOC_CAP_8BIT);
    I2S_CHECK(obj, "Malloc I2S driver error", ESP_ERR_NO_MEM);

    obj->i2s_num = i2s_num;
    obj->drv_state = I2S_DRV_INSTALLING;
    obj->dma = &SLC0;

    obj->api_lock = xSemaphoreCreateMutex();

    if (obj->api_lock == NULL)
    {
        ESP_LOGE(I2S_TAG, "Failed to create api_lock");

        /* Never touch p_i2s_obj[] here: the object has not been published
         * yet, and a concurrent install may already own that slot. */
        heap_caps_free(obj);

        return ESP_ERR_NO_MEM;
    }

    obj->queue_size = queue_size;
    obj->dma_buf_count = i2s_config->dma_buf_count;
    obj->dma_buf_len = i2s_config->dma_buf_len;
    obj->dma_buf_len_orig = i2s_config->dma_buf_len;
    obj->mode = i2s_config->mode;

    obj->bits_per_sample = 0;
    obj->bytes_per_sample = 0;

    obj->channel_num =
        (i2s_config->channel_format == I2S_CHANNEL_FMT_ONLY_RIGHT ||
         i2s_config->channel_format == I2S_CHANNEL_FMT_ONLY_LEFT)
            ? 1
            : 2;

    obj->channel_format = i2s_config->channel_format;

    /* Publish only after the object and synchronization primitives are fully initialized. */
    I2S_ENTER_CRITICAL();
    if (p_i2s_obj[i2s_num] != NULL)
    {
        I2S_EXIT_CRITICAL();
        if (obj->api_lock)
            vSemaphoreDelete(obj->api_lock);
        heap_caps_free(obj);
        return ESP_ERR_INVALID_STATE;
    }
    p_i2s_obj[i2s_num] = obj;
    I2S_EXIT_CRITICAL();

    dma_intr_register(i2s_intr_handler_default, obj);

    /* Enable the BBPLL audio-clock output only while Wi-Fi is NOT initialised.
     * The ROM I2C master that programs BBPLL is shared with the Wi-Fi PHY and
     * is not re-entrant, and the PHY may rewrite this register itself during
     * calibration. With Wi-Fi up the driver therefore never touches the
     * register (the stock SDK driver does not either). No read-before-write:
     * it would also use the shared I2C master and gains nothing here. */
    if (esp_wifi_get_state() == WIFI_STATE_DEINIT)
    {
        rom_i2c_writeReg_Mask(I2S_BBPLL_BLOCK,
                              I2S_BBPLL_HOST_ID,
                              I2S_BBPLL_AUDIO_CLOCK_OUT_REG,
                              I2S_BBPLL_AUDIO_CLOCK_OUT_BIT,
                              I2S_BBPLL_AUDIO_CLOCK_OUT_BIT,
                              1);
        I2S_MEMW();
    }

    i2s_stop_internal(i2s_num);

    err = i2s_param_config(i2s_num, i2s_config);
    if (err != ESP_OK)
    {
        esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
        ESP_LOGE(I2S_TAG, "I2S param configure error");
        return (cleanup_err == ESP_OK) ? err : cleanup_err;
    }

    if (i2s_queue)
    {
        obj->i2s_queue = xQueueCreate(queue_size, sizeof(i2s_event_t));

        if (obj->i2s_queue == NULL)
        {
            ESP_LOGE(I2S_TAG, "Failed to create i2s event queue");
            esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
            return (cleanup_err == ESP_OK) ? ESP_ERR_NO_MEM : cleanup_err;
        }

        ESP_LOGI(I2S_TAG,
                 "queue free spaces: %d",
                 (int)uxQueueSpacesAvailable(obj->i2s_queue));
    }
    else
    {
        obj->i2s_queue = NULL;
    }

    /* Keep the object in INSTALLING while the hardware and DMA queues are
     * configured. All mutating public APIs reject INSTALLING, so install cannot
     * race with start/stop/uninstall. Publish RUNNING only after final start. */
    obj->drv_state = I2S_DRV_INSTALLING;

    esp_err_t set_clk_err = i2s_set_clk_internal(obj,
                                                  i2s_config->sample_rate,
                                                  i2s_config->bits_per_sample,
                                                  (i2s_channel_t)obj->channel_num,
                                                  false,
                                                  true);

    if (set_clk_err != ESP_OK)
    {
        ESP_LOGE(I2S_TAG,
                 "I2S set_clk failed during install: 0x%x",
                 (int)set_clk_err);

        /* Event-queue teardown is owned by i2s_cleanup_on_install_fail()
         * (it also clears the caller's handle); doing it here as well was
         * duplicated logic that could delete the queue twice. */
        if (p_i2s_obj[i2s_num] != NULL)
        {
            esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
            if (cleanup_err != ESP_OK)
                return cleanup_err;
        }

        return set_clk_err;
    }

    /* Bring the engine up under api_lock so the final INSTALLING -> RUNNING
     * transition cannot interleave with another control operation. */
    if (xSemaphoreTake(obj->api_lock, pdMS_TO_TICKS(I2S_API_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        ESP_LOGE(I2S_TAG, "install: api_lock busy during final start");
        esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
        return (cleanup_err == ESP_OK) ? ESP_ERR_TIMEOUT : cleanup_err;
    }

    if (obj->drv_state != I2S_DRV_INSTALLING)
    {
        i2s_drv_state_t st = obj->drv_state;
        xSemaphoreGive(obj->api_lock);
        ESP_LOGE(I2S_TAG, "install: unexpected state %d after set_clk", (int)st);
        esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
        return (cleanup_err == ESP_OK) ? ESP_ERR_INVALID_STATE : cleanup_err;
    }

    esp_err_t start_err = i2s_start_internal(i2s_num);
    if (start_err == ESP_OK)
    {
        /* Publish the caller's queue handle before RUNNING becomes visible.
         * This keeps a concurrent uninstall from deleting the queue between
         * the state publication and the output-handle assignment. */
        if (i2s_queue)
            *((QueueHandle_t *)i2s_queue) = obj->i2s_queue;
        obj->drv_state = I2S_DRV_RUNNING;
    }
    else
    {
        obj->drv_state = I2S_DRV_STOPPED;
    }
    xSemaphoreGive(obj->api_lock);

    if (start_err != ESP_OK)
    {
        ESP_LOGE(I2S_TAG, "install: i2s_start_internal failed: 0x%x", (int)start_err);
        esp_err_t cleanup_err = i2s_cleanup_on_install_fail(i2s_num, obj, i2s_queue);
        return (cleanup_err == ESP_OK) ? start_err : cleanup_err;
    }

    return ESP_OK;
}

/* ===========================================================================
 *  State introspection
 * ======================================================================== */

i2s_drv_state_t i2s_get_driver_state(i2s_port_t i2s_num)
{
    i2s_drv_state_t state;

    if (!I2S_PORT_VALID(i2s_num))
        return I2S_DRV_UNINIT;

    if (p_i2s_obj[i2s_num] == NULL)
        return I2S_DRV_UNINIT;

    /* Read the state directly under the same critical section that
     * publishes it. i2s_obj_acquire() rejects UNINSTALLING and would
     * report UNINIT for an object that is still alive, which makes the
     * state unobservable exactly when it matters most. The pointer is
     * only dereferenced inside the critical section; a concurrent
     * uninstall cannot free it before we read. */
    I2S_ENTER_CRITICAL();
    state = (p_i2s_obj[i2s_num] != NULL) ? p_i2s_obj[i2s_num]->drv_state
                                         : I2S_DRV_UNINIT;
    I2S_EXIT_CRITICAL();

    return state;
}

