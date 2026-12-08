/*
 * SPDX-FileCopyrightText: 2016-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lwip_default_hooks.h"
#include "lwip/ip_addr.h"
#include "lwip/sys.h"

#ifdef LWIP_HOOK_TCP_ISN
#include "rom/md5_hash.h"
#include "esp_system.h"
#include <stdbool.h>
#include <string.h>

static u8_t input[52];
static u32_t base_time;
static bool s_isn_initialized = false;

void
lwip_init_tcp_isn(u32_t boot_time, const u8_t *secret_16_bytes)
{
  memset(input, 0, sizeof(input));
  MEMCPY(&input[36], secret_16_bytes, 16);
  base_time = boot_time * 250000;
  s_isn_initialized = true;
}

u32_t
lwip_hook_tcp_isn(const ip_addr_t *local_ip, u16_t local_port,
    const ip_addr_t *remote_ip, u16_t remote_port)
{
  u8_t output[16];
  u32_t isn;

  if (!s_isn_initialized) {
    u8_t secret[16];
    esp_fill_random(secret, sizeof(secret));
    lwip_init_tcp_isn(sys_now() / 1000, secret);
  }

#if LWIP_IPV4 && LWIP_IPV6
  if (IP_IS_V6(local_ip))
#endif
#if LWIP_IPV6
  {
    const ip6_addr_t *local_ip6, *remote_ip6;
    local_ip6  = ip_2_ip6(local_ip);
    remote_ip6 = ip_2_ip6(remote_ip);
    SMEMCPY(&input[0],  &local_ip6->addr,  16);
    SMEMCPY(&input[16], &remote_ip6->addr, 16);
  }
#endif
#if LWIP_IPV4 && LWIP_IPV6
  else
#endif
#if LWIP_IPV4
  {
    const ip4_addr_t *local_ip4, *remote_ip4;
    local_ip4  = ip_2_ip4(local_ip);
    remote_ip4 = ip_2_ip4(remote_ip);
    memset(&input[0], 0, 10);
    input[10] = 0xff;
    input[11] = 0xff;
    SMEMCPY(&input[12], &local_ip4->addr, 4);
    memset(&input[16], 0, 10);
    input[26] = 0xff;
    input[27] = 0xff;
    SMEMCPY(&input[28], &remote_ip4->addr, 4);
  }
#endif

  input[32] = (u8_t)(local_port >> 8);
  input[33] = (u8_t)(local_port & 0xff);
  input[34] = (u8_t)(remote_port >> 8);
  input[35] = (u8_t)(remote_port & 0xff);

  struct MD5Context ctx;
  MD5Init(&ctx);
  MD5Update(&ctx, input, sizeof(input));
  MD5Final(output, &ctx);

  MEMCPY(&isn, output, sizeof(isn));
  return isn + base_time + sys_now() * 250;
}
#endif /* LWIP_HOOK_TCP_ISN */
