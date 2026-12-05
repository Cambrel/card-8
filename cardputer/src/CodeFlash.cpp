// CodeFlash.cpp — see CodeFlash.h. Also the core's port_code_* functions.
#include "CodeFlash.h"

#include <Preferences.h>
#include <esp_partition.h>
#include <esp_spi_flash.h>

#include "Menu.h"

namespace codeflash {

namespace {

constexpr uint32_t SECTOR = 4096;
constexpr uint32_t BLOCK = 65536;                 // erased a block at a time (faster than sectors)
constexpr uint32_t MIN_SIZE = 128 * 1024;
constexpr uint32_t MAX_MAP = 1024 * 1024;         // the most we map and use
const char MAGIC[16] = "PICO8 CODE v1";           // the first bytes of a partition that is ours

const esp_partition_t *s_part;
State s_state = State::NoPartition;
bool s_declinedThisBoot;
const uint8_t *s_map;                             // where the partition is mapped
spi_flash_mmap_handle_t s_handle;
uint32_t s_size;                                  // usable size (mapped)
uint32_t s_write;                                 // next free offset
uint32_t s_erased;                                // erased up to (this cart)

const esp_partition_t *choose()
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "p8code");
    if (p && p->size >= MIN_SIZE) return p;
    const esp_partition_t *best = nullptr;
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, nullptr);
    for (; it; it = esp_partition_next(it)) {
        const esp_partition_t *c = esp_partition_get(it);
        bool fs = c->subtype == ESP_PARTITION_SUBTYPE_DATA_FAT || c->subtype == ESP_PARTITION_SUBTYPE_DATA_SPIFFS ||
                  c->subtype == 0x83;   // LittleFS
        if (fs && c->size >= MIN_SIZE && (!best || c->size > best->size)) best = c;
    }
    esp_partition_iterator_release(it);
    return best;
}

// Ours already (our header), or empty (erased): no need to ask.
bool freeToUse(const esp_partition_t *p)
{
    uint8_t head[64];
    if (esp_partition_read(p, 0, head, sizeof head) != ESP_OK) return false;
    if (!memcmp(head, MAGIC, sizeof MAGIC)) return true;
    for (uint8_t b : head) if (b != 0xFF) return false;
    return true;
}

bool claim(const esp_partition_t *p)
{
    uint8_t head[64];
    if (esp_partition_read(p, 0, head, sizeof head) == ESP_OK && !memcmp(head, MAGIC, sizeof MAGIC)) return true;
    if (esp_partition_erase_range(p, 0, SECTOR) != ESP_OK) return false;
    return esp_partition_write(p, 0, MAGIC, sizeof MAGIC) == ESP_OK;
}

}  // namespace

State prepare()
{
    end();
    s_part = choose();
    if (!s_part) return s_state = State::NoPartition;

    Preferences prefs;
    prefs.begin("pico8", true);
    String agreed = prefs.getString("codeflash", "");
    prefs.end();
    bool ours = !strcmp(s_part->label, "p8code");   // our own partition table's: never anyone else's
    if (!ours && !freeToUse(s_part) && agreed != s_part->label) {
        if (s_declinedThisBoot) return s_state = State::Declined;
        char msg[260];
        snprintf(msg, sizeof msg,
                 "Carts get much more memory when their code is kept in flash. The \"%s\" flash space (%uK) "
                 "has another app's files in it, and they would be erased. Use it?",
                 s_part->label, (unsigned)(s_part->size / 1024));
        if (!menu::confirm("Code in flash?", msg)) {
            s_declinedThisBoot = true;
            return s_state = State::Declined;
        }
        prefs.begin("pico8", false);
        prefs.putString("codeflash", s_part->label);
        prefs.end();
    }
    if (!claim(s_part)) return s_state = State::Failed;

    s_size = s_part->size < MAX_MAP ? s_part->size : MAX_MAP;
    const void *ptr = nullptr;
    if (esp_partition_mmap(s_part, 0, s_size, SPI_FLASH_MMAP_DATA, &ptr, &s_handle) != ESP_OK) {
        s_map = nullptr;
        return s_state = State::Failed;
    }
    s_map = (const uint8_t *)ptr;
    s_write = s_erased = SECTOR;                  // the first sector is the header
    return s_state = State::Ready;
}

State state() { return s_state; }
const char *partitionLabel() { return s_part ? s_part->label : ""; }

void end()
{
    if (s_map) spi_flash_munmap(s_handle);
    s_map = nullptr;
    if (s_state == State::Ready) s_state = State::NoPartition;
}

}  // namespace codeflash

// ---- p8_port.h -----------------------------------------------------------------------

using namespace codeflash;

extern "C" {

void port_code_reset(void)
{
    s_write = SECTOR;
    s_erased = SECTOR;                            // erased again as this cart's code needs it
}

const void *port_code_put(const void *data, size_t n)
{
    if (s_state != State::Ready || !s_map) return nullptr;
    uint32_t len = (uint32_t)((n + 3) & ~(size_t)3);
    if (s_write + len > s_size) return nullptr;   // full: the rest stays in RAM
    while (s_erased < s_write + len) {
        uint32_t chunk = (s_erased % BLOCK == 0 && s_erased + BLOCK <= s_size) ? BLOCK : SECTOR;
        if (esp_partition_erase_range(s_part, s_erased, chunk) != ESP_OK) return nullptr;
        s_erased += chunk;
    }
    if (esp_partition_write(s_part, s_write, data, n) != ESP_OK) return nullptr;
    const void *at = s_map + s_write;
    s_write += len;
    return at;
}

int port_code_owns(const void *p)
{
    return s_map && (const uint8_t *)p >= s_map && (const uint8_t *)p < s_map + s_size;
}

int port_code_strip(void)
{
    return s_state == State::Ready ? 0 : 1;      // no flash: drop debug info instead
}

}  // extern "C"
