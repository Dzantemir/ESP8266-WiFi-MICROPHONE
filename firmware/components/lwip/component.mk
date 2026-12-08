#
# Component Makefile
#

COMPONENT_ADD_INCLUDEDIRS := \
	include \
	include/apps \
	include/apps/sntp \
	lwip/src/include \
	port/esp8266/include \
	port/esp8266/include/arch \
	port/esp8266/include/sys

COMPONENT_SRCDIRS := \
	apps/ping \
	apps/sntp \
	lwip/src/api \
	lwip/src/apps/sntp \
	lwip/src/apps/netbiosns \
	lwip/src/core \
	lwip/src/core/ipv4 \
	lwip/src/core/ipv6 \
	lwip/src/netif \
	port/esp8266 \
	port/esp8266/freertos \
	port/esp8266/hooks \
	port/esp8266/netif \
	port/esp8266/debug

ifdef CONFIG_LWIP_DHCPS
    COMPONENT_SRCDIRS += apps/dhcpserver
else
ifndef CONFIG_LWIP_ENABLE
    COMPONENT_SRCDIRS += apps/dhcpserver
endif
endif

ifdef CONFIG_LWIP_USE_ESP_GETADDRINFO
    COMPONENT_SRCDIRS += apps/netdb
endif

COMPONENT_OBJEXCLUDE := \
	lwip/src/core/altcp.o \
	lwip/src/core/altcp_alloc.o \
	lwip/src/core/altcp_tcp.o \
	lwip/src/netif/zepif.o \
	lwip/src/netif/lowpan6_ble.o \
	lwip/src/netif/lowpan6_common.o

ifndef CONFIG_IDF_TARGET_ESP32
    COMPONENT_OBJEXCLUDE += port/esp8266/netif/ethernetif.o
endif

ifdef CONFIG_LWIP_DHCP_DOES_ARP_CHECK
    COMPONENT_OBJEXCLUDE += lwip/src/core/ipv4/acd.o
else
    COMPONENT_OBJEXCLUDE += port/esp8266/acd_dhcp_check.o
ifndef CONFIG_LWIP_DHCP_DOES_ACD_CHECK
    COMPONENT_OBJEXCLUDE += lwip/src/core/ipv4/acd.o
endif
endif

ifdef CONFIG_LWIP_PPP_SUPPORT
    COMPONENT_SRCDIRS += lwip/src/netif/ppp
ifndef CONFIG_LWIP_USE_EXTERNAL_MBEDTLS
    COMPONENT_SRCDIRS += lwip/src/netif/ppp/polarssl
endif
endif

CFLAGS += -Wno-address -DESP_LWIP_COMPONENT_BUILD

ifeq ($(GCC_NOT_5_2_0), 1)
lwip/src/netif/ppp/ppp.o: CFLAGS += -Wno-uninitialized
lwip/src/netif/ppp/pppos.o: CFLAGS += -Wno-implicit-fallthrough -Wno-type-limits
endif

lwip/src/core/tcp.o: CFLAGS += -Wno-type-limits
lwip/src/core/netif.o: CFLAGS += -Wno-unused-but-set-variable
lwip/src/core/ipv4/ip4_napt.o: CFLAGS += -Wno-unused-but-set-variable

COMPONENT_ADD_LDFRAGMENTS += linker.lf
