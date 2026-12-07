// Copy this file to "config.h" (same folder) and edit it.
// config.h is listed in .gitignore: it must never be committed.
#pragma once

// ---- Wi-Fi (2.4 GHz only ; hidden SSIDs are supported) ----
#define WIFI_SSID      "YOUR_WIFI_SSID"
#define WIFI_PASSWORD  "YOUR_WIFI_PASSWORD"

// ---- Location (decimal degrees) ----
// Example : Paris. Any coordinates accepted by Open-Meteo work.
#define LATITUDE   48.8566
#define LONGITUDE   2.3522

// ---- Time zone (POSIX TZ string) used for the scheduled wake-up ----
// Europe/Paris : "CET-1CEST,M3.5.0,M10.5.0/3"
// Europe/London: "GMT0BST,M3.5.0/1,M10.5.0"
// US Eastern   : "EST5EDT,M3.2.0,M11.1.0"
#define TZ_INFO "CET-1CEST,M3.5.0,M10.5.0/3"

// ---- Schedule ----
#define WAKE_HOUR      6      // daily wake-up time (local)
#define WAKE_MIN       30
#define DEFAULT_START  7      // scheduled wake-up shows the DEFAULT_START .. +2 h window

// ---- Thresholds ----
#define RAIN_THR       30     // % : red cell in the day bar, red unit when >= threshold
#define DRY_LOW        15     // % : below this, the window is classified as dry
#define ALERT_RED_TEXT 1      // 1 = unit in red on strong alerts, 0 = always black

// ---- Debug ----
#define DEBUG_NO_SLEEP 0      // 1 = stay awake (read the serial monitor at 115200 baud)
