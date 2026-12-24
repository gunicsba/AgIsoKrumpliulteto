#include "storage.hpp"

#include "nvs.h"
#include "nvs_flash.h"

#include <cstdio>

namespace storage {
namespace {
constexpr const char *NAMESPACE = "krumpli";   // the seeder firmware uses "seeder", they do not disturb each other

struct Key {
    char name[8];
    explicit Key(std::uint16_t id) { std::snprintf(name, sizeof(name), "s%u", static_cast<unsigned>(id)); }
};
} // namespace

bool init() {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) return false;
        e = nvs_flash_init();
    }
    return e == ESP_OK;
}

void load(krumpli::Settings &settings) {
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;   // nothing saved yet
    for (const auto &def : krumpli::SETTINGS) {
        std::uint32_t v = 0;
        if (nvs_get_u32(h, Key(def.id).name, &v) == ESP_OK) settings.set(def.id, v);
    }
    nvs_close(h);
}

bool save(const krumpli::Settings &settings) {
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = true;
    for (const auto &def : krumpli::SETTINGS)   // NVS skips the write if the value did not change
        ok &= nvs_set_u32(h, Key(def.id).name, settings.get(def.id)) == ESP_OK;
    ok &= nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

} // namespace storage
