#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/wifi_ap.h"

static char *render(int (*fn)(FILE *, const wifi_t *), const wifi_t *w) {
    char *buf = NULL;
    size_t len = 0;
    FILE *fp = open_memstream(&buf, &len);
    assert(fp);
    assert(fn(fp, w) == 0);
    fclose(fp);
    return buf;
}

int main(void) {
    wifi_t w;
    memset(&w, 0, sizeof(w));
    strcpy(w.ip_addr, "192.168.2.122");
    strcpy(w.netmask, "255.255.255.0");
    strcpy(w.gateway, "192.168.2.1");

    char *s = render(wifi_ap_write_start_script, &w);
    assert(strstr(s, "#!/bin/sh\n") == s);
    assert(strstr(s, "insmod /mnt/app/ko/xradio_mac.ko\ninsmod /mnt/app/ko/xradio_core.ko\ninsmod /mnt/app/ko/xradio_wlan.ko\n"));
    assert(strstr(s, "ifconfig wlan0 '192.168.2.122' netmask '255.255.255.0' up\n"));
    assert(strstr(s, "hostapd /tmp/hostapd.conf&\nudhcpd /tmp/udhcpd.conf&\n"));
    assert(!strstr(s, "route add"));
    const char *rtsp = strstr(s, "/mnt/app/app/record/rtspLive > /tmp/rtspLive.log 2>&1 &\n");
    const char *portal = strstr(s, "/mnt/app/app/record/portal -i '192.168.2.122' > /tmp/portal.log 2>&1 &\n");
    assert(rtsp && portal && rtsp < portal);
    free(s);

    strcpy(w.ip_addr, "1.2.3.4'x");
    s = render(wifi_ap_write_start_script, &w);
    assert(strstr(s, "-i '1.2.3.4'\\''x'"));
    free(s);

    // Client mode: web server only, no captive-portal IP.
    char *buf = NULL;
    size_t blen = 0;
    FILE *fp = open_memstream(&buf, &blen);
    assert(fp);
    assert(wifi_write_portal_cmd(fp, NULL) == 0);
    fclose(fp);
    assert(strcmp(buf, "/mnt/app/app/record/portal > /tmp/portal.log 2>&1 &\n") == 0);
    free(buf);

    strcpy(w.ip_addr, "192.168.2.122");
    char *d = render(wifi_ap_write_dhcp_conf, &w);
    assert(strstr(d, "start\t192.168.2.100\n"));
    assert(strstr(d, "end\t192.168.2.254\n"));
    assert(strstr(d, "opt\tdns\t192.168.2.122\n"));
    assert(strstr(d, "opt\trouter\t192.168.2.122\n"));
    assert(strstr(d, "option\tsubnet\t255.255.255.0\n"));
    assert(!strstr(d, "0.0.0.0"));
    free(d);

    // DHCP client IDs: the old generator used rand() without a seed, so every
    // goggle produced the same ID and got the same DHCP lease.
    char legacy[WIFI_CLIENTID_MAX];
    srand(1);
    for (int i = 0; i < WIFI_CLIENTID_MAX; i++)
        legacy[i] = "0123456789ABCDEF"[rand() % 16];
    legacy[WIFI_CLIENTID_MAX - 1] = '\0';
    assert(wifi_clientid_is_legacy(legacy));
    assert(!wifi_clientid_is_legacy("0123456789ABCD"));
    assert(!wifi_clientid_is_legacy(""));

    char a[WIFI_CLIENTID_MAX], b[WIFI_CLIENTID_MAX];
    assert(wifi_clientid_generate(a, sizeof(a)) == 0);
    assert(wifi_clientid_generate(b, sizeof(b)) == 0);
    assert(strlen(a) == WIFI_CLIENTID_MAX - 1);
    assert(strspn(a, "0123456789ABCDEF") == strlen(a));
    assert(strcmp(a, b) != 0);
    assert(strcmp(a, legacy) != 0);

    // Client start script: power save off, static IP keeps its netmask.
    memset(&w, 0, sizeof(w));
    strcpy(w.ssid[WIFI_MODE_AP], "HDZero");
    strcpy(w.ip_addr, "10.1.2.3");
    strcpy(w.netmask, "255.255.255.0");
    strcpy(w.gateway, "10.1.2.1");
    w.dhcp = false;
    s = render(wifi_sta_write_start_script, &w);
    assert(strstr(s, "/sys/kernel/debug/ieee80211/phy*/xradio/ps_disable"));
    assert(strstr(s, "ifconfig wlan0 '10.1.2.3' netmask '255.255.255.0'\nroute add default gw '10.1.2.1'\n"));
    assert(!strstr(s, "udhcpc"));
    assert(strstr(s, "/mnt/app/app/record/portal > /tmp/portal.log 2>&1 &\n"));
    free(s);
    w.dhcp = true;
    strcpy(w.clientid, "ABC");
    s = render(wifi_sta_write_start_script, &w);
    assert(strstr(s, "udhcpc -x hostname:'HDZero' -x 0x3d:'ABC' -r '10.1.2.3' -i wlan0 -b&\n"));
    assert(!strstr(s, "route add"));
    // power save is turned off after the modules load
    assert(strstr(s, "xradio_wlan.ko") < strstr(s, "ps_disable"));
    free(s);

    // hostapd: WPA2-CCMP only, SSID in hex, channel clamped.
    memset(&w, 0, sizeof(w));
    strcpy(w.ssid[WIFI_MODE_AP], "Hi\"\n");
    strcpy(w.passwd[WIFI_MODE_AP], "divimath");
    w.rf_channel = 14;
    s = render(wifi_ap_write_hostapd_conf, &w);
    assert(strstr(s, "ssid2=4869220a\n"));
    assert(!strstr(s, "\nssid="));
    assert(strstr(s, "wpa=2\n"));
    assert(!strstr(s, "TKIP"));
    assert(strstr(s, "rsn_pairwise=CCMP\n"));
    assert(strstr(s, "ctrl_interface=/var/run/hostapd\n"));
    assert(strstr(s, "channel=11\n"));
    assert(!strstr(s, "country_code"));
    free(s);
    strcpy(w.country, "PL");
    w.rf_channel = 0;
    s = render(wifi_ap_write_hostapd_conf, &w);
    assert(strstr(s, "country_code=PL\nieee80211d=1\n"));
    assert(strstr(s, "channel=1\n"));
    free(s);
    strcpy(w.country, "p1");
    s = render(wifi_ap_write_hostapd_conf, &w);
    assert(!strstr(s, "country_code"));
    free(s);

    // Values that would break out of their config line are refused.
    char *junk = NULL;
    size_t jlen = 0;
    fp = open_memstream(&junk, &jlen);
    strcpy(w.passwd[WIFI_MODE_AP], "pass\nwpa=0");
    assert(wifi_ap_write_hostapd_conf(fp, &w) == -1);
    strcpy(w.passwd[WIFI_MODE_AP], "divimath");
    w.ssid[WIFI_MODE_AP][0] = '\0';
    assert(wifi_ap_write_hostapd_conf(fp, &w) == -1);
    strcpy(w.ssid[WIFI_MODE_STA], "net");
    strcpy(w.passwd[WIFI_MODE_STA], "a\rb");
    assert(wifi_sta_write_wpa_conf(fp, &w) == -1);
    strcpy(w.dns, "1.1.1.1\noptions x");
    assert(wifi_sta_write_resolv_conf(fp, &w) == -1);
    fclose(fp);
    free(junk);

    // wpa_supplicant: hex SSID, quotes in the passphrase kept.
    memset(&w, 0, sizeof(w));
    strcpy(w.ssid[WIFI_MODE_STA], "My \"Net\"");
    strcpy(w.passwd[WIFI_MODE_STA], "pa\"ss'word");
    s = render(wifi_sta_write_wpa_conf, &w);
    assert(strstr(s, "network={\nssid=4d7920224e657422\npsk=\"pa\"ss'word\"\n}\n"));
    assert(!strstr(s, "country="));
    free(s);
    strcpy(w.country, "DE");
    s = render(wifi_sta_write_wpa_conf, &w);
    assert(strstr(s, "country=DE\n"));
    free(s);

    strcpy(w.dns, "9.9.9.9");
    s = render(wifi_sta_write_resolv_conf, &w);
    assert(strcmp(s, "nameserver 9.9.9.9\n") == 0);
    free(s);

    assert(wifi_rf_channel_clamp(-3) == 1);
    assert(wifi_rf_channel_clamp(6) == 6);
    assert(wifi_rf_channel_clamp(13) == WIFI_RF_CHANNELS);

    puts("PASS");
    return 0;
}
