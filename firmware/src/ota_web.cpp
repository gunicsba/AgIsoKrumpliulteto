#include "ota_web.hpp"

#include "esp_app_format.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ota_web {
namespace {
constexpr const char *TAG = "OTA";
std::atomic<bool> updating{false}, is_moving{false}, is_motor_off{true};
std::mutex status_lock;
std::string status_text;

const char PAGE[] = R"html(<!doctype html><html lang="hu"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Krumpliültető</title>
<style>body{font:18px sans-serif;max-width:34em;margin:1em auto;padding:0 1em}pre{background:#eee;padding:.7em;white-space:pre-wrap}
button,input{font:inherit;margin:.4em 0}button{padding:.6em 1.2em}progress{width:100%}</style>
<h1>Krumpliültető</h1><pre id="s">...</pre><h2>Firmware frissítés</h2>
<p>A <b>firmware.bin</b> fájlt válaszd. Frissítés közben a motor nem indítható.</p>
<input type="file" id="f" accept=".bin"><br><button id="b">Feltöltés</button><br><progress id="p" max="1" value="0"></progress><p id="m"></p>
<script>
const $=i=>document.getElementById(i);
async function poll(){try{$('s').textContent=await(await fetch('/status')).text()}catch(e){$('s').textContent='Nincs kapcsolat'}}
let t=setInterval(poll,1000);poll();
$('b').onclick=()=>{const f=$('f').files[0];if(!f)return;clearInterval(t);$('b').disabled=true;$('m').textContent='Feltöltés...';
const x=new XMLHttpRequest();x.open('POST','/ota');x.setRequestHeader('X-Krumpli-OTA','1');
x.upload.onprogress=e=>$('p').value=e.loaded/e.total;
const end=s=>{$('m').textContent=s;$('b').disabled=false;t=setInterval(poll,1000)};
x.onload=()=>end(x.responseText);x.onerror=()=>end('Megszakadt a kapcsolat');x.send(f)};
</script></html>)html";

esp_err_t get_page(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

esp_err_t get_status(httpd_req_t *req) {
    std::string s;
    {
        std::lock_guard<std::mutex> g(status_lock);
        s = status_text;
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_send(req, s.c_str(), s.size());
}

esp_err_t reply(httpd_req_t *req, const char *status, const char *text) {
    ESP_LOGW(TAG, "%s", text);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, text);
    return status[0] == '2' ? ESP_OK : ESP_FAIL;   // ESP_FAIL closes the socket, the rest of the body is dropped
}

/// Writes the request body to the partition; nullptr on success, else the error text.
const char *receive(httpd_req_t *req, const esp_partition_t *target) {
    static char buffer[2048];
    int left = req->content_len, timeouts = 0;
    std::size_t have = 0;
    esp_ota_handle_t handle = 0;
    bool begun = false;
    while (left > 0) {
        // the first 36 bytes together, they tell whether this is an application image
        const int n = httpd_req_recv(req, buffer + have, std::min<int>(sizeof(buffer) - have, left));
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
        if (n <= 0) {
            if (begun) esp_ota_abort(handle);
            return "Megszakadt a feltöltés, a régi firmware marad";
        }
        timeouts = 0;
        left -= n;
        have += n;
        if (!begun) {
            if (have < 36 && left > 0) continue;
            const std::uint32_t magic = ESP_APP_DESC_MAGIC_WORD;
            if (have < 36 || buffer[0] != static_cast<char>(ESP_IMAGE_HEADER_MAGIC) || std::memcmp(buffer + 32, &magic, 4) != 0)
                return "Ez nem OTA firmware fájl (a teljes, 0x0-ra való kép ide nem jó)";
            if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) return "Az OTA nem indítható";
            begun = true;
        }
        if (esp_ota_write(handle, buffer, have) != ESP_OK) {
            esp_ota_abort(handle);
            return "Flash írási hiba, a régi firmware marad";
        }
        have = 0;
    }
    if (!begun || esp_ota_end(handle) != ESP_OK) return "Hibás firmware fájl, a régi firmware marad";
    if (esp_ota_set_boot_partition(target) != ESP_OK) return "Nem lehet átváltani az új firmware-re";
    return nullptr;
}

void restart_task(void *) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
}

esp_err_t post_ota(httpd_req_t *req) {
    // the header keeps other web pages from posting here through the phone's browser
    if (httpd_req_get_hdr_value_len(req, "X-Krumpli-OTA") == 0) return reply(req, "403 Forbidden", "Hiányzó fejléc");
    if (is_moving) return reply(req, "409 Conflict", "Frissítés csak álló gépnél");
    const esp_partition_t *target = esp_ota_get_next_update_partition(nullptr);
    if (!target || req->content_len > target->size) return reply(req, "400 Bad Request", "Rossz fájlméret");

    updating = true;   // from here the control loop keeps the motor off
    is_motor_off = false;
    for (int i = 0; i < 50 && !is_motor_off; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    const char *error = is_motor_off ? receive(req, target) : "A motor nem állt le";
    if (error) {
        updating = false;
        return reply(req, "400 Bad Request", error);
    }
    const esp_err_t e = reply(req, "200 OK", "Kész, újraindul. Pár másodperc múlva csatlakozz újra a WiFi-re.");
    if (xTaskCreate(restart_task, "restart", 2048, nullptr, 5, nullptr) != pdPASS) esp_restart();
    return e;
}

bool start_wifi() {
    if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK || !esp_netif_create_default_wifi_ap())
        return false;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK) return false;
    std::uint8_t mac[6]{};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    wifi_config_t c{};
    c.ap.ssid_len = std::snprintf(reinterpret_cast<char *>(c.ap.ssid), sizeof(c.ap.ssid), "KRUMPLI-%02X%02X", mac[4], mac[5]);
    std::snprintf(reinterpret_cast<char *>(c.ap.password), sizeof(c.ap.password), "%s", KRUMPLI_WIFI_PASSWORD);
    c.ap.channel = 6;
    c.ap.max_connection = 3;
    c.ap.authmode = WIFI_AUTH_WPA2_PSK;
    const bool ok = esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK && esp_wifi_set_mode(WIFI_MODE_AP) == ESP_OK &&
                    esp_wifi_set_config(WIFI_IF_AP, &c) == ESP_OK && esp_wifi_start() == ESP_OK;
    if (ok) ESP_LOGI(TAG, "WiFi: %s, http://192.168.4.1", reinterpret_cast<const char *>(c.ap.ssid));
    return ok;
}
} // namespace

bool start() {
    if (!start_wifi()) return false;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.recv_wait_timeout = 10;
    cfg.lru_purge_enable = true;
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &cfg) != ESP_OK) return false;
    const httpd_uri_t routes[] = {{"/", HTTP_GET, get_page, nullptr},
                                  {"/status", HTTP_GET, get_status, nullptr},
                                  {"/ota", HTTP_POST, post_ota, nullptr}};
    for (const auto &r : routes)
        if (httpd_register_uri_handler(server, &r) != ESP_OK) return false;
    return true;
}

bool busy() { return updating; }

void report(bool moving, bool motor_off, const std::string &status) {
    is_moving = moving;
    is_motor_off = motor_off;
    std::lock_guard<std::mutex> g(status_lock);
    status_text = status;
}

void confirm_running_firmware() {
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)
        ESP_LOGI(TAG, "New firmware confirmed: %s", esp_err_to_name(esp_ota_mark_app_valid_cancel_rollback()));
}

} // namespace ota_web
