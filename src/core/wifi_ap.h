#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "core/settings.h"

#define PORTAL_BIN "/mnt/app/app/record/portal"

// Writes the line that starts portal in the background. ip != NULL enables
// the captive portal (DNS + redirects, AP mode); NULL runs the web viewer only
// (client mode). Returns 0 on success, -1 on write error.
int wifi_write_portal_cmd(FILE *fp, const char *ip);

// All writers return 0 on success, -1 on write error or on a value that
// can't be written safely (empty SSID, line break in a passphrase).
int wifi_ap_write_start_script(FILE *fp, const wifi_t *wifi);
int wifi_ap_write_dhcp_conf(FILE *fp, const wifi_t *wifi);
int wifi_ap_write_hostapd_conf(FILE *fp, const wifi_t *wifi);
int wifi_sta_write_start_script(FILE *fp, const wifi_t *wifi);
int wifi_sta_write_wpa_conf(FILE *fp, const wifi_t *wifi);
int wifi_sta_write_resolv_conf(FILE *fp, const wifi_t *wifi);

// Limits an AP channel to 1..WIFI_RF_CHANNELS.
int wifi_rf_channel_clamp(int channel);

// Fills buf with a random hex DHCP client ID (size - 1 digits), read from
// /dev/urandom so every goggle gets its own ID. Returns 0, or -1 on failure.
int wifi_clientid_generate(char *buf, size_t size);

// True if id is the ID that every goggle generated before the RNG was seeded
// (unseeded rand()), so all of them shared one DHCP lease.
bool wifi_clientid_is_legacy(const char *id);
