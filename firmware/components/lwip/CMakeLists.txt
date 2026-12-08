idf_build_get_property(target IDF_TARGET)

set(include_dirs
    include
    include/apps
    include/apps/sntp
    lwip/src/include
    port/${target}/include
    port/${target}/include/arch
    port/${target}/include/sys
    )

set(srcs
    "apps/ping/esp_ping.c"
    "apps/ping/ping.c"
    "apps/ping/ping_sock.c"
    "apps/sntp/sntp.c"
    "lwip/src/api/api_lib.c"
    "lwip/src/api/api_msg.c"
    "lwip/src/api/err.c"
    "lwip/src/api/if_api.c"
    "lwip/src/api/netbuf.c"
    "lwip/src/api/netdb.c"
    "lwip/src/api/netifapi.c"
    "lwip/src/api/sockets.c"
    "lwip/src/api/tcpip.c"
    "lwip/src/apps/sntp/sntp.c"
    "lwip/src/apps/netbiosns/netbiosns.c"
    "lwip/src/core/def.c"
    "lwip/src/core/dns.c"
    "lwip/src/core/inet_chksum.c"
    "lwip/src/core/init.c"
    "lwip/src/core/ip.c"
    "lwip/src/core/mem.c"
    "lwip/src/core/memp.c"
    "lwip/src/core/netif.c"
    "lwip/src/core/pbuf.c"
    "lwip/src/core/raw.c"
    "lwip/src/core/stats.c"
    "lwip/src/core/sys.c"
    "lwip/src/core/tcp.c"
    "lwip/src/core/tcp_in.c"
    "lwip/src/core/tcp_out.c"
    "lwip/src/core/timeouts.c"
    "lwip/src/core/udp.c"
    "lwip/src/core/ipv4/autoip.c"
    "lwip/src/core/ipv4/dhcp.c"
    "lwip/src/core/ipv4/etharp.c"
    "lwip/src/core/ipv4/icmp.c"
    "lwip/src/core/ipv4/igmp.c"
    "lwip/src/core/ipv4/ip4.c"
    "lwip/src/core/ipv4/ip4_napt.c"
    "lwip/src/core/ipv4/ip4_addr.c"
    "lwip/src/core/ipv4/ip4_frag.c"
    "lwip/src/core/ipv6/dhcp6.c"
    "lwip/src/core/ipv6/ethip6.c"
    "lwip/src/core/ipv6/icmp6.c"
    "lwip/src/core/ipv6/inet6.c"
    "lwip/src/core/ipv6/ip6.c"
    "lwip/src/core/ipv6/ip6_addr.c"
    "lwip/src/core/ipv6/ip6_frag.c"
    "lwip/src/core/ipv6/mld6.c"
    "lwip/src/core/ipv6/nd6.c"
    "lwip/src/netif/ethernet.c"
    "lwip/src/netif/bridgeif.c"
    "lwip/src/netif/bridgeif_fdb.c"
    "lwip/src/netif/lowpan6.c"
    "lwip/src/netif/slipif.c"
    "port/${target}/vfs_lwip.c"
    "port/${target}/debug/lwip_debug.c"
    "port/${target}/freertos/sys_arch.c"
    "port/${target}/hooks/tcp_isn_default.c"
    "port/${target}/hooks/lwip_default_hooks.c"
    "port/${target}/sockets_ext.c"
    "port/${target}/if_index.c"
    "port/${target}/netif/dhcp_state.c"
    "port/${target}/netif/wlanif.c")

if(CONFIG_LWIP_PPP_SUPPORT)
    list(APPEND srcs
        "lwip/src/netif/ppp/auth.c"
        "lwip/src/netif/ppp/ccp.c"
        "lwip/src/netif/ppp/chap-md5.c"
        "lwip/src/netif/ppp/chap-new.c"
        "lwip/src/netif/ppp/chap_ms.c"
        "lwip/src/netif/ppp/demand.c"
        "lwip/src/netif/ppp/eap.c"
        "lwip/src/netif/ppp/ecp.c"
        "lwip/src/netif/ppp/eui64.c"
        "lwip/src/netif/ppp/fsm.c"
        "lwip/src/netif/ppp/ipcp.c"
        "lwip/src/netif/ppp/ipv6cp.c"
        "lwip/src/netif/ppp/lcp.c"
        "lwip/src/netif/ppp/magic.c"
        "lwip/src/netif/ppp/mppe.c"
        "lwip/src/netif/ppp/multilink.c"
        "lwip/src/netif/ppp/ppp.c"
        "lwip/src/netif/ppp/pppapi.c"
        "lwip/src/netif/ppp/pppcrypt.c"
        "lwip/src/netif/ppp/pppoe.c"
        "lwip/src/netif/ppp/pppol2tp.c"
        "lwip/src/netif/ppp/pppos.c"
        "lwip/src/netif/ppp/upap.c"
        "lwip/src/netif/ppp/utils.c"
        "lwip/src/netif/ppp/vj.c")
    if(NOT CONFIG_LWIP_USE_EXTERNAL_MBEDTLS)
        list(APPEND srcs
            "lwip/src/netif/ppp/polarssl/arc4.c"
            "lwip/src/netif/ppp/polarssl/des.c"
            "lwip/src/netif/ppp/polarssl/md4.c"
            "lwip/src/netif/ppp/polarssl/md5.c"
            "lwip/src/netif/ppp/polarssl/sha1.c")
    endif()
endif()

if(CONFIG_LWIP_DHCP_DOES_ARP_CHECK)
    list(APPEND srcs "port/${target}/acd_dhcp_check.c")
elseif(CONFIG_LWIP_DHCP_DOES_ACD_CHECK)
    list(APPEND srcs "lwip/src/core/ipv4/acd.c")
endif()

if(CONFIG_LWIP_USE_ESP_GETADDRINFO)
    list(APPEND srcs "apps/netdb/esp_netdb.c")
endif()

if(CONFIG_LWIP_DHCPS OR NOT DEFINED CONFIG_LWIP_ENABLE)
    list(APPEND srcs "apps/dhcpserver/dhcpserver.c")
endif()

if(CONFIG_ETH_ENABLED)
    list(APPEND srcs "port/${target}/netif/ethernetif.c")
endif()

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS "${include_dirs}"
                    LDFRAGMENTS linker.lf
                    REQUIRES vfs
                    PRIV_REQUIRES ${priv_requires} tcpip_adapter nvs_flash mbedtls)

# lots of LWIP source files evaluate macros that check address of stack variables
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-address)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ESP_LWIP_COMPONENT_BUILD)

if(GCC_NOT_5_2_0)
    set_source_files_properties(
        lwip/src/netif/ppp/ppp.c
        PROPERTIES COMPILE_FLAGS
        -Wno-uninitialized
        )
    set_source_files_properties(
        lwip/src/netif/ppp/pppos.c
        PROPERTIES COMPILE_FLAGS
        "-Wno-implicit-fallthrough -Wno-type-limits"
        )
endif()

# "comparison is always false due to limited range of data type" warning
# when setting CONFIG_LWIP_TCP_WND_DEFAULT to 65535
set_source_files_properties(
    lwip/src/core/tcp.c
    PROPERTIES COMPILE_FLAGS
    -Wno-type-limits
)

set_source_files_properties(
    lwip/src/core/netif.c
    lwip/src/core/ipv4/ip4_napt.c
    PROPERTIES COMPILE_FLAGS
    -Wno-unused-but-set-variable
)
