// WiFi.h — a stand-in: three networks; "home" joins with the password "pico8pico8".
#pragma once
#include "Arduino.h"
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum { WIFI_OFF = 0, WIFI_STA = 1 };
enum { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 };
struct WiFi_t {
    void mode(int) {}
    void begin(const char *ssid, const char *pass);
    int status();
    void disconnect(bool = false) { connected = false; }
    int scanNetworks() { return 3; }
    String SSID(int i) { static const char *n[] = {"home", "Cafe_Guest", "neighbour-5G"}; return n[i]; }
    int RSSI(int i) { return -45 - i * 15; }
    int encryptionType(int i) { return i == 1 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK; }
    void scanDelete() {}
    bool connected = false;
};
extern WiFi_t WiFi;
