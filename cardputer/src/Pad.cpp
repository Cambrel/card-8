// Pad.cpp — see Pad.h.
#include "Pad.h"

#ifndef P8_BLE_PAD

namespace pad {
bool built() { return false; }
bool wanted() { return false; }
void setWanted(bool) {}
void begin() {}
void forget() {}
bool ready() { return false; }
uint8_t held() { return 0; }
uint8_t takeMessage() { return SAY_NOTHING; }
}  // namespace pad

#else

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <strings.h>

extern "C" {
#include "hid_report.h"
}

namespace pad {

namespace {

const NimBLEUUID HID_SERVICE((uint16_t)0x1812);
const NimBLEUUID REPORT_MAP((uint16_t)0x2A4B);
const NimBLEUUID REPORT((uint16_t)0x2A4D);
const NimBLEUUID REPORT_REFERENCE((uint16_t)0x2908);

constexpr int NEAR = -82;              // dBm: a pad being paired is in the room, not the neighbours'
constexpr int TRIES = 2;               // a new one that does not work out is left alone after these

// Bluetooth is at something that could end badly (starting, connecting). Kept
// across a crash but not across switching off: if the Cardputer comes back
// from a crash with this set, Bluetooth is what it died of, and it is switched
// off so that the Cardputer is not lost to it.
constexpr uint32_t TRYING = 0x50414421;
RTC_NOINIT_ATTR uint32_t s_trying;

bool s_wanted, s_begun;
volatile bool s_ready, s_found, s_forget;
volatile uint8_t s_held, s_say;
SemaphoreHandle_t s_wake;              // the worker: something has happened
NimBLEClient *s_client;
NimBLEAddress s_target;                // the one the scan chose
NimBLEAddress s_known;                 // the pad of last time: no other is taken
bool s_haveKnown, s_saidRefused;
struct { uint8_t val[6]; uint8_t fails; } s_seen[6];   // new ones that were not it
int s_seenNext;
char s_name[20];

hid_map_t *s_map;                      // how the pad's reports read
struct { uint16_t handle; uint8_t id; } s_reports[HID_MAX_REPORTS];
volatile uint8_t s_bits[HID_MAX_REPORTS];
int s_nReports;
int s_keys = HID_KEYS_PLAIN;

void say(uint8_t what) { s_say = what; }

// The same device (however the address is labelled: a pad known to us is
// heard under its own address whichever way it was first written down).
bool same(const NimBLEAddress &a, const NimBLEAddress &b) { return memcmp(a.getVal(), b.getVal(), 6) == 0; }

void rememberKnown(const NimBLEAddress *a)
{
    Preferences p;
    p.begin("pico8", false);
    if (a) {
        p.putString("padAddr", a->toString().c_str());
        p.putUChar("padType", a->getType());
        p.putUChar("padKeys", (uint8_t)s_keys);
    } else {
        p.remove("padAddr");
        p.remove("padType");
        p.remove("padKeys");
    }
    p.end();
}

int seenAt(const NimBLEAddress &a)
{
    for (int i = 0; i < 6; i++)
        if (s_seen[i].fails && memcmp(s_seen[i].val, a.getVal(), 6) == 0) return i;
    return -1;
}

void strike(const NimBLEAddress &a, int by)
{
    int i = seenAt(a);
    if (i < 0) {
        i = s_seenNext;
        s_seenNext = (s_seenNext + 1) % 6;
        memcpy(s_seen[i].val, a.getVal(), 6);
        s_seen[i].fails = 0;
    }
    s_seen[i].fails = (uint8_t)(s_seen[i].fails + by);
}

// Every advertisement heard while looking (the Bluetooth task, core 0). The
// scan is not stopped from here: the library is still holding what it handed
// us, and stopping would take it from under it. The worker stops it.
class Scan : public NimBLEScanCallbacks {
    void heard(const NimBLEAdvertisedDevice *d, bool whole)
    {
        if (s_found || !d->isConnectable()) return;
        const NimBLEAddress a = d->getAddress();
        if (s_haveKnown) {
            if (!same(a, s_known)) return;        // (it may call us by name only, saying nothing of what it is)
        } else {
            if (!whole) return;                   // a new one: once all it says of itself is in
            // a keyboard, a joystick, a pad, or anything that says it speaks HID; not a mouse
            const uint16_t looks = d->haveAppearance() ? d->getAppearance() : 0;
            const bool hid = d->isAdvertisingService(HID_SERVICE) || looks == 0x03C1 || looks == 0x03C3 || looks == 0x03C4;
            if (!hid || looks == 0x03C2 || d->getRSSI() < NEAR) return;
            const int i = seenAt(a);
            if (i >= 0 && s_seen[i].fails >= TRIES) return;
            strlcpy(s_name, d->getName().c_str(), sizeof s_name);
        }
        s_target = a;
        s_found = true;
        xSemaphoreGive(s_wake);
    }
    void onDiscovered(const NimBLEAdvertisedDevice *d) override { heard(d, false); }   // its first words
    void onResult(const NimBLEAdvertisedDevice *d) override { heard(d, true); }        // with its answer to our asking
} s_scan;

class Link : public NimBLEClientCallbacks {
    void onDisconnect(NimBLEClient *, int) override
    {
        s_ready = false;
        s_held = 0;
        xSemaphoreGive(s_wake);
    }
} s_link;

// A report from the pad (the Bluetooth task): what is held now.
void onReport(NimBLERemoteCharacteristic *c, uint8_t *data, size_t len, bool)
{
    if (!s_ready || !s_map) return;
    const uint16_t handle = c->getHandle();
    uint8_t all = 0;
    for (int i = 0; i < s_nReports; i++) {
        if (s_reports[i].handle == handle) s_bits[i] = hid_decode(s_map, s_reports[i].id, data, len, s_keys);
        all |= s_bits[i];
    }
    s_held = all;
}

// Connected: what kind of thing it is, and its reports asked for.
enum Attached { ATTACHED, NOT_A_PAD, NO_ANSWER };
Attached attach()
{
    NimBLERemoteService *hid = s_client->getService(HID_SERVICE);
    if (!hid) return s_client->isConnected() ? NOT_A_PAD : NO_ANSWER;
    NimBLERemoteCharacteristic *mapChr = hid->getCharacteristic(REPORT_MAP);
    if (!mapChr) return NO_ANSWER;
    NimBLEAttValue desc = mapChr->readValue();
    if (!desc.size()) return NO_ANSWER;           // (not allowed to read it yet, or gone)
    if (!s_map) s_map = (hid_map_t *)malloc(sizeof(hid_map_t));
    if (!s_map) return NO_ANSWER;
    if (!hid_parse(desc.data(), desc.size(), s_map)) return NOT_A_PAD;   // a mouse, a remote...

    int wanted = 0, only = 0;                     // the reports of it that are ours; the one, if it is one
    for (int i = 0; i < s_map->n; i++)
        if (s_map->r[i].pad || s_map->r[i].keyboard) { wanted++; only = s_map->r[i].id; }

    s_nReports = 0;
    for (NimBLERemoteCharacteristic *c : hid->getCharacteristics(true)) {
        if (c->getUUID() != REPORT || !c->canNotify() || s_nReports >= HID_MAX_REPORTS) continue;
        int id = -1, type = 1;                    // which report this is, and that it comes from the pad
        if (NimBLERemoteDescriptor *ref = c->getDescriptor(REPORT_REFERENCE)) {
            NimBLEAttValue v = ref->readValue();
            if (v.size() >= 2) { id = v.data()[0]; type = v.data()[1]; }
        }
        if (id < 0) {                             // it does not say: fine when only one could be meant
            if (wanted != 1) continue;
            id = only;
        }
        if (type != 1 || !hid_wants(s_map, (uint8_t)id)) continue;
        if (c->canRead()) c->readValue();         // (some pads only send once they have been read)
        s_reports[s_nReports].handle = c->getHandle();
        s_reports[s_nReports].id = (uint8_t)id;
        s_bits[s_nReports] = 0;
        if (c->subscribe(true, onReport, true)) s_nReports++;
    }
    return s_nReports > 0 ? ATTACHED : NO_ANSWER;
}

void forgetNow()
{
    s_forget = false;
    if (s_client->isConnected()) s_client->disconnect();
    NimBLEDevice::deleteAllBonds();
    s_haveKnown = false;
    s_saidRefused = false;
    s_keys = HID_KEYS_PLAIN;
    memset(s_seen, 0, sizeof s_seen);
    rememberKnown(nullptr);
    say(SAY_NEW);
}

// Looks for the pad, connects, waits until it is gone, and again. Its own task
// (core 1, a little above the emulator): connecting waits for answers, which
// neither the Bluetooth task nor the board's may do.
void worker(void *)
{
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(&s_scan, false);
    scan->setActiveScan(true);                    // (asking: a pad's name comes in its answer)
    scan->setScanResponseTimeout(400);            // one that does not answer is taken as it is
    scan->setInterval(160);
    scan->setWindow(60);                          // listening a third of the time: Wi-Fi gets the rest
    scan->setMaxResults(0);                       // nothing kept: the callback is all
    say(SAY_SEARCHING);
    for (;;) {
        s_found = false;
        for (int waited = 0; !s_found; waited++) {
            if (s_forget) forgetNow();
            if (!scan->isScanning() || waited % 12 == 11) {   // again now and then: one heard is not told twice
                scan->stop();
                scan->start(0, false, true);
            }
            if (waited == 2) s_trying = 0;        // it has been looking for a while: Bluetooth starts
            xSemaphoreTake(s_wake, pdMS_TO_TICKS(1000));
        }
        scan->stop();
        if (s_forget) continue;

        s_trying = TRYING;
        Attached got = NO_ANSWER;
        bool refused = false;
        if (s_client->connect(s_target, true, false, true)) {
            const bool safe = s_client->secureConnection();
            if (s_client->isConnected()) got = attach();
            if (!safe && got != ATTACHED) {       // it would not pair, or no longer knows us:
                NimBLEDevice::deleteBond(s_target);   //   then what we kept of it is no good either
                refused = true;
            }
        }
        s_trying = 0;
        if (got != ATTACHED) {
            if (s_client->isConnected()) s_client->disconnect();
            if (!s_haveKnown) {                   // a new one, and not it: twice, then it is left alone
                strike(s_target, got == NOT_A_PAD ? TRIES : 1);
                if (got == NOT_A_PAD) say(SAY_NOT_A_PAD);
            } else if (refused && !s_saidRefused) {
                s_saidRefused = true;
                say(SAY_REFUSED);
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        s_saidRefused = false;
        if (!s_haveKnown) {                       // this is the pad from now on (under the address it keeps)
            const NimBLEAddress id = s_client->getConnInfo().getIdAddress();
            s_known = id.isNull() ? s_target : id;
            s_haveKnown = true;
            s_keys = strncasecmp(s_name, "SteamController", 15) == 0 ? HID_KEYS_STEAM : HID_KEYS_PLAIN;
            rememberKnown(&s_known);
        }
        s_held = 0;
        s_ready = true;
        say(SAY_READY);
        while (s_client->isConnected() && !s_forget) xSemaphoreTake(s_wake, pdMS_TO_TICKS(1000));
        s_ready = false;
        s_held = 0;
        if (!s_forget) say(SAY_LOST);
    }
}

}  // namespace

bool built() { return true; }
bool wanted() { return s_wanted; }
bool ready() { return s_ready; }
uint8_t held() { return s_ready ? s_held : 0; }

uint8_t takeMessage()
{
    const uint8_t m = s_say;
    if (m) s_say = SAY_NOTHING;
    return m;
}

void setWanted(bool on)
{
    Preferences p;
    p.begin("pico8", false);
    p.putBool("pad", on);
    p.end();
}

void forget()
{
    if (!s_begun) return;
    s_forget = true;
    xSemaphoreGive(s_wake);
}

void begin()
{
    const esp_reset_reason_t why = esp_reset_reason();
    const bool died = s_trying == TRYING && (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT
                                             || why == ESP_RST_WDT || why == ESP_RST_BROWNOUT);
    s_trying = 0;

    Preferences p;
    p.begin("pico8", false);
    s_wanted = p.getBool("pad", true);            // (who installs a -pad firmware wants a pad)
    String addr = p.getString("padAddr", "");
    const uint8_t type = p.getUChar("padType", 0);
    s_keys = p.getUChar("padKeys", HID_KEYS_PLAIN);
    if (s_wanted && died) {                       // the last start ended in Bluetooth: this one does without
        p.putBool("pad", false);
        s_wanted = false;
        say(SAY_FAILED);
    }
    p.end();
    if (!s_wanted) return;
    if (addr.length() == 17) {
        s_known = NimBLEAddress(std::string(addr.c_str()), type);
        s_haveKnown = true;
    }

    s_trying = TRYING;
    s_wake = xSemaphoreCreateBinary();
    if (s_wake && NimBLEDevice::init("Card-8")) s_client = NimBLEDevice::createClient();
    if (!s_client) {                              // no Bluetooth to be had: as if it were off
        s_trying = 0;
        s_wanted = false;
        say(SAY_FAILED);
        return;
    }
    NimBLEDevice::setSecurityAuth(true, false, false);   // paired and remembered; nothing to type or confirm
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    s_client->setClientCallbacks(&s_link, false);
    s_client->setConnectTimeout(5000);
    s_client->setConnectionParams(6, 12, 0, 300);        // a report every 7.5 to 15 ms; gone after 3 s of silence
    s_begun = true;
    xTaskCreatePinnedToCore(worker, "pad", 8192, nullptr, 2, nullptr, 1);
}

}  // namespace pad

#endif
