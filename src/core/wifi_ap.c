#include "wifi_ap.h"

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
