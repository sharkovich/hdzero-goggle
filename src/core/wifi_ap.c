#include "wifi_ap.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "util/strings.h"

int wifi_ap_write_start_script(FILE *fp, const wifi_t *wifi) {
    fprintf(fp, "#!/bin/sh\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_mac.ko\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_core.ko\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_wlan.ko\n");
    fprintf(fp, "ifconfig wlan0 ");
    str_write_shell_arg(fp, wifi->ip_addr);
    fprintf(fp, " netmask ");
    str_write_shell_arg(fp, wifi->netmask);
    fprintf(fp, " up\n");
    fprintf(fp, "hostapd /tmp/hostapd.conf&\n");
    fprintf(fp, "udhcpd /tmp/udhcpd.conf&\n");
    fprintf(fp, "/mnt/app/app/record/rtspLive > /tmp/rtspLive.log 2>&1 &\n");
    return wifi_write_portal_cmd(fp, wifi->ip_addr);
}

// Client power save adds 30-130 ms of latency per packet on the XR819 and
// makes links at range drop. The driver only exposes the switch in debugfs,
// and the phy index grows each time the modules are reloaded.
static void wifi_write_ps_disable(FILE *fp) {
    fprintf(fp, "[ -d /sys/kernel/debug/ieee80211 ] || mount -t debugfs none /sys/kernel/debug\n");
    fprintf(fp, "for f in /sys/kernel/debug/ieee80211/phy*/xradio/ps_disable; do [ -e \"$f\" ] && echo 1 > \"$f\"; done\n");
}

int wifi_sta_write_start_script(FILE *fp, const wifi_t *wifi) {
    fprintf(fp, "#!/bin/sh\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_mac.ko\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_core.ko\n");
    fprintf(fp, "insmod /mnt/app/ko/xradio_wlan.ko\n");
    fprintf(fp, "ifconfig wlan0 up\n");
    wifi_write_ps_disable(fp);

    if (wifi->dhcp) {
        fprintf(fp, "udhcpc -x hostname:");
        str_write_shell_arg(fp, wifi->ssid[WIFI_MODE_AP]);
        if (wifi->clientid[0]) {
            fprintf(fp, " -x 0x3d:");
            str_write_shell_arg(fp, wifi->clientid);
        }
        fprintf(fp, " -r ");
        str_write_shell_arg(fp, wifi->ip_addr);
        fprintf(fp, " -i wlan0 -b&\n");
    }

    fprintf(fp, "mkdir /var/log\n");
    fprintf(fp, "wpa_supplicant -Dnl80211 -iwlan0 -c/tmp/wpa_supplicant.conf&\n");

    if (!wifi->dhcp) {
        fprintf(fp, "ifconfig wlan0 ");
        str_write_shell_arg(fp, wifi->ip_addr);
        fprintf(fp, " netmask ");
        str_write_shell_arg(fp, wifi->netmask);
        fprintf(fp, "\nroute add default gw ");
        str_write_shell_arg(fp, wifi->gateway);
        fprintf(fp, "\n");
    }

    fprintf(fp, "/mnt/app/app/record/rtspLive > /tmp/rtspLive.log 2>&1 &\n");
    return wifi_write_portal_cmd(fp, NULL); // web viewer only, no captive portal
}

int wifi_write_portal_cmd(FILE *fp, const char *ip) {
    fprintf(fp, PORTAL_BIN);
    if (ip) {
        fprintf(fp, " -i ");
        str_write_shell_arg(fp, ip);
    }
    fprintf(fp, " > /tmp/portal.log 2>&1 &\n");
    return ferror(fp) ? -1 : 0;
}

int wifi_ap_write_dhcp_conf(FILE *fp, const wifi_t *wifi) {
    int ip[4] = {0, 0, 0, 0};
    sscanf(wifi->ip_addr, "%d.%d.%d.%d", &ip[3], &ip[2], &ip[1], &ip[0]);
    fprintf(fp, "start\t%d.%d.%d.100\n", ip[3], ip[2], ip[1]);
    fprintf(fp, "end\t%d.%d.%d.254\n", ip[3], ip[2], ip[1]);
    fprintf(fp, "interface\twlan0\n");
    fprintf(fp, "opt\tdns\t%s\n", wifi->ip_addr);
    fprintf(fp, "option\tsubnet\t%s\n", wifi->netmask);
    fprintf(fp, "opt\trouter\t%s\n", wifi->ip_addr);
    fprintf(fp, "option\tdomain\tlocal\n");
    fprintf(fp, "option\tlease\t864000\n");
    return ferror(fp) ? -1 : 0;
}

static const char CLIENTID_HEX[] = "0123456789ABCDEF";

int wifi_clientid_generate(char *buf, size_t size) {
    if (size == 0)
        return -1;
    FILE *fp = fopen("/dev/urandom", "rb");
    if (!fp)
        return -1;
    unsigned char raw[WIFI_CLIENTID_MAX];
    size_t n = size - 1 < sizeof(raw) ? size - 1 : sizeof(raw);
    size_t got = fread(raw, 1, n, fp);
    fclose(fp);
    if (got != n)
        return -1;
    for (size_t i = 0; i < n; i++)
        buf[i] = CLIENTID_HEX[raw[i] % 16];
    buf[n] = '\0';
    return 0;
}

bool wifi_clientid_is_legacy(const char *id) {
    // Replays the old generator: rand() with the default seed of 1.
    char legacy[WIFI_CLIENTID_MAX];
    srand(1);
    for (int i = 0; i < WIFI_CLIENTID_MAX; i++)
        legacy[i] = CLIENTID_HEX[rand() % 16];
    legacy[WIFI_CLIENTID_MAX - 1] = '\0';
    return strcmp(id, legacy) == 0;
}

static bool has_line_break(const char *s) {
    return strpbrk(s, "\r\n") != NULL;
}

static bool country_is_valid(const char *cc) {
    return isupper((unsigned char)cc[0]) && isupper((unsigned char)cc[1]) && cc[2] == '\0';
}

static void write_hex(FILE *fp, const char *s) {
    for (; *s; s++)
        fprintf(fp, "%02x", (unsigned char)*s);
}

int wifi_rf_channel_clamp(int channel) {
    if (channel < 1)
        return 1;
    if (channel > WIFI_RF_CHANNELS)
        return WIFI_RF_CHANNELS;
    return channel;
}

int wifi_ap_write_hostapd_conf(FILE *fp, const wifi_t *wifi) {
    const char *ssid = wifi->ssid[WIFI_MODE_AP];
    const char *pass = wifi->passwd[WIFI_MODE_AP];
    if (!ssid[0] || has_line_break(pass))
        return -1;

    fprintf(fp, "interface=wlan0\n");
    fprintf(fp, "driver=nl80211\n");
    fprintf(fp, "ctrl_interface=/var/run/hostapd\n");
    // Hex form: any byte in the SSID is safe.
    fprintf(fp, "ssid2=");
    write_hex(fp, ssid);
    fprintf(fp, "\n");
    if (country_is_valid(wifi->country)) {
        fprintf(fp, "country_code=%s\n", wifi->country);
        fprintf(fp, "ieee80211d=1\n");
    }
    fprintf(fp, "channel=%d\n", wifi_rf_channel_clamp(wifi->rf_channel));
    fprintf(fp, "hw_mode=g\n");
    fprintf(fp, "ieee80211n=1\n");
    fprintf(fp, "wmm_enabled=1\n");
    fprintf(fp, "ignore_broadcast_ssid=0\n");
    fprintf(fp, "auth_algs=1\n");
    // WPA2-CCMP only: mixed WPA/TKIP forced a TKIP group cipher and made
    // clients warn about weak security.
    fprintf(fp, "wpa=2\n");
    fprintf(fp, "wpa_passphrase=%s\n", pass);
    fprintf(fp, "wpa_key_mgmt=WPA-PSK\n");
    fprintf(fp, "rsn_pairwise=CCMP\n");
    return ferror(fp) ? -1 : 0;
}

int wifi_sta_write_wpa_conf(FILE *fp, const wifi_t *wifi) {
    const char *ssid = wifi->ssid[WIFI_MODE_STA];
    const char *pass = wifi->passwd[WIFI_MODE_STA];
    if (!ssid[0] || has_line_break(pass))
        return -1;

    fprintf(fp, "ctrl_interface=/var/log/wpa_supplicant\n");
    fprintf(fp, "update_config=1\n");
    if (country_is_valid(wifi->country))
        fprintf(fp, "country=%s\n", wifi->country);
    fprintf(fp, "network={\n");
    // Unquoted hex SSID: quotes or other bytes in the name can't break it.
    fprintf(fp, "ssid=");
    write_hex(fp, ssid);
    fprintf(fp, "\n");
    // wpa_supplicant reads a quoted string up to its last quote, so quotes
    // inside the passphrase are fine; only a line break would end it.
    fprintf(fp, "psk=\"%s\"\n", pass);
    fprintf(fp, "}\n");
    return ferror(fp) ? -1 : 0;
}

int wifi_sta_write_resolv_conf(FILE *fp, const wifi_t *wifi) {
    if (has_line_break(wifi->dns))
        return -1;
    fprintf(fp, "nameserver %s\n", wifi->dns);
    return ferror(fp) ? -1 : 0;
}
