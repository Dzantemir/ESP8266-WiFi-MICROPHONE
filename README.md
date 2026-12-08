<div align="center">

# 🎤 ESP8266 WiFi Microphone

### High-Fidelity Wireless Audio Streaming from ESP8266 to PC

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![ESP8266 RTOS SDK](https://img.shields.io/badge/ESP8266%20RTOS%20SDK-v3.4-blue.svg)](https://github.com/espressif/ESP8266_RTOS_SDK)
[![PowerBASIC](https://img.shields.io/badge/PowerBASIC-10-red.svg)](https://www.powerbasic.com/)
[![Firmware](https://img.shields.io/badge/Firmware-v2.2-brightgreen.svg)]()
[![Platform](https://img.shields.io/badge/Platform-ESP8266%20%7C%20Windows-lightgrey.svg)]()

**24-bit I2S capture • TPDF dithering • IMA ADPCM / PCM • UDP / TCP / Raw 802.11 TX • BWSOLA packet-loss concealment • Adaptive jitter buffer • Latency catch-up • Optional MxR-malloc heap • Real-time playback • WAV recording • Supervisor watchdog • WiFi boot retry**

> 📌 **Status:** firmware **v2.2**, protocol **EASSP v2.2** (INFO payload 58 bytes). No tagged releases yet — build from `main`.

</div>

<details>
<summary>📑 <b>Table of contents</b></summary>

- [✨ Features](#-features)
- [📸 Social Preview](#-social-preview)
- [🖥️ EASSP Server (Windows Receiver)](#️-eassp-server-windows-receiver)
- [🏗️ Architecture](#️-architecture)
  - [Firmware (ESP8266 RTOS SDK v3.4)](#firmware-esp8266-rtos-sdk-v34)
  - [Firmware module layout](#firmware-module-layout-r3-a-refactor)
  - [Server module layout](#server-module-layout-modularized)
- [🔧 Hardware](#-hardware)
  - [Bill of materials](#bill-of-materials)
  - [Alternative I2S MEMS microphones](#alternative-i2s-mems-microphones)
  - [Wiring diagram](#wiring-diagram)
- [🚀 Quick Start](#-quick-start)
  - [1. Build & flash firmware](#1-build--flash-firmware)
  - [2. Configure WiFi & transport](#2-configure-wifi--transport)
  - [3. Start the receiver](#3-start-the-receiver)
  - [4. Virtual microphone (Discord / Zoom / OBS)](#4-virtual-microphone-optional--use-in-discordzoomobs)
  - [5. Record](#5-record-optional)
- [Security and Privacy](#security-and-privacy)
- [Troubleshooting](#troubleshooting)
- [⌨️ AT Command Reference](#️-at-command-reference)
- [🎛️ AGC Presets](#️-agc-presets)
- [🎵 Audio Quality](#-audio-quality)
- [📡 Protocol](#-protocol)
- [🏗️ Transport Architecture](#️-transport-architecture)
- [🛡️ Reliability & Auto-Recovery](#️-reliability--auto-recovery-1)
- [💾 MxR-malloc (Optional Heap Allocator)](#-mxr-malloc-optional-heap-allocator)
- [📁 Project Structure](#-project-structure)
- [⚙️ menuconfig Options](#️-menuconfig-options)
- [🙏 Acknowledgments](#-acknowledgments)
- [📄 License](#-license)

</details>

---

## ✨ Features

<table>
<tr>
<td width="50%" valign="top">

### 🎙️ Professional Audio Pipeline
- **24-bit I2S capture** with INMP441 MEMS microphone
- **TPDF dithering** (Wannamaker/Vanderkooy/Lipshitz) for 24→16-bit reduction
- **Software AGC** with 9 presets (Studio→Surveillance), per-preset attack/release/target/noise gate, and a **min-gain floor** so Limiter/Surveillance can truly *attenuate* (not just boost)
- **Fixed digital gain** 0–64× (0 = bypass, 8× = +18 dB … 64× = +36 dB), used when AGC is off
- **IRAM-placed** ADPCM encoder and TPDF dither hot paths
- **DMA alignment** — sample counts are aligned to reduce word-boundary artifacts
- **I2S RX timing delays** (`AT+TIMING`) for skew compensation on long wires
- **Automatic frame duration** — prefers 60/50/40/30/25/20/15/10/5 ms, subject
  to packet-size and DMA constraints and `STREAMER_MAX_FRAME_MS` (20 ms by
  default); retries a shorter frame if memory is tight
- **Memory-aware buffers** — byte-accessed audio buffers use DRAM; qualifying
  32-bit-only buffers may use IRAM. DMA buffers remain in DMA-capable DRAM

</td>
<td width="50%" valign="top">

### 📡 Triple Transport Modes
- **UDP Mode**: WiFi via an access point; packets may be lost or reordered
- **TCP Mode**: ESP = listener, server connects. Length-prefix framing
  (`[u16 len BE][16-byte header][payload]`, header + payload ≤ 1400 B),
  blocking `send()` with `SO_SNDTIMEO` — backpressure flows through the task
  queues. Persistent listening socket across stop→start cycles (no EADDRINUSE).
  Configurable via menuconfig: TCP_NODELAY, keepalive (idle/interval/count),
  optional SO_LINGER=0 (RST close), a frame-send deadline check and an
  EAGAIN retry cap
- **Raw 802.11 TX Mode**: Broadcast directly to Monitor Mode receiver
  - No router needed; configures an 11 Mbps TX rate (802.11b)
  - Sequence-numbered frames with auto-increment
  - WiFi channel 1–14 (`AT+WCH`); use only channels legal in your region
  - Requires a separate monitor-mode receiver; the included Windows server
    supports **UDP and TCP only**

Select via `AT+XPORT=0|1|2`, then use `AT+RST` to apply **any** transport
change, including UDP↔TCP.

</td>
</tr>
<tr>
<td width="50%" valign="top">

### 🎵 Dual Codec Support
- **IMA ADPCM** (DVI4-style): 4 bits/sample, **64 kbps** at 16 kHz mono
  before block, packet and network headers
  - High nibble first, with a 4-byte predictor/index header per channel
  - Predictor is little-endian and stereo uses two channel blocks: this is a
    project-specific wire format, **not strict RFC 3551/RTP**
- **Raw PCM**: 16-bit or 24-bit signed, little-endian, stereo interleaved
  - 24-bit packing preserves the post-processing sample; gain or AGC may have
    already changed the microphone input

</td>
<td width="50%" valign="top">

### 🔄 On-the-Fly Format Switching
- Change sample rate, channels, bit depth, codec, gain/AGC **without rebooting**
- `AT+HOTRESTART` restarts the stream pipeline — only while a stream is active,
  otherwise the new settings apply on the next start
- Changing the transport is separate: `AT+XPORT` needs `AT+RST`, even for
  UDP↔TCP
- Receiver **auto-detects** format change from packet header
- Reopens WaveOut with the new format; a restart can interrupt playback
- Resets ADPCM decoder state on codec change

</td>
</tr>
<tr>
<td width="50%" valign="top">

### 🧠 Receiver DSP (EASSP Server)
- **BWSOLA PLC** (Bilateral Waveform Similarity Overlap-Add, per Yeh et al. 2013) —
  pitch-synchronous packet-loss concealment with 4 cases (both-voiced /
  prev-voiced / next-voiced / both-unvoiced). Master switch, simple
  frame-repeat fallback available
- **Adaptive jitter buffer** — 256 KB ring per device, grow-only
  (120 ms initial → 80 ms refill → 200 ms ceiling), drops oldest on
  overflow instead of triggering re-prebuffer chaos
- **Startup click suppression** — skips approximately the first second of
  audio, then applies a 1 s raised-cosine fade on 16-bit playback
- **Clock drift compensation** — WaveOut opens at a rate estimated from the
  ESP I2S divider (e.g. 43860 Hz for nominal 44100); verify on hardware
- **Latency catch-up** — after a WiFi stall the network can deliver a burst of
  queued packets; when the ring holds more than 500 ms (and ≥ 2× the adaptive
  ceiling) the oldest whole frames are dropped to reduce latency; the cut
  may itself be audible
- **HOTRESTART detection** — uses sequence numbers and timestamps, including
  an additional early-restart heuristic; it is not a delivery guarantee

</td>
<td width="50%" valign="top">

### 🛡️ Reliability & Auto-Recovery
- **Supervisor task** (software watchdog, if enabled): monitors heap, pipeline
  liveness (I2S/TX counters, task handle, consecutive drops), and stack
  high-water marks; it requests a restart when its checks detect a failure
- **WiFi boot retry + sleep** (if enabled): tries the AP N times, then sleeps
  → reboot → retry. Soft sleep (`vTaskDelay` + restart) is the Kconfig default;
  deep sleep is optional
- **WiFi reconnect backoff**: exponential 1–15 s between retries at runtime
- **Static-IP fallback**: if DHCP stays silent for 8 s and the cached lease came
  from the same AP, the last IP is applied so streaming can continue
- **Beacon-loss timeout** (10 s) and configurable **modem power-save mode**
  (`NONE` / `MIN_MODEM` / `MAX_MODEM`)
- **Service-port watchdog**: the stream stops itself when the server's DISCOVER
  heartbeat disappears for 15 s; DISCOVER from other hosts is ignored
- **TCP leak fixes**: `init_listen()` no longer kills valid pre-connected
  clients; optional SO_LINGER=0 requests an RST close. The frame deadline is
  checked between blocking sends, not during one
- **Sleep/wake recovery**: receiver handles PC sleep/wake (WM_POWERBROADCAST),
  re-sends CONFIGURE and attempts TCP reconnect and WaveOut reopen
- **WM_DEVICECHANGE debounce**: 2 s timer absorbs HDMI/USB audio re-init bursts

</td>
</tr>
<tr>
<td width="50%" valign="top">

### 🎛️ Full AT Command Interface
- Configure stream, WiFi and transport over UART (115200 baud)
- Configuration changes are saved to NVS on success (no separate save);
  `AT+LOG` is a temporary runtime setting, not a saved configuration option
- **Query form** for configurable parameters: `AT+CMD?` → `+CMD:value`
- **Quoted WiFi form** for SSIDs with commas:
  `AT+WIFI="My,Home,Network","secret123"`
- `AT+GMR` — firmware/version info
- `AT+LOG=0|1` — mute/restore ESP_LOG output (frees UART bandwidth)
- `AT+BATT?` — battery voltage & charge (when battery monitoring enabled)
- `AT+HOTRESTART` requests a pipeline restart for audio changes while streaming
- `AT+HELP` — command summary from the device (the handler also supports `AT+LOG`)
- Whitespace-tolerant parser: `AT+ RATE=16000`, `AT+RATE ?`, `AT+RATE= 16000`

</td>
<td width="50%" valign="top">

### 💾 Optional MxR-malloc Heap
- **Not included in this repository.** The firmware builds and runs with the
  stock ESP8266 RTOS SDK heap by default; MxR hooks are weak symbols, so the
  same sources work with or without the allocator
- To use it, clone [Dzantemir/MXR-MALLOC](https://github.com/Dzantemir/MXR-MALLOC)
  into `firmware/components/mxr_malloc/` and configure it under the
  *MxR-Malloc* menu in `idf.py menuconfig`
- When linked, MxR-malloc **replaces the SDK default heap**: 8-byte
  **out-of-band** descriptors (no in-band headers), **best-fit** allocation
  with early-exit heuristic
- **Size-class regions**: 7 DRAM + 7 IRAM-fallback regions by default (up to
  32 + 32); configurable cross-region fallback trades isolation for capacity
- **Anti-fragmentation**: anti-sliver expansion, per-arena cross-region guards
  and an optional fallback from DRAM to eligible IRAM
- **IRAM support** with a hard-bound EXEC zone reserve (exec allocations isolated)
- Ordinary `malloc`/`calloc`/`realloc`/`zalloc` stay in byte-addressable DRAM
  by default (`MXR_DEFAULT_DRAM_ONLY=y`)
- Three integration modes: Wrap (`--wrap=heap_caps_*`), Compat, Port
- Rich diagnostics: `mxr_get_status()` / `mxr_dump()` expose fragmentation %,
  gap count, cross-region stats, allocation failure reasons
- In Wrap mode, enabled linker wrappers redirect heap API calls; actual
  interception depends on the configured flags and the final linked ELF
- Full documentation: [Dzantemir/MXR-MALLOC](https://github.com/Dzantemir/MXR-MALLOC)

</td>
</tr>
<tr>
<td width="100%" valign="top" colspan="2">

### 💻 Windows Receiver (EASSP Server)
- **Multi-device**: stream from up to 16 ESP8266s simultaneously
- **Multi-port discovery**: up to 8 simultaneous UDP discovery ports
  (default 3950, add more via the *Discovery Ports* dialog)
- **Auto-discovery**: UDP broadcast, devices appear automatically
- **Manual device list**: save up to 64 IP:port entries in INI, auto-discovered on startup
- **Device names**: shows `hostname (MAC)` in ListView — identify devices at a glance
- **Per-device output**: right-click → *Output Device* submenu → route each
  microphone to a different WaveOut device (speakers, VB-Cable, …) for
  independent use in Discord, Zoom, OBS simultaneously
- **Virtual microphone**: select VB-Cable as output → audio appears as a
  virtual mic in any application
- **Context menu**: Start/Stop, Select All / Clear All, per-device output, Stop All
- **System menu**: *Add Device…*, *Discovery Ports…*, *About…*
- **Transport auto-detect**: reads `transport_mode` from INFO, opens UDP
  socket or TCP connection automatically; per-device auto-restart on switch
- **13-column ListView**: Name(MAC), IP:Port, Status, Rate, Bits, Ch, Codec,
  RSSI, Heap, FW, Pkts, Lost, Duration — all column widths persisted to INI
- **WAV recording**: 1 GB auto-split and selected-device filter; if no row
  is selected, data from multiple streams can be interleaved, not mixed
- **24-bit playback**: available when BWSOLA is disabled and WaveOut accepts it;
  BWSOLA is enabled in the checked-in server and forces 16-bit playback
- **Real-time stats**: RSSI, heap, packet loss, duration, 64-bit byte counter
- **Latency catch-up** after WiFi stalls / packet bursts (drops the oldest whole frames)
- **Single-instance**: second launch brings the running instance to the front
- **Async logging**: worker threads PostMessage to the GUI thread — no
  deadlocks during shutdown
- **Common Controls v6** themed UI, resizable window, incremental refresh (no flicker)

</td>
</tr>
</table>

---

## 📸 Social Preview

![ESP8266 WiFi Microphone](social_preview.jpg)

## 🖥️ EASSP Server (Windows Receiver)

![EASSP Server Screenshot](server.jpg)

---

## 🏗️ Architecture

### Firmware (ESP8266 RTOS SDK v3.4)

```
                    ESP8266 Firmware
 ┌─────────────────────────────────────────────────────────┐
 │                                                         │
 │  INMP441 ──I2S──> Gain/AGC ──> ADPCM or PCM ──> WiFi  │
 │   capture         per frame     encode/pack      TX     │
 │                  ADPCM: 24→16 TPDF when applicable     │
 │                                                         │
 │  ┌──────────┐  ┌───────────┐  ┌──────────┐             │
 │  │ I2S Task │->│ Enc Task  │->│ TX Task  │             │
 │  │ prio: 5  │  │ prio: 3   │  │ prio: 2  │             │
 │  └────┬─────┘  └─────┬─────┘  └────┬─────┘             │
 │       │              │              │                   │
 │  Gain/AGC       ADPCM nibbles   transport_send()       │
 │  TPDF dither    or PCM copy     (vtable dispatch)      │
 │  I2S timing                     ┌─────┬─────┬───────┐  │
 │                                 │ UDP │ TCP │ RawTX │  │
 │                                 └─────┴─────┴───────┘  │
 │                                                         │
 │  ┌──────────────────────────────────────────────────┐  │
 │  │ Optional MxR-malloc (not in this repo; stock SDK │  │
 │  │ heap by default) — best-fit · anti-fragment      │  │
 │  └──────────────────────────────────────────────────┘  │
 │  ┌──────────────────────────────────────────────────┐  │
 │  │ Supervisor Task (optional; prio: 1 by default)  │  │
 │  │   • Heap < 15KB? → esp_restart()               │  │
 │  │   • Pipeline stalled 15s? → esp_restart()      │  │
 │  │   • Stack < 256B? → esp_restart()              │  │
 │  └──────────────────────────────────────────────────┘  │
 │  ┌──────────────────────────────────────────────────┐  │
 │  │ WiFi Boot Retry + Reconnect Backoff             │  │
 │  │   • Boot: try AP ×3 → sleep 2 min → reboot      │  │
 │  │   • Runtime: backoff 1–15s between retries      │  │
 │  │   • Static-IP fallback · beacon-loss timeout    │  │
 │  └──────────────────────────────────────────────────┘  │
 └─────────────────────────────────────────────────────────┘
                          │
            ┌─────────────┼─────────────┐
            ▼             ▼             ▼
         UDP socket   TCP listener   Raw 802.11 broadcast
            │             │             └─> separate monitor-mode receiver
            └──────┬──────┘                (not the bundled Windows server)
                   ▼
            Windows Receiver
 ┌─────────────────────────────────────────────────────────┐
 │                                                         │
 │  Transport RECV ──> Header Parse ──> ADPCM Decode ──>  │
 │  (UDP/TCP)           or PCM copy    WaveOut Playback   │
 │                                 │                       │
 │                       ┌─────────┴──────────┐            │
 │                       │  Adaptive Jitter    │            │
 │                       │  Ring (256 KB)      │            │
 │                       └─────────┬──────────┘            │
 │                                 │                       │
 │  + BWSOLA PLC (packet-loss concealment)                │
 │  + Burst-submit prebuffer to reduce startup underruns  │
 │  + Startup skip + 16-bit raised-cosine fade-in         │
 │  + Overflow vs underrun handling                       │
 │  + Clock drift fix (EspActualRate → 43860 Hz)          │
 │  + WAV Recording (1 GB auto-split, per-device filter)  │
 │  + ListView with live device stats (13 columns)        │
 │  + Multi-device simultaneous streaming                │
 │  + TCP reconnect on disconnect                        │
 │  + Sleep/wake recovery (CONFIGURE + TCP + WaveOut)     │
 │  + WM_DEVICECHANGE debounce (HDMI/USB re-init)        │
 │                                                         │
 └─────────────────────────────────────────────────────────┘
```

### Firmware Module Layout (R3-A refactor)

The firmware was refactored from a monolithic `main.c` into focused modules.
`board_config.h` is now a thin aggregator over six sub-headers (`board_audio`,
`board_wifi`, `board_network`, `board_tasks`, `board_battery`, `board_protocol`)
with compile-time cross-validation `#error` checks.

```
firmware/main/
├── main.c              app_main, WiFi boot retry, supervisor launch
├── pipeline.c          start/stop_streaming, 3 pipeline tasks, memory pools
├── supervisor.c        software watchdog (heap/stall/stack)
├── stream_control.c    streaming_* API + FreeRTOS EventGroup
├── wifi_sta.c          WiFi STA + Raw TX + reconnect backoff
├── svc_port.c          EASSP service port (DISCOVER/CONFIGURE/INFO)
├── at_cmd.c            AT command parser + dispatch table
├── at_handlers.c       AT command handlers (+HELP/+STATUS text)
├── config_mgr.c        NVS config + AGC_PRESETS[] table
├── i2s_capture.c       I2S capture + frame_ms computation
├── agc.c               AGC (Q16.16 gain loop, extracted from i2s_capture)
├── adpcm_encoder.c     IMA ADPCM encoder (IRAM hot path)
├── tpdf_dither.c       TPDF dithering
├── udp_stream.c        UDP transport (independent)
├── tcp_stream.c        TCP listener + framing + backpressure
├── rawtx_stream.c      Raw 802.11 TX transport (independent)
├── stream_mode.c       transport vtable (ops tables)
├── socket_util.c       shared setsockopt helpers
├── battery.c           optional TOUT ADC battery monitoring
└── tx_stall.c          LMAC data-TX wedge detector (not in CMakeLists SRCS)
```

### Server Module Layout (modularized)

The Windows receiver was split from a single `eassp_server.bas` into a main
file plus 18 focused `.inc` modules:

```
server/
├── eassp_server.bas     PBMAIN, single-instance mutex, resources, dialog
├── config.inc           constants (protocol, UI IDs, jitter, BWSOLA)
├── types.inc            DeviceInfo, LV_COL/ITM, DiscPort, DeviceUiCache
├── globals.inc          global state, device array, critical sections
├── util.inc             FormatIP, AddLog (async), IMA ADPCM tables
├── discovery.inc        multi-port UDP discovery (up to 8 ports)
├── net_cmd.inc          SendDiscover/Configure/Stop/StopForced
├── ini.inc              INI persistence (devices, ports, window, columns)
├── audio_codec.inc      ADPCM decode, EspActualRate, ring, BWSOLA PLC
├── dump.inc             WAV recording (1 GB auto-split, per-device filter)
├── stream.inc           stream lifecycle (start/stop/stop-all)
├── heartbeat.inc        HeartbeatThread + stall detection
├── device.inc           UpdateDevice (parse INFO, transport auto-restart)
├── audio_thread.inc     per-device AudioThread (playback, PLC, reconnect)
├── ui_listview.inc      ListView init, 13 columns, output routing
├── ui_layout.inc        atomic DeferWindowPos resize
├── ui_refresh.inc       incremental UI refresh (point-update cache)
├── ui_dialogs.inc       Add Device / Discovery Ports / Port Input dialogs
├── ui_main.inc          MainDlgProc (timer, menu, power, devicechange)
├── eassp_server.manifest Common Controls v6, Win7–11 supportedOS
└── eassp_server.ico     application icon
```

---

## 🔧 Hardware

### Bill of Materials

| Component | Purpose | Price |
|-----------|---------|-------|
| ESP8266 / ESP8285 (ESP-12F, ESP-12S, NodeMCU, Wemos D1, ESP-07S) | Microcontroller + WiFi | ~$2–4 |
| INMP441 I2S MEMS microphone module | 24-bit audio capture | ~$1–2 |
| USB-to-UART adapter (CP2102 / CH340) | Flashing + AT commands | ~$1–2 |

> **ESP8285** integrates the flash with an ESP8266-compatible core. Check that
> your particular module exposes GPIO12/13/14 and that its flash size and
> partition layout fit the build; pin availability varies between modules.

> **Battery monitoring is optional and disabled by default.** Bare ESP8266 TOUT
> is a 0–1 V ADC input; some development boards add their own divider to A0.
> Design and verify the divider for the **maximum charged battery voltage**,
> component tolerances and your board's actual circuit, then calibrate
> `STREAMER_BATT_DIVIDER_RATIO` with a multimeter. Do not assume the example
> divider in `docs/wiring.md` is safe or calibrated: 100 kΩ/33 kΩ produces
> approximately 1.04 V at 4.2 V, and the default coefficient is not the ideal
> divider ratio. The software cutoff is not a substitute for a protected cell,
> suitable charger and battery-protection circuit. Deep-sleep wake needs
> GPIO16 connected to RST.

### Alternative I2S MEMS Microphones

The project targets the INMP441; the others are candidates, not tested
replacements. Verify supply voltage, pinout, channel selection, timing and
sample-rate range for the exact microphone and breakout board.

| Microphone | Datasheet output | Notes |
|------------|------------------|-------|
| **INMP441** | 24-bit Philips I2S | Project's reference microphone [1](https://www.mouser.com/datasheet/2/400/INMP441-1112508.pdf) |
| **ICS-43434** | 24-bit I2S | Candidate; check its operating modes and timing [2](https://www.invensense.tdk.com/en-us/products/microphone/ics-43434) |
| **ICS-43432** | 24-bit Philips I2S | Candidate; verify timing and board connections [3](https://www.mouser.com/datasheet/2/400/ICS-43432_DS-1113358.pdf) |
| **SPH0645LM4H-B** | 24-bit Philips I2S, 18-bit precision | Not left-justified mode; check clock range and 64-BCLK frame [4](https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/908/SPH0645LM4H-B.pdf) |
| **MSM261S4030H0R** | 24-bit I2S in a 32-bit slot | Check `CHIPEN`, VDD and clock requirements [5](https://files.waveshare.com/upload/0/01/MSM261S4030H0R.pdf) |

**PDM is not I2S PCM:** SPH0641LU4H-1 has a single-bit PDM output [6](https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/930/SPH0641LU4H-1.PDF).
It cannot be used directly with this PCM I2S capture path merely by changing
`AT+FMT` or `AT+BITS`.

> **Clock compatibility needs hardware verification:** the INMP441 datasheet
> specifies 64 BCLK cycles per WS frame. The custom driver's divider calculation
> assumes 32 cycles for 16-bit and 48 for 24-bit (`i2s_set_rate()` in
> `firmware/components/i2s_custom/i2s.c`). The actual pin timing and microphone
> behavior have not been verified here; measure BCLK/WS and test the chosen
> setup instead of assuming datasheet compatibility. A compatible word format
> alone is not enough.
>
> The firmware offers `AT+FMT=0` (Philips) and `AT+FMT=1` (zero-shift/LSB),
> and 16/24-bit capture settings. For 24-bit capture, TPDF dither is used for
> the 16-bit ADPCM input; 24-bit PCM is packed without that reduction. Gain/AGC
> can affect both paths.

### Wiring Diagram

```
 ┌──────────────┐              ┌──────────────┐
 │   INMP441    │              │    ESP8266   │
 │              │              │              │
 │  VDD ────────┼──────────────┼─ 3.3V        │
 │  GND ────────┼──────────────┼─ GND         │
 │  SCK ────────┼──────────────┼─ GPIO13      │
 │  WS  ────────┼──────────────┼─ GPIO14      │
 │  SD  ────────┼──────────────┼─ GPIO12      │
 │  L/R ────────┼──────────────┼─ GND (left)  │
 │              │              │              │
 └──────────────┘              └──────────────┘
```

> **ESP8266 boot pins:** for normal flash boot GPIO0 and GPIO2 must be high and
> GPIO15 low; GPIO12 is not an ESP8266 boot-mode strapping pin. A weak pulldown
> on the mic's SD line can be used to avoid a floating input, but is not needed
> to select the boot mode. The older `docs/wiring.md` describes GPIO12 as a
> boot/flash-voltage strap; that statement applies to some ESP32 variants, not
> ESP8266. See [Espressif's boot-mode guide](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html).

> 💡 **Tip**: place a 0.1 µF ceramic capacitor between INMP441 VDD and GND, as
> close to the microphone as possible.

> 🎧 **Studio-quality mods** (see `docs/wiring.md`): ferrite bead on VDD,
> 33–100 Ω series resistors on I2S lines, and a direct GND connection may help
> reduce interference; verify any improvement on your own hardware.

---

## 🚀 Quick Start

### 1. Build & Flash Firmware

We recommend using [ESP8266-IDF](https://github.com/Dzantemir/ESP8266-IDF) — a
VS Code extension that provides a complete development environment for the
ESP8266 RTOS SDK (toolchain, SDK, build system, flash/monitor) integrated
into VS Code.

```bash
# Clone this project
git clone https://github.com/Dzantemir/ESP8266-WiFi-MICROPHONE.git

# Open the firmware folder in VS Code with ESP8266-IDF installed
code ESP8266-WiFi-MICROPHONE/firmware

# In VS Code:
# 1. Press F7 (Build)   — or Command Palette → "ESP8266-IDF: Build"
# 2. Press F8 (Flash)   — or Command Palette → "ESP8266-IDF: Flash"
# 3. Press F9 (Monitor) — or Command Palette → "ESP8266-IDF: Monitor"
```

> **I2S driver**: the patched driver ships as the `i2s_custom` component
> (`firmware/components/i2s_custom/`). The project's top-level `CMakeLists.txt`
> removes the SDK's `i2s.c` from the `esp8266` component automatically, so
> **no manual SDK patch is needed**. If CMake cannot inspect the SDK component
> sources it emits a warning; inspect the build to avoid linking two drivers.

<details>
<summary>📖 Manual build (without the VS Code extension)</summary>

```bash
# First set up ESP8266 RTOS SDK v3.4, its Python dependencies, IDF_PATH,
# and the xtensa-lx106-elf toolchain as described in the SDK's setup guide.
# Run the following from the directory containing the cloned project:
cd ESP8266-WiFi-MICROPHONE/firmware
idf.py menuconfig          # review sdkconfig before building
idf.py build
idf.py -p YOUR_SERIAL_PORT flash monitor
```

</details>

> **MxR-malloc (optional)**: the custom heap allocator is **not** part of this
> repository. The firmware builds and runs with the stock SDK heap. To use
> MxR-malloc, place [Dzantemir/MXR-MALLOC](https://github.com/Dzantemir/MXR-MALLOC)
> in `firmware/components/mxr_malloc/` and configure it under the *MxR-Malloc*
> menu in `idf.py menuconfig` (Kconfig defaults: seven DRAM size classes, Wrap
> integration, DRAM-first IRAM fallback). Actual integration depends on the
> active `sdkconfig` and the linked SDK; check the build and linker map for
> your configuration.

> ⚠️ **`firmware/sdkconfig`**: the repository contains a `sdkconfig` from a
> development build (48 kHz / PCM / AGC off / supervisor off, custom stacks,
> MxR COMPAT settings, and TCP send timeout disabled). It is **not** the Kconfig
> default. Review it with `idf.py menuconfig` before building; alternatively
> back it up and remove it so Kconfig defaults are regenerated. Enable the TCP
> send timeout before using TCP. The `CONFIG_MXR_*` lines are inert unless the
> optional MxR-malloc component is present; COMPAT mode additionally requires
> excluding the conflicting SDK heap implementation — use WRAP or validate the
> final link. The file also contains WiFi credentials: replace them and avoid
> publishing real secrets. Flashing new firmware does not necessarily replace
> settings already saved in NVS.

### 2. Configure WiFi & Transport

Connect to the ESP8266 UART (115200 baud) and send:

```
AT
AT+WIFI=YourWiFiSSID,YourWiFiPassword
AT+RATE=48000
AT+BITS=24
AT+AGC=3
AT+XPORT=0
AT+RST
```

Send one command per line. This example selects Balanced AGC and UDP;
`AT+XPORT=1` selects TCP. WiFi credentials are saved and a reconnect is
requested in STA mode. `AT+RST` applies the transport setting at first setup.
If RawTX is active or pending, WiFi reconfiguration can be rejected after
saving; switch back to UDP/TCP and restart to use STA. If your SSID contains
commas, use the quoted form:

```
AT+WIFI="My,Home,Network","secret123"
```

> **Applying changes**: audio settings (`AT+RATE`, `AT+BITS`, `AT+CH`,
> `AT+CODEC`, `AT+GAIN`, `AT+AGC`, `AT+FMT`, `AT+TIMING`, `AT+WCH`) are saved
> to NVS immediately and take effect on the next stream start. While a stream
> is running, `AT+HOTRESTART` restarts the pipeline to apply them without a
> reboot. In RawTX, changing `AT+WCH` during an active stream triggers WiFi
> reinitialization on the next hot restart. If the channel was changed during
> boot or before the first stream start, use `AT+RST` and verify the channel.
> **All** `AT+XPORT` changes require `AT+RST`, including UDP↔TCP.
> `AT+HOST` and `AT+PORT` also need `AT+RST`. `AT+STATUS` shows configured
> and active transports separately. Some source comments mention hot-switching,
> but the current `start_streaming()` keeps the active transport when the
> saved selection differs; `AT+HOTRESTART` does not apply that change.

<details>
<summary>⚙️ Advanced: tune reliability features via menuconfig (optional)</summary>

The following features can be tuned via `idf.py menuconfig` → **ADPCM Streamer Configuration**:

- **WiFi Boot Retry** — retry AP connection N times, then sleep + reboot.
  Tune: attempts (default 3), sleep duration (default 2 min), sleep mode
  (soft = default, no hardware mod; deep = lowest power, needs GPIO16 → RST).
- **WiFi radio** — modem power-save mode (default `MAX_MODEM`; use `NONE` for
  the lowest jitter on mains power), static-IP fallback after 8 s of DHCP
  silence (same BSSID only), beacon-loss timeout (default 10 s).
- **WiFi Reconnect Backoff** — runtime reconnect uses exponential backoff
  between `RECONNECT_BACKOFF_MIN_MS` (1 s) and `RECONNECT_BACKOFF_MAX_MS` (15 s).
- **Supervisor Task** — software watchdog that resets the ESP on heap
  exhaustion, pipeline stall, or stack overflow. Tune: min heap (15 KB),
  stall timeout (15 s), check interval (2 s).
- **TCP socket options** — TCP_NODELAY, keepalive (idle/interval/count),
  SO_LINGER=0, a frame-send deadline check (2500 ms), and EAGAIN retry cap.
  The Kconfig defaults enable the socket timeout; disabling it produces a
  `#warning`, not a hard build error. Enable it when using TCP.
- **Battery Monitoring** (off by default) — enable only after checking the
  divider voltage and calibrating its coefficient as described above.

These are Kconfig defaults, not guarantees of operation or the values in the
checked-in development `sdkconfig`. Test the selected settings on your hardware.

</details>

### 3. Start the Receiver

The repository contains the PowerBASIC source, not a checked-in executable.
On Windows, open and compile `server/eassp_server.bas` with PowerBASIC 10 for
Windows, keeping its `.inc` files, icon and manifest in `server/`. Then run the
resulting `eassp_server.exe` on the same trusted network as the device. The
server supports **UDP and TCP**, not RawTX. The ESP8266 should appear by
UDP discovery:

1. ✅ Check the checkbox next to the device
2. ▶️ Click **Start Stream**
3. 🔊 Audio plays through your speakers!

The receiver auto-detects UDP or TCP from the device's INFO packet and opens
a UDP socket or TCP connection accordingly. Allow UDP discovery on port 3950
and the selected stream port (5000+) through your firewall. RawTX needs a
separate monitor-mode receiver on the same channel and does not use EASSP
discovery.

**Right-click** the ListView for a context menu:
- **Start Stream / Stop Stream** — for checked devices
- **Output Device ▶** — route this microphone to a specific WaveOut device
  (the currently selected device is checkmarked)
- **Select All / Clear All** — batch checkbox operations
- **Stop All Streams** — stop everything

**System menu** (click the app icon in the title bar):
- **Add Device…** — manually discover a device by IP:port (saved to INI)
- **Discovery Ports…** — open/close/change UDP discovery ports (up to 8)
- **About…** — version info

### 4. Virtual Microphone (Optional — use in Discord/Zoom/OBS)

To route the ESP8266 audio into any application as a virtual microphone:

1. Download and install **VB-Cable** from [vb-audio.com/Cable](https://vb-audio.com/Cable/) (free)
2. In EASSP Server: right-click the device → **Output Device** → **CABLE Input**
   (or select it from the "Output:" dropdown at the top)
3. In Discord/Zoom/OBS: select **CABLE Output** as your microphone
4. Audio from ESP8266 now appears as a microphone input!

For multiple microphones: install multiple VB-Cable instances (A, B, C…) and
route each ESP8266 to a different cable. Each appears as a separate microphone.

### 5. Record (Optional)

Select a **device row** (not just its checkbox), then click **DUMP** to record
its stream. Files auto-split at 1 GB and are named `dump_HHMMSS_<idx>.wav`
(e.g. `dump_143022_1.wav`) next to the executable. If no row is selected,
data from all active streams can be written sequentially/interleaved into the
same file, potentially in different formats: this is **not audio mixing** and
can produce an invalid or unintelligible WAV.

PCM dump writes the received PCM payload at its original bit depth; ADPCM is
decoded to 16-bit PCM. The dump is before playback PLC/fade, and the WAV header
uses the **nominal** sample rate, not the receiver's divider-based estimate.
The startup skip occurs before the dump path. PCM payload is dumped before the
receiver's late-packet discard, so it can include packets not played.

---

## Security and Privacy

EASSP discovery/control and the audio stream have **no application-level
authentication or encryption**. While streaming, the firmware checks the source
IP for service commands, but IP addresses can be spoofed; when idle it accepts
initial discovery/configuration from any host. RawTX broadcasts unencrypted
802.11 frames. Use only on a trusted, isolated network, protect WiFi access,
and do not expose service/audio ports to the internet. Treat microphone audio
and saved WiFi credentials as sensitive.

## Troubleshooting

- **Device not discovered:** confirm UDP/TCP mode, the same LAN, WiFi credentials,
  UDP 3950 firewall rules and that the AP permits client-to-client traffic.
  `AT+STATUS` shows the current configuration; `AT+WIFI?` does not print the
  password. Try **Add Device…** with the device IP and service port.
- **No sound:** check 3.3 V/GND and I2S wiring, the selected L/R channel, the
  Windows output device, and that the server started the stream. Try
  `AT+CODEC=0` for ADPCM or `AT+CODEC=1` for PCM and apply the change.
- **TCP stalls:** enable `STREAMER_TCP_SEND_TIMEOUT_MS_ENABLED` and review the
  stop/deadline settings. The checked-in development `sdkconfig` disables it.
- **RawTX not visible in the included receiver:** expected; use a separate
  802.11 monitor-mode receiver tuned to the same permitted channel.
- **Build/stream setup differs from this guide:** review `firmware/sdkconfig`
  and saved NVS settings. Kconfig defaults are not necessarily active values.

---

## ⌨️ AT Command Reference

Most parameter commands accept a **query form** `AT+CMD?` (see `AT+HELP`);
responses can include descriptive text as well as values. Configuration settings
auto-save to NVS flash on success — there is no separate save command. `AT+LOG`
is temporary and is not stored in NVS. The parser is whitespace-tolerant (`AT+ RATE=16000`, `AT+RATE ?`,
`AT+RATE= 16000`). `AT+HOTRESTART` only works while a stream is active —
otherwise it returns `ERROR` and the saved values apply on the next start.

| Command | Description | Example |
|---------|-------------|---------|
| `AT` | Check connection | `AT` |
| `AT+RST` | Reboot device (waits up to 5 s for an active stream to stop) | `AT+RST` |
| `AT+GMR` | Show firmware/version | `AT+GMR` |
| `AT+STATUS` | Full device status | `AT+STATUS` |
| `AT+WIFI=ssid,pass` | Set WiFi (quoted form supports commas; WPA2 password 8–63 characters or empty for an open network) | `AT+WIFI="My,Net","secret123"` |
| `AT+HOST=name` | DHCP hostname (max 23 chars, restart to apply) | `AT+HOST=esp-mic` |
| `AT+PORT=n` | Service/discovery port (restart required) | `AT+PORT=3950` |
| `AT+TXPWR=n` | WiFi TX power in dBm, 0 to the configured SDK maximum; query `AT+TXPWR?` | `AT+TXPWR=10` |
| `AT+RATE=n` | Sample rate (Hz) | `AT+RATE=48000` |
| `AT+BITS=n` | Bit depth (16 or 24) | `AT+BITS=24` |
| `AT+CH=n` | Channel: 0=L, 1=R, 2=stereo | `AT+CH=0` |
| `AT+CODEC=n` | 0=ADPCM, 1=PCM | `AT+CODEC=0` |
| `AT+AGC=n` | AGC preset 0–8 (see below) | `AT+AGC=3` |
| `AT+GAIN=n` | Fixed gain 0–64 (0=bypass, 32=+30 dB, 64=+36 dB) | `AT+GAIN=32` |
| `AT+FMT=n` | 0=Philips I2S, 1=LSB | `AT+FMT=0` |
| `AT+XPORT=n` | Transport: 0=UDP, 1=TCP, 2=RawTX; `AT+RST` applies any change | `AT+XPORT=1` |
| `AT+WCH=n` | WiFi channel 1–14 (RawTX only) | `AT+WCH=6` |
| `AT+TIMING=sd,ws,bck` | I2S RX input delays (0–3 each) | `AT+TIMING=0,1,0` |
| `AT+LOG=n` | Mute/restore ESP_LOG output (0/1) | `AT+LOG=0` |
| `AT+BATT?` | Battery voltage & charge (if enabled) | `AT+BATT?` |
| `AT+HOTRESTART` | Restart the running stream to apply changes (no reboot) | `AT+HOTRESTART` |
| `AT+FACTORY` | Factory reset (restores defaults, then reboots) | `AT+FACTORY` |
| `AT+HELP` | Show command summary (`AT+LOG` is not listed) | `AT+HELP` |

> **Tip**: `AT+LOG=0` mutes all `ESP_LOG` output on UART0, freeing UART
> bandwidth for AT commands. Use `AT+LOG=1` to restore logging for debugging.

---

## 🎛️ AGC Presets

9 presets selectable via `AT+AGC=0..8` or menuconfig. The AGC operates in
Q16.16 fixed-point on sign-extended int32 samples, after I2S extraction and
before TPDF dither.

| # | Name | Attack | Release | Target | Noise Gate | Min Gain | Character |
|---|------|:------:|:-------:|:------:|:----------:|:--------:|-----------|
| 0 | OFF | — | — | — | — | — | Bypass (use fixed gain via `AT+GAIN`) |
| 1 | Studio Soft | 30 | 5 | −18 dBFS | −48 dBFS | 1.0× | Very smooth, minimal pumping |
| 2 | Podcast | 50 | 15 | −18 dBFS | −42 dBFS | 1.0× | Smooth voice control |
| 3 | Voice Balanced | 75 | 20 | −18 dBFS | −42 dBFS | 1.0× | Default, good for speech |
| 4 | Voice Fast | 90 | 40 | −18 dBFS | −36 dBFS | 1.0× | Fast reaction for dynamic speech |
| 5 | Noisy Room | 60 | 25 | −15 dBFS | −30 dBFS | 1.0× | High gate threshold limits low-level boost |
| 6 | Music | 15 | 60 | −12 dBFS | −60 dBFS | 1.0× | Slow attack (no transient squash), fast release |
| 7 | Limiter | 100 | 5 | −6 dBFS | −60 dBFS | 1/64× | Can attenuate to −36 dB; not a brick-wall limiter |
| 8 | Surveillance | 95 | 80 | −12 dBFS | −60 dBFS | 1/64× | Aggressive, constant level for monitoring |

- **Attack** = gain-drop speed when signal is loud (% per frame, higher = faster)
- **Release** = gain-rise speed when signal is quiet (% per frame)
- **Target** = desired output level in dBFS (lower = more headroom)
- **Noise gate** = below this envelope threshold, target gain is set to the
  preset minimum and the actual gain moves toward it through smoothing
- **Min gain** = floor the gain can drop to. `1.0×` (boost-only) for presets 1–6;
  `1/64×` (−36 dB) for Limiter/Surveillance so they can attenuate; clipping
  can still occur

---

## 🎵 Audio Quality

This project prioritizes audio quality at every stage:

<details>
<summary>🔬 Detailed quality analysis</summary>

### Capture Stage
| Parameter | Value |
|-----------|-------|
| Microphone | INMP441 (24-bit I2S MEMS) |
| SNR | 61 dB(A), typical INMP441 datasheet figure [1](https://www.mouser.com/datasheet/2/400/INMP441-1112508.pdf) |
| Sensitivity | −26 dBFS @ 94 dB SPL |
| Capture depth | Firmware can be configured for 16 or 24 bits; INMP441 outputs 24-bit I2S |
| Nominal firmware rates | 8, 11.025, 16, 22.05, 32, 44.1, 48 kHz; verify actual clocks and microphone compatibility |

### Processing Stage
| Technique | Purpose |
|-----------|---------|
| TPDF Dithering | Linearizes quantizer, decorrelates error (24→16 bit) |
| AGC | 9 presets with per-preset attack/release/target/noise gate/min-gain |
| Gain Smoothing | Reduces abrupt gain changes; audible artifacts remain possible |
| IRAM Encoder | Encoder hot path placed in IRAM; final placement depends on the build |
| DMA Alignment | Sample count aligned down to multiples of 8 (16-bit) or 4 (24-bit) |
| I2S RX Timing | `AT+TIMING` — programmable input delays for skew compensation |
| Frame Duration | Preferred 5–60 ms, with shorter fallback when needed; `STREAMER_MAX_FRAME_MS` defaults to 20 ms |
| Buffer Placement | Byte/half-word buffers and DMA in DRAM; qualifying word-only buffers may use IRAM |

### DMA Alignment Fix

ESP8266 SLC (DMA) transfers data in 32-bit words. If `blocksize`
(= `dma_buf_len × sample_size`) is not a multiple of 4, the SLC handoff at
descriptor boundaries loses or duplicates one sample per buffer — audible as
periodic clicks at `sample_rate / dma_buf_len` Hz.

`pipeline.c` aligns `samples_per_frame` down to a multiple of 8 (16-bit) or 4
(24-bit). `i2s_capture.c` derives the DMA buffer geometry from that count and
may reduce it to fit its memory budget. Test the chosen rate, channel count
and hardware rather than assuming every configuration is click-free.

### Frame Duration

At stream start the firmware tries `60, 50, 40, 30, 25, 20, 15, 10, 5 ms`
from largest to smallest, subject to `STREAMER_MAX_FRAME_MS` (default **20 ms**),
a 1400-byte limit for the **16-byte audio header plus payload**, the 128-sample
DMA minimum and ADPCM's even-sample requirement. Receiver-side ADPCM caps are
1920 compressed bytes for mono or 960 bytes **per channel** for stereo.

If no preferred value fits, other integer durations, including values below
5 ms, may be tried. RawTX also tries to meet an air-time budget; if no preferred
value meets it, the code falls back to a DMA/MTU-safe choice and warns that
packets may be dropped. `pipeline.c` aligns the sample count and recomputes the
reported duration. If allocation or the DRAM pbuf check fails, the pipeline
retries with shorter frames; if no usable geometry remains, stream start fails.

### ADPCM Details
- IMA ADPCM with DVI4-style, high-nibble-first packing; **custom wire format**,
  not an RFC 3551/RTP-compatible stream. Each channel block starts with a
  4-byte header: signed 16-bit predictor in **little-endian**, 8-bit step index,
  and one zero reserved byte. Encoder state continues across blocks; each
  header gives the decoder the starting state. Stereo sends left then right.
- 4 coded bits per sample: 16 kHz mono is 64 kbps before headers, about 4:1
  versus 16-bit PCM. With 20 ms frames this example is 160 coded bytes +
  4 block-header bytes + 16 audio-header bytes = 180 bytes, or 72 kbps for
  audio packets before UDP/IP/WiFi overhead.
- Step table: 89 entries, index table: 16 entries; encoder hot path is placed
  in IRAM when the build/link layout permits.

### PCM Details
- 16-bit: 2 bytes/sample, copied after gain/AGC processing
- 24-bit: 3 little-endian bytes/sample, packed from the processed int32 value
  without a 24→16 dither step. This is not necessarily bit-identical to the
  microphone input because AGC or fixed gain runs before packing.
- Stereo: interleaved L/R/L/R; no lossy codec compression

### Clock Drift Fix (Receiver)

The firmware chooses integer dividers assuming a 160 MHz I2S source clock.
For nominal 44100 Hz, its calculation gives approximately 43860 Hz (−0.545%).
An unmatched capture/playback rate can cause buffer drift and underruns.

The receiver's `EspActualRate()` mirrors this divider search and requests the
calculated rate from WaveOut; the Windows audio path may resample for the
selected device. This is an **estimate**, not a measurement: confirm the clock,
frame width and resulting sample rate on your hardware (see the hardware
compatibility note above). The WAV dump still uses the nominal rate.

</details>

---

## 📡 Protocol

<details>
<summary>📋 EASSP Protocol Specification (v2.2)</summary>

### Service Port (UDP 3950, multi-port capable)

Every service packet starts with an 8-byte header. The header and INFO's
multi-byte fields use the ESP8266's native little-endian order; CONFIGURE's
`stream_port` is big-endian (network byte order):

```
Offset  Field           Type     Description
0       magic[2]        u8[2]    0xEA, 0x55
2       version         u8       Protocol version (1)
3       cmd             u8       Command byte (see below)
4       seq             u16      Sequence number
6       payload_len     u16      Payload length after header
```

| Command | Code | Direction | Description |
|---------|------|-----------|-------------|
| DISCOVER | 0x01 | Server→Device | Heartbeat / discovery (no payload) |
| CONFIGURE | 0x02 | Server→Device | Start streaming to port (2-byte payload: stream_port u16) |
| STOP | 0x03 | Server→Device | Stop streaming immediately (no payload) |
| INFO | 0x81 | Device→Server | Status response (58-byte payload) |

> While streaming, only the server that sent CONFIGURE may reset the watchdog
> with DISCOVER — packets from other hosts are ignored. The longer write-up
> [`docs/protocol.md`](docs/protocol.md) documents the same wire format; when
> it conflicts with this README or the current firmware/server code, use the
> code.

> **Protocol principle**: the receiver **never** dictates audio parameters.
> CONFIGURE only tells the device *where* to send audio. The device is the
> audio authority — the server learns the format from INFO and adapts WaveOut.

### INFO Payload (58 bytes, v2.2)

```
Offset  Field             Type     Description
0       status            u8       0=IDLE, 1=STREAMING, 2=ERROR
1       codec_id          u8       5=ADPCM, 6=PCM
2       error             u8       Error code (0=NONE…5=WATCHDOG)
3       channels          u8       1=mono, 2=stereo
4       sample_rate       u32      Hz (e.g., 44100)
8       frame_ms          u8       Frame duration in ms
9       mac[6]            u8[6]    Device MAC address
15      packets_sent      u32      Since stream start
19      free_heap         u32      Current free heap
23      wifi_rssi         i8       dBm (sign-extended)
24      firmware[8]       char[8]  Firmware version (e.g. "v2.2")
32      bits_per_sample   u8       16 or 24               (v2.0)
33      transport_mode    u8       0=UDP, 1=TCP, 2=RawTX   (v2.1)
34      hostname[24]      char[24] DHCP hostname           (v2.2)
```

### Audio Packet Header (16 bytes)

```
Offset  Field           Type     Description
0       seq_num         u16      Sequence number (wraps at 65535)
2       timestamp_ms    u32      Frame timestamp in milliseconds
6       codec           u8       5=ADPCM, 6=PCM
7       sample_rate     u8       Enum: 0=8k..6=48k
8       channels        u8       1=mono, 2=stereo
9       frame_ms        u8       Frame duration in ms
10      bitrate         u32      Audio bitrate in bps
14      bits            u16      Bits per sample (16 or 24)
```

Multi-byte audio-header fields use little-endian order. `bits` reports the
configured **I2S capture depth**, including when the codec is ADPCM; ADPCM
itself encodes at 4 bits/sample and is decoded to 16-bit PCM. `bitrate` is the
nominal coded bitrate and excludes frame and network headers. Sequence numbers
advance on successful transport sends, so pre-send drops do not necessarily
produce a detectable sequence gap.

The whole audio packet (header + payload) is capped at **1400 bytes** for UDP,
TCP and RawTX alike. See the custom ADPCM block layout in
[ADPCM Details](#adpcm-details); neither the header nor the UDP/TCP stream is
RTP.

### TCP Framing

TCP is a stream protocol (no message boundaries). Each audio frame is prefixed
with a 2-byte big-endian length:

```
[u16 length BE][16-byte pkt_header][payload]
 length = 16 + payload_len  (length ≤ 1400 B, same ceiling as UDP)
```

The 2-byte TCP prefix is **additional** to the 1400-byte audio-packet limit.
The receiver reads the prefix and then `length` bytes. With `SO_SNDTIMEO`
enabled, a blocked send can time out and the code closes the client; the
listener can then accept a new connection. The frame deadline is checked before
each `send()` rather than interrupting an already blocked call.

### On-the-Fly Format Switching

When the ESP8266 changes format via `AT+HOTRESTART`:
1. Receiver detects changed fields in the packet header
2. Closes WaveOut → opens new WaveOut with the new format
3. Resets ADPCM decoder state
4. Continues playing — no user intervention needed

One hot-restart heuristic checks a backward modular sequence jump > 32768,
timestamp < 1000 ms and lastSeq > 1000 to distinguish it from natural wrap.
For earlier restarts the receiver also looks for a run of five consecutive
backward packets near the beginning of a stream; these are heuristics, not
proof of a restart.

</details>

---

## 🏗️ Transport Architecture

The firmware uses a **vtable pattern** (`stream_mode_ops_t`) to abstract
transport differences. Three independent transport modules share one common
pipeline:

```
                    Common Pipeline (pipeline.c)
                    ┌──────────────────────────┐
  I2S capture  ───> │ i2s_task_fn              │
                    │   ↓ (PCM frames)          │
  ADPCM/PCM    ───> │ adpcm_task_fn/pcm_task_fn │
                    │   ↓ (encoded frames)      │
  Send         ───> │ stream_task_fn            │
                    │   ↓ transport_send()       │  ← vtable dispatch
                    └──────────┬──────────────────┘
                               │
              ┌────────────────┼────────────────┐
              ▼                ▼                ▼
         ┌─────────┐     ┌──────────┐     ┌───────────┐
         │ UDP     │     │ TCP      │     │ RawTX     │
         │ socket  │     │ listener │     │ 802.11 TX │
         │         │     │ +framing │     │ broadcast │
         └─────────┘     └──────────┘     └───────────┘
         udp_stream.c    tcp_stream.c     rawtx_stream.c
```

The transport modules keep their own state behind the ops table and share
support code such as WiFi, service control and `socket_util.c`. Adding another
transport also requires integrating its mode selection, build and configuration;
the receiver must support its framing separately.

---

## 🛡️ Reliability & Auto-Recovery

The firmware and receiver include several fault-detection and recovery
mechanisms. Their effectiveness depends on the configuration, hardware and
network; continuous unattended operation should be validated for the intended
deployment.

### Supervisor Task (Software Watchdog)

The ESP8266 hardware WDT is fed by the IDLE task and only fires when a task
**hogs the CPU without yielding**. The most insidious bugs involve tasks that
*do* yield (via `vTaskDelay`, `xQueueReceive` with timeout, `sendto` with
`SO_SNDTIMEO`) but produce no useful work — soft deadlocks the HW WDT can't see.

The **supervisor task** (low priority, runs when idle) checks every 2 s:

| Check | Threshold | What it catches |
|-------|-----------|-----------------|
| Free heap | < 15 KB | TIME_WAIT leak, pbuf leak, heap fragmentation death spiral |
| Pipeline liveness | Both counters unchanged at a check after the 15 s startup grace | Possible deadlocked or stalled pipeline |
| TX stalled, I2S active | TX not sending 15 s, I2S reading | TX task stuck in send(), transport not ready |
| TX task gone | handle `NULL` for 3 s while streaming | TX task exited or was force-deleted |
| TX dropping | > 200 consecutive drops with 0 successes, or > 500 after it worked | Transport dead (no client / WiFi wedge) |
| I2S stalled, TX active | I2S not advancing 15 s | I2S task wedged while TX recycles old buffers |
| Stack high-water | < 256 bytes | Warns of low remaining pipeline-task stack before a possible overflow |

The liveness checks start one stall timeout (15 s) after stream start, and a
TCP client that has not connected yet is not treated as a stall.

If any check fails: log the reason → `esp_restart()` → clean reboot.
Configurable via menuconfig.

### WiFi Boot Retry + Sleep + Runtime Backoff

On boot, the ESP tries to connect to the AP multiple times. If all attempts
fail, it sleeps, then reboots and retries. At runtime, lost connections use
exponential backoff.

```
Boot → WiFi init → Attempt 1/3 (15s timeout)
                         ├─ Success → normal operation
                         └─ Fail → Attempt 2/3 → ... → Fail
                                    └─ SLEEP 2 min → reboot → repeat

Runtime drop → reconnect backoff 1s → 2s → 4s → ... → 15s (cap)
```

- **Only for UDP (0) and TCP (1)**. RawTX (2) doesn't use AP association.
- **Soft sleep** (default, `STREAMER_WIFI_BOOT_SLEEP_MODE=1`):
  `vTaskDelay` + `esp_restart()`. Works without any hardware mod.
- **Deep sleep** (`=0`): requires GPIO16 (XPD_DCDC) connected to RST.
  Lowest power. On wake, ESP reboots and runs `app_main` from scratch.

### WiFi Radio Behaviour

The current `wifi_sta.c` sets the country to `RU` with automatic policy in
STA mode and to `JP` with manual policy in RawTX mode. `AT+WCH` accepts 1–14
but does **not** establish that a channel or transmit power is legal at your
location. Check the actual country configuration, local regulations, channel
and power before operating; do not assume the hard-coded settings are suitable
for your region.

- **Modem power save** — `STREAMER_WIFI_PS_MODE`: `MAX_MODEM` (default, lowest
  power, RX/TX bunched around DTIM), `MIN_MODEM`, or `NONE` (radio always on,
  lowest jitter — best for mains-powered streamers).
- **Static-IP fallback** — after association the device always waits for DHCP.
  If no lease arrives within `STREAMER_WIFI_DHCP_FALLBACK_MS` (8 s) *and* the
  cached lease came from the same BSSID, the last IP/mask/gateway is applied
  statically. While idle on the static address, DHCP is retried every 10 min.
  Set to `0` for DHCP-only.
- **Beacon-loss timeout** — `STREAMER_WIFI_INACTIVE_TIME_S` (10 s): the station
  drops the AP when no beacon is received for that long, and the reconnect
  logic takes over.

### Service-Port Watchdog

While streaming, the device expects a DISCOVER heartbeat from the server
(every 3 s). If none arrives within `STREAMER_SVC_WATCHDOG_TIMEOUT_MS` (15 s),
the stream stops itself with error `WATCHDOG` and idle announcements resume.
DISCOVER packets from other source IPs are ignored while streaming. This is a
best-effort filter, **not authentication**: source IPs can be spoofed and idle
discovery/configuration accepts any sender.

### TCP Hardening

- **Reconnect leak fix**: `tcp_stream_init_listen()` no longer kills valid
  pre-connected clients when reusing the listening socket (was leaking
  ~8 KB pbuf per killed connection → heap exhaustion after 3–4 stop/start cycles).
- **SO_LINGER=0** on client sockets: RST close skips TIME_WAIT entirely.
- **Frame-send deadline check** (`TCP_FRAME_SEND_DEADLINE_MS` = 2500 ms):
  checks elapsed time before each send, including after partial sends. A
  blocking `send()` already in progress can finish **after** that deadline.
- **EAGAIN retry cap** (`STREAMER_TCP_EAGAIN_MAX_RETRIES` = 0): do not retry
  an EAGAIN/EWOULDBLOCK result. Successful partial writes can still require
  multiple `send()` calls, so this does not mean one call per frame.
- **Audio packet ceiling** (`TCP_MAX_PAYLOAD` = 1400 B): header + payload has
  the same cap as UDP; oversized packets are rejected, not truncated.
- **Blocking send** with `SO_SNDTIMEO`: backpressure reaches the task queues.
  Disabling the timeout produces a `#warning`, not a compile error; an
  individual call can otherwise block indefinitely.
- **Cross-validation**: `board_config.h` checks `stop_timeout > send_timeout ×
  (retries+1)`, `stop_timeout > frame_deadline`, and
  `frame_deadline > send_timeout`. These checks do **not** guarantee clean
  shutdown: teardown tries to abort a blocked send and reboots if a pipeline
  task has to be force-deleted.

### BWSOLA Packet-Loss Concealment (Receiver)

When a UDP packet is lost, simple silence insertion produces an audible click
and a gap. The receiver implements **Bilateral Waveform Similarity
Overlap-Add** (BWSOLA, per Yeh et al. 2013) to synthesize a concealed frame:

1. Copy the last good PCM frame into stable storage.
2. On the next good packet, classify both edges as **voiced** or **unvoiced**
   using normalized autocorrelation (pitch detection, 80–400 samples @ 48 kHz).
3. Apply one of four cases: **BV** (both voiced) / **PV** (prev voiced) /
   **NV** (next voiced) / **BU** (both unvoiced), each with a tailored
   linear crossfade.
4. Write the concealed frame into the ring *before* the current packet.

Multi-packet loss: one BWSOLA reconstruction + up to three simple repeats.
Master switch `BWSOLA_PLC_ENABLE`; simple frame-repeat fallback available.

### Adaptive Jitter Buffer (Receiver)

A 256 KB per-device ring absorbs WiFi jitter. The target depth is **grow-only**:

| Phase | Target | When |
|-------|--------|------|
| Initial prebuffer | 120 ms | cold start, before first play |
| Refill after underrun | 80 ms | faster recovery, accepts bursty WiFi |
| Adaptive ceiling | 200 ms | grows +20 ms every 30 s if underruns persist |

On **ring overflow**, the oldest bytes are dropped to make room for new audio.
On **underrun**, a silence frame is injected and the consumer pauses until the
ring reaches its refill threshold. Other paths can also drop packets.

**Latency catch-up**: after a WiFi stall the network can deliver a burst of
queued packets (seen in the field: ~7 s of audio within 1 s). When the ring
holds more than `LATENCY_CATCHUP_MS` (500 ms) *and* at least twice the adaptive
ceiling, the oldest whole frames are dropped until the total depth (ring +
WaveOut queue) approaches the target. The cut can cause an audible artifact.

### Burst-Submit Prebuffer

The prebuffer does **not** call `waveOutWrite` per frame during fill — instead
it marks buffers ready and, once the jitter target is reached, **burst-submits
all ready buffers at once**. This aims to reduce underruns during startup,
but it does not guarantee gap-free playback.

If all 16 WaveOut buffers are in queue, the receiver treats this separately
from underrun and can drop a packet.

### Startup Click Suppression

Approximately the first second of audio after stream start is skipped to
avoid startup transients and stale I2S DMA. A 1 s **raised-cosine fade-in**
(`0.5 × (1 − cos(π·progress))`) is then applied to 16-bit playback only.
It reduces abrupt transitions but does not guarantee click-free audio.

### Sleep/Wake Recovery (Receiver)

When the PC enters sleep/standby and wakes:

1. **PBT_APMSUSPEND**: flag WaveOut/TCP reopen for the audio thread; the
   event does not synchronously guarantee that TCP is closed before sleep.
2. **PBT_APMRESUMEAUTOMATIC / PBT_APMRESUMESUSPEND**: 2 s debounce timer,
   then request reopen.
3. **WM_DEVICECHANGE** (HDMI/USB audio re-init): same 2 s debounce.
4. Reopen path: close dead TCP socket → reconnect → reset pipeline state
   (ADPCM predictors, ring, seq tracking, PLC, skip/fade) → reopen WaveOut
   with `EspActualRate` drift fix → re-arm startup skip + fade-in.

A 5 s reopen-suppression window prevents duplicate reopens when multiple
sources (power + devicechange + waveOutWrite error) fire simultaneously.

---

## 💾 MxR-malloc (Optional Heap Allocator)

**MxR-malloc is not included in this repository.** The firmware builds and runs
with the stock ESP8266 RTOS SDK heap; all MxR hooks in the firmware are weak
symbols, so the same sources work with or without the allocator. To use it,
clone [MXR-MALLOC](https://github.com/Dzantemir/MXR-MALLOC) into
`firmware/components/mxr_malloc/` and configure it under the *MxR-Malloc* menu
in `idf.py menuconfig`. When linked, MxR-malloc replaces the SDK's default
heap; the full documentation lives in the standalone repository.

### Why a custom allocator?

An audio pipeline makes allocations of different sizes and may use both DRAM
and IRAM. MxR-malloc offers the following policies and diagnostics; compare
fragmentation and performance on the actual workload before drawing conclusions:

- **8-byte out-of-band descriptors** — no in-band block header or coalescing
  pass; pointer lookup uses binary search, while table movement can be linear
- **Size-class regions**: 7 DRAM + 7 IRAM-fallback regions by default; small
  allocations normally use their own class, with guarded cross-region fallback
- **Best-fit** allocation with an early-exit heuristic (accept a gap if waste
  ≤ 25% of the request) → smaller fragmentation
- **Anti-sliver** expansion: if the leftover after carving a block is smaller
  than `MXR_MIN_SLICE_BYTES`, the block is expanded to fill the whole gap
  (no unusable fragments)
- **Cross-region fallback** within each arena, with configurable guards
  (conservative 50% / moderate 75% / aggressive 90% / all 100%), plus a
  separate DRAM-to-IRAM fallback for eligible capability requests
- **IRAM EXEC zone reserve**: executable allocations are isolated into a
  reserved IRAM zone; non-exec 32-bit allocations can use IRAM fallback but
  not the EXEC zone
- **DRAM-only default policy** (`MXR_DEFAULT_DRAM_ONLY=y`): ordinary
  `malloc`/`calloc`/`realloc`/`zalloc` request `8BIT` + `32BIT`, so they can
  never land in IRAM, where byte accesses trap into the SDK exception handler
- **Up to 32 DRAM + 32 IRAM-fallback regions**, configured as a
  comma-separated `"<bytes>-<percent>%"` string (e.g. `"4-25%,64-50%,512-25%"`)

### Integration modes

| Mode | How it hooks in | When to use |
|------|-----------------|-------------|
| **Wrap** (Kconfig default) | Linker wraps selected `_heap_caps_*`, libc and heap-query symbols | Verify wrap flags and final ELF for the target SDK |
| **Compat** | Defines `heap_caps_*` directly | Exclude conflicting SDK heap implementation |
| **Port** | Defines heap APIs and `malloc`/`free`/… directly | Exclude conflicting SDK heap and libc implementations |

### Diagnostics

```c
mxr_status_t s;
mxr_get_status(&s);
// s.free_bytes, s.min_free_bytes, s.largest_free_block_bytes,
// s.fragmentation_pct, s.gap_count, s.sliver_count,
// s.cross_region_allocs, s.alloc_fail_no_memory, ...
mxr_dump();   // full region dump to log
```

Kconfig defaults are 7 DRAM size classes, Wrap mode, DRAM-first IRAM fallback
and DRAM-only ordinary allocations. The checked-in `sdkconfig` contains
`CONFIG_MXR_*` lines from a development build where the component was present;
without the component they are inert. See [Quick Start](#-quick-start) before
building.

---

## 📁 Project Structure

```
ESP8266-WiFi-MICROPHONE/
├── README.md                      # You are here
├── LICENSE                        # MIT
├── social_preview.jpg             # GitHub social preview image
├── server.jpg                     # EASSP Server screenshot
│
├── firmware/                      # ESP8266 firmware (ESP8266 RTOS SDK v3.4)
│   ├── CMakeLists.txt             # Project definition (drops SDK i2s.c, uses i2s_custom)
│   ├── sdkconfig                  # ⚠️ a development build's config, not the defaults — see Quick Start
│   │
│   ├── components/
│   │   ├── i2s_custom/            # Patched I2S driver (replaces the SDK one)
│   │       ├── CMakeLists.txt
│   │       ├── i2s.c
│   │       └── include/driver/i2s.h
│   │
│   └── main/
│       ├── CMakeLists.txt
│       ├── Kconfig.projbuild      # menuconfig options
│       ├── main.c                 # app_main + WiFi boot retry
│       ├── pipeline.c             # start/stop_streaming + 3 active tasks + pools
│       ├── supervisor.c           # software watchdog (heap/stall/stack)
│       ├── stream_control.c       # streaming_* API + EventGroup
│       ├── stream_mode.c          # Transport vtable (UDP/TCP/RawTX ops)
│       ├── wifi_sta.c             # WiFi STA + Raw TX + reconnect backoff
│       ├── udp_stream.c           # UDP transport (independent)
│       ├── tcp_stream.c           # TCP listener + framing + backpressure
│       ├── rawtx_stream.c         # Raw 802.11 TX transport (independent)
│       ├── at_cmd.c               # AT command parser + dispatch table
│       ├── at_handlers.c          # AT command handlers
│       ├── config_mgr.c           # NVS config + AGC_PRESETS[] table
│       ├── svc_port.c             # EASSP service port (DISCOVER/CONFIGURE/INFO)
│       ├── i2s_capture.c          # I2S capture + frame_ms computation
│       ├── agc.c                  # AGC (Q16.16 gain loop)
│       ├── adpcm_encoder.c        # IMA ADPCM encoder (IRAM)
│       ├── tpdf_dither.c          # TPDF dithering
│       ├── socket_util.c          # shared setsockopt helpers
│       ├── battery.c              # optional TOUT ADC battery monitoring
│       ├── tx_stall.c             # present but not registered in the build
│       └── include/               # Header files
│           ├── board_config.h         # thin aggregator (R3-C)
│           ├── board_audio.h          # audio params + AGC presets + I2S
│           ├── board_wifi.h           # WiFi defaults + PS mode + DHCP fallback + boot retry
│           ├── board_network.h        # service port + transport + TCP tuning
│           ├── board_tasks.h          # task priorities/stacks + supervisor
│           ├── board_battery.h        # battery monitoring constants
│           ├── board_protocol.h       # FIRMWARE_VERSION + packet sizes
│           ├── stream_mode.h          # transport ops vtable + wrappers
│           ├── stream_control.h       # streaming_* API
│           ├── pipeline_internal.h    # pipeline externs (tasks, counters)
│           ├── udp_stream.h / tcp_stream.h / rawtx_stream.h
│           ├── config_mgr.h           # device_config_t + setters
│           ├── svc_protocol.h         # EASSP protocol (INFO v2.2, 58 bytes)
│           ├── packet_format.h        # audio packet header (16 bytes)
│           ├── agc.h / adpcm_encoder.h / tpdf_dither.h / i2s_capture.h
│           ├── wifi_sta.h / svc_port.h / at_cmd.h / at_internal.h
│           ├── socket_util.h / battery.h
│           └── tx_stall.h             # LMAC data-TX wedge detector (not in build)
│
│   └── (optional) components/mxr_malloc/  # MxR-malloc heap allocator —
│       not in this repo; clone Dzantemir/MXR-MALLOC here to use it
│
├── server/                        # Windows receiver (PowerBASIC 10)
│   ├── eassp_server.bas           # PBMAIN, single-instance mutex, dialog
│   ├── config.inc                 # constants (protocol, UI, jitter, BWSOLA)
│   ├── types.inc                  # DeviceInfo, LV_COL/ITM, DiscPort, UiCache
│   ├── globals.inc                # global state + critical sections
│   ├── util.inc                   # FormatIP, AddLog (async), ADPCM tables
│   ├── discovery.inc              # multi-port UDP discovery (up to 8)
│   ├── net_cmd.inc                # SendDiscover/Configure/Stop/StopForced
│   ├── ini.inc                    # INI persistence (devices/ports/window)
│   ├── audio_codec.inc            # ADPCM decode + EspActualRate + BWSOLA PLC
│   ├── dump.inc                   # WAV recording (1 GB auto-split)
│   ├── stream.inc                 # stream lifecycle (start/stop/stop-all)
│   ├── heartbeat.inc              # HeartbeatThread + stall detection
│   ├── device.inc                 # UpdateDevice + transport auto-restart
│   ├── audio_thread.inc           # per-device AudioThread (playback/PLC)
│   ├── ui_listview.inc            # ListView + 13 columns + output routing
│   ├── ui_layout.inc              # atomic DeferWindowPos resize
│   ├── ui_refresh.inc             # incremental UI refresh (point-update)
│   ├── ui_dialogs.inc             # Add Device / Discovery Ports dialogs
│   ├── ui_main.inc                # MainDlgProc (timer/menu/power/devicechange)
│   ├── eassp_server.manifest      # Common Controls v6, Win7–11
│   └── eassp_server.ico           # application icon
│
└── docs/
    ├── wiring.md                  # Hardware wiring + studio-quality mods
    └── protocol.md                # EASSP binary protocol specification
```

---

## ⚙️ menuconfig Options

Key Kconfig defaults under `idf.py menuconfig` → **ADPCM Streamer
Configuration** (and the separate **MxR-Malloc** menu) are shown below. The
checked-in `sdkconfig` and existing NVS values may override them.

### Audio

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_AUDIO_SAMPLE_RATE` | 16000 | 8k / 11.025k / 16k / 22.05k / 32k / 44.1k / 48k |
| `STREAMER_I2S_BITS_PER_SAMPLE` | 24 | 16 or 24 |
| `STREAMER_I2S_COMM_FORMAT` | Philips | Philips I2S or LSB-justified |
| `STREAMER_AUDIO_CHANNELS` / `STREAMER_I2S_CHANNEL_FORMAT` | 1 / Left | Left / Right / Stereo |
| `STREAMER_AUDIO_CODEC` | ADPCM | ADPCM or PCM |
| `STREAMER_AUDIO_GAIN` | 32 | 0 (bypass) / 8 / 16 / 32 / 48 / 64 |
| `STREAMER_AGC_MODE` | Voice Balanced | OFF → Surveillance (9 presets) |

### Transport & I2S Timing

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_TRANSPORT_MODE` | UDP | UDP / TCP / Raw 802.11 TX |
| `STREAMER_RAWTX_CHANNEL` | 1 | WiFi channel 1–14 (RawTX only) |
| `STREAMER_I2S_TIMING_SD_DELAY` | 0 | RX SD delay (0–3) |
| `STREAMER_I2S_TIMING_WS_DELAY` | 0 | RX WS delay (0–3) |
| `STREAMER_I2S_TIMING_BCK_DELAY` | 0 | RX BCK delay (0–3) |

### Battery Monitoring

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_BATTERY_ENABLED` | n | Enable TOUT ADC battery monitoring |
| `STREAMER_BATT_CRITICAL_MV` | 3700 | Below → deep sleep (mV) |
| `STREAMER_BATT_START_MV` | 3900 | Below on boot → don't start (mV) |
| `STREAMER_BATT_BAD_MV` | 2500 | Below → reading invalid (mV) |
| `STREAMER_BATT_DIVIDER_RATIO` | 5711 | ADC conversion coefficient; calibrate for the actual safe divider |
| `STREAMER_BATT_ADC_SAMPLES` | 15 | ADC samples averaged per reading |
| `STREAMER_BATT_ADC_DELAY_MS` | 50 | Delay between ADC samples (ms) |
| `STREAMER_BATT_CHECK_MIN` | 1 | Check interval during operation (min) |
| `STREAMER_BATT_SLEEP_MIN` | 30 | Deep sleep duration on critical (min) |
| `STREAMER_BATT_TASK_STACK` | 1024 | Battery task stack |
| `STREAMER_BATT_TASK_PRIO` | 3 | Battery task priority |

### WiFi Defaults & Boot Retry

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_WIFI_SSID` | YOUR_WIFI_SSID | Default SSID (override via `AT+WIFI`) |
| `STREAMER_WIFI_PASSWORD` | 12345678 | Default password |
| `STREAMER_WIFI_HOSTNAME` | esp-streamer | DHCP hostname |
| `STREAMER_WIFI_CONNECT_TIMEOUT_MS` | 15000 | Per-attempt connect timeout |
| `STREAMER_WIFI_RECONNECT_BACKOFF_MIN_MS` | 1000 | Runtime reconnect backoff start |
| `STREAMER_WIFI_RECONNECT_BACKOFF_MAX_MS` | 15000 | Runtime reconnect backoff cap |
| `STREAMER_WIFI_PS_MODE` | MAX_MODEM | Modem power save: `NONE` / `MIN_MODEM` / `MAX_MODEM` |
| `STREAMER_WIFI_DHCP_FALLBACK_MS` | 8000 | Static-IP fallback after DHCP silence (0 = off) |
| `STREAMER_WIFI_INACTIVE_TIME_S` | 10 | Beacon-loss timeout (s), min 3 |
| `STREAMER_WIFI_BOOT_RETRY_ENABLED` | y | Retry + sleep on boot failure |
| `STREAMER_WIFI_BOOT_RETRY_ATTEMPTS` | 3 | Attempts before sleep |
| `STREAMER_WIFI_BOOT_SLEEP_MINUTES` | 2 | Sleep duration (min) |
| `STREAMER_WIFI_BOOT_SLEEP_MODE` | 1 | 0=deep sleep (GPIO16→RST), 1=soft sleep |

### Service Port (EASSP)

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_SVC_PORT` | 3950 | Discovery/service UDP port |
| `STREAMER_SVC_WATCHDOG_TIMEOUT_MS` | 15000 | Stop if no DISCOVER heartbeat |
| `STREAMER_SVC_INFO_INTERVAL_MS` | 1000 | Periodic INFO interval while streaming |
| `STREAMER_SVC_ANNOUNCE_ENABLED` | y | Broadcast announcements when idle |
| `STREAMER_SVC_ANNOUNCE_MIN_MS` | 1000 | Announce jitter min |
| `STREAMER_SVC_ANNOUNCE_MAX_MS` | 5000 | Announce jitter max |
| `STREAMER_SVC_RECV_BUF_SIZE` | 256 | Receive buffer size |
| `STREAMER_SVC_RECONFIGURE_STOP_TIMEOUT_MS` | 2000 | Stop timeout on reconfigure |

### Pipeline & Tasks

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_TASK_PRIO_I2S` | 5 | I2S capture task priority |
| `STREAMER_TASK_PRIO_ADPCM` | 3 | Encoder task priority |
| `STREAMER_TASK_PRIO_UDP` | 2 | Sender task priority |
| `STREAMER_TASK_PRIO_AT` | 1 | AT command task priority |
| `STREAMER_TASK_PRIO_SVC` | 2 | Service port task priority |
| `STREAMER_TASK_PRIO_TCP_ACCEPT` | 4 | TCP accept task priority |
| `STREAMER_TASK_STACK_I2S` | 3584 | I2S task stack |
| `STREAMER_TASK_STACK_ADPCM` | 2560 | Encoder task stack |
| `STREAMER_TASK_STACK_UDP` | 3072 | Sender task stack |
| `STREAMER_TASK_STACK_AT` | 3584 | AT task stack |
| `STREAMER_TASK_STACK_SVC` | 3584 | Service port task stack |
| `STREAMER_TCP_ACCEPT_TASK_STACK` | 1024 | TCP accept task stack |
| `STREAMER_STREAM_STOP_TIMEOUT_UDP_MS` | 3000 | UDP stream stop timeout |
| `STREAMER_STREAM_STOP_TIMEOUT_TCP_MS` | 3000 | TCP stream stop timeout |

### AT Command Interface

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_AT_CMD_ENABLED` | y | Enable AT command interface |
| `STREAMER_UART_BAUD_RATE` | 115200 | UART baud rate |

### Network / UDP / TCP

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_UDP_RECEIVE_TIMEOUT_MS_ENABLED` | n | UDP SO_RCVTIMEO |
| `STREAMER_UDP_RECEIVE_TIMEOUT_MS` | 2000 | UDP receive timeout |
| `STREAMER_UDP_SEND_TIMEOUT_MS_ENABLED` | n | UDP SO_SNDTIMEO |
| `STREAMER_UDP_SEND_TIMEOUT_MS` | 2000 | UDP send timeout |
| `STREAMER_TCP_SEND_TIMEOUT_MS_ENABLED` | y | Enable TCP SO_SNDTIMEO (recommended; disabled emits a warning) |
| `STREAMER_TCP_SEND_TIMEOUT_MS` | 2000 | TCP send timeout |
| `STREAMER_TCP_EAGAIN_MAX_RETRIES` | 0 | EAGAIN retries after the first attempt (0–5) |
| `STREAMER_TCP_FRAME_SEND_DEADLINE_MS` | 2500 | Whole-frame send budget; must be > send timeout and < stop timeout |
| `STREAMER_TCP_NODELAY_ENABLED` | y | Disable Nagle (low-latency) |
| `STREAMER_TCP_KEEPALIVE_ENABLED` | y | TCP keepalive on client sockets |
| `STREAMER_TCP_KEEPIDLE` | 10 | Seconds before first probe |
| `STREAMER_TCP_KEEPINTVL` | 3 | Seconds between probes |
| `STREAMER_TCP_KEEPCNT` | 3 | Failed probes = dead (~19 s total) |
| `STREAMER_TCP_LINGER_ENABLED` | y | SO_LINGER=0 (RST close, skip TIME_WAIT) |

### Supervisor Task (software watchdog)

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_SUPERVISOR_ENABLED` | y | Software watchdog |
| `STREAMER_TASK_STACK_SUPERVISOR` | 2048 | Supervisor task stack |
| `STREAMER_TASK_PRIO_SUPERVISOR` | 1 | Supervisor priority (a low value is recommended) |
| `STREAMER_SUPERVISOR_MIN_HEAP` | 15360 | Min free heap before reset (bytes) |
| `STREAMER_SUPERVISOR_STALL_TIMEOUT` | 15000 | Pipeline stall timeout (ms) |
| `STREAMER_SUPERVISOR_MIN_STACK` | 256 | Min free stack before reset (bytes) |
| `STREAMER_SUPERVISOR_CHECK_INTERVAL` | 2000 | Check interval (ms) |

### Fine Tuning (advanced)

| Option | Default | Description |
|--------|:-------:|-------------|
| `STREAMER_MAX_FRAME_MS` | 20 | Upper bound (5–60 ms); preferred durations are tried first, with fallback and shorter retries as needed |

### MxR-Malloc (optional, not in this repo)

Configured under the separate **MxR-Malloc** menu — only present when the
optional component is placed in `firmware/components/mxr_malloc/`. Key
options: max DRAM/IRAM descriptors, descriptor table placement, integration
mode (Wrap/Compat/Port), region configuration, anti-sliver, best-fit
early-exit, cross-region fallback guards. Review the active configuration and
validate the final link on your SDK version.

> **TCP**: `CONFIG_LWIP_SO_REUSE=y` (Component config → LWIP → Enable
> SO_REUSEADDR) sets `SO_REUSEADDR` on the listening socket. It is optional —
> the listener is persistent across stop→start cycles — but recommended.

> **Build-time cross-validation**: `board_config.h` rejects some unsafe
> combinations, such as incompatible TCP timeouts and battery thresholds.
> `main/CMakeLists.txt` also emits warnings for suspicious settings, including
> an I2S task priority not higher than the encoder task priority.

---

## 🙏 Acknowledgments

- **Espressif** — ESP8266 RTOS SDK
- **PowerBASIC** — Windows application development
- **Z.ai & Qwen** — AI-assisted development
- **INMP441** — High-quality I2S MEMS microphone
- **Grok (xAI)** — Collaborative debugging of sleep/wake, click, and limiter issues
- **Yeh et al. (2013)** — BWSOLA packet-loss concealment algorithm

---

## 📄 License

MIT License — see [LICENSE](LICENSE) for details.

---

<div align="center">

**⭐ Star this project if you find it useful!**

Made with ❤️ and AI

</div>
