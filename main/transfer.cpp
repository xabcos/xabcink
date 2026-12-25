#include "transfer.h"
#include "inbox.h"
#include "matrix.h"
#include "access.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_http_server.h"
#include "esp_random.h"
#include "bootloader_random.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include <atomic>
#include <cstring>
#include <sys/stat.h>
extern const char webpage[] asm("_binary_send_html_start");
namespace transfer {
namespace {
constexpr auto tag = "send";
httpd_handle_t server;
esp_netif_t* net;
bool initialized, started, stackReady;
std::atomic<bool> stopping, busy, activity;
std::atomic<unsigned> received, removed;
Access access;
uint32_t displayed;
uint8_t peer[6];
// Only events for the current station can end its session. The driver
// may also report a disconnection for a different, rejected station.
void onStation(void*, esp_event_base_t, int32_t event, void* detail) {
    if (event == WIFI_EVENT_AP_STACONNECTED && detail)
        access.joined(static_cast<wifi_event_ap_staconnected_t*>(detail)->mac);
    else if (event == WIFI_EVENT_AP_STADISCONNECTED && detail)
        access.departed(static_cast<wifi_event_ap_stadisconnected_t*>(detail)->mac);
    else if (event == WIFI_EVENT_AP_STOP ||
             ((event == WIFI_EVENT_AP_STACONNECTED || event == WIFI_EVENT_AP_STADISCONNECTED) &&
              !detail))
        access.disconnected();
}
bool sameStation() {
    wifi_sta_list_t list{};
    return esp_wifi_ap_get_sta_list(&list) == ESP_OK && list.num == 1 &&
           !memcmp(peer, list.sta[0].mac, sizeof peer);
}
bool permitted() { return !stopping.load() && access.authorized(); }
// Only the single HTTP worker reads and changes the current list. Buttons
// from an earlier list must never address a different book at the same index.
// A fresh list revision invalidates every old delete button in constant space.
inbox::Target target;
uint32_t revision[2];
void invalidate() {
    revision[0] = esp_random();
    revision[1] = esp_random();
}
using Ticket = char[33];
void ticket(unsigned slot, Ticket& out) {
    snprintf(out, sizeof out, "%08x%08x%08x%08x", slot,
             unsigned((*target.library)[slot].pos.identity), unsigned(revision[0]), unsigned(revision[1]));
}
TransferInfo info;
bool local(httpd_req_t* req) {
    char host[32];
    return permitted() && sameStation() &&
           httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) == ESP_OK &&
           (!strcmp(host, "192.168.4.1") || !strcmp(host, "192.168.4.1:80"));
}
esp_err_t reply(httpd_req_t* req, const char* status, const char* message, bool html = false) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, html ? "text/html; charset=utf-8" : "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (html)
        httpd_resp_set_hdr(req, "Content-Security-Policy",
                           "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                           "connect-src 'self'; frame-ancestors 'none'; base-uri 'none'");
    auto result = httpd_resp_sendstr(req, message);
    // Header-level rejections may still have an unbounded request body.
    return (!strncmp(status, "400", 3) || !strncmp(status, "403", 3))
               ? ESP_FAIL
               : result;
}
esp_err_t home(httpd_req_t* req) {
    if (!local(req))
        return reply(req, "403 Forbidden", "请从阅读器扫码打开");
    activity = true;
    return reply(req, "200 OK", webpage, true);
}
int receive(void* ctx, uint8_t* buf, size_t len) {
    // Allow a phone to stall briefly. Exit remains responsive between waits.
    for (int tries = 0; tries < 4 && permitted(); tries++) {
        int got = httpd_req_recv(static_cast<httpd_req_t*>(ctx), reinterpret_cast<char*>(buf), len);
        if (!permitted())
            return -1;
        if (got != HTTPD_SOCK_ERR_TIMEOUT)
            return got;
    }
    return -1;
}
esp_err_t upload(httpd_req_t* req) {
    char name[3 * inbox::nameBytes], type[48];
    if (!local(req) || httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof type) != ESP_OK ||
        strcmp(type, "application/epub+zip") ||
        httpd_req_get_hdr_value_str(req, "X-Book-Name", name, sizeof name) != ESP_OK)
        return reply(req, "400 Bad Request", "请重新选择 EPUB");
    if (!req->content_len)
        return reply(req, "400 Bad Request", "请选择 EPUB 文件");
    busy = true;
    auto result = inbox::upload(target, name, req->content_len, esp_random(), receive, req);
    using books::Status;
    // Do not reset the browser's connection while it is still writing a duplicate
    // or an invalid file. IDF returns zero at the declared end of this request.
    if (result == Status::Ok) {
        invalidate();
        received++;
    } else if (result != Status::Interrupted) {
        int more;
        do {
            more = receive(req, target.chunk, inbox::chunkBytes);
        } while (more > 0);
        if (more < 0)
            result = Status::Interrupted;
    }
    activity = true;
    busy = false;
    ESP_LOGI(tag, "import %u bytes, status %d, total %u, stack %u", unsigned(req->content_len),
             int(result), received.load(), unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    switch (result) {
    case Status::Ok:
        return reply(req, "201 Created", "已加入书架");
    case Status::Invalid:
        return reply(req, "422 Invalid", "请检查书名和 EPUB 正文");
    case Status::Full:
        return reply(req, "507 Full", "暂时没有足够的内存");
    case Status::Duplicate:
        return reply(req, "409 Conflict", "书籍或文件名已存在");
    case Status::Interrupted:
        return ESP_FAIL;
    default:
        return reply(req, "500 Storage", "无法写入 SD 卡");
    }
}
esp_err_t listBooks(httpd_req_t* req) {
    char purpose[16];
    if (!local(req) || req->content_len ||
        httpd_req_get_hdr_value_str(req, "X-XABC", purpose, sizeof purpose) != ESP_OK ||
        strcmp(purpose, "books"))
        return reply(req, "403 Forbidden", "请刷新传书页");
    activity = true;
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (httpd_resp_sendstr_chunk(req, "[") != ESP_OK)
        return ESP_FAIL;
    auto out = reinterpret_cast<char*>(target.chunk);
    for (unsigned i = 0; i < target.library->count; i++) {
        Ticket id;
        ticket(i, id);
        if (!permitted() || !target.library->describe(i, id, out + 1, inbox::chunkBytes - 1))
            return ESP_FAIL;
        out[0] = ',';
        if (httpd_resp_sendstr_chunk(req, out + (i ? 0 : 1)) != ESP_OK)
            return ESP_FAIL;
    }
    if (httpd_resp_sendstr_chunk(req, "]") != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}
esp_err_t deleteBook(httpd_req_t* req) {
    Ticket token, expected;
    if (!local(req) || req->content_len ||
        httpd_req_get_hdr_value_str(req, "X-XABC-Confirm", token, sizeof token) != ESP_OK || !token[0])
        return reply(req, "400 Bad Request", "请重新确认书籍");
    unsigned i = 0;
    if (strlen(token) != sizeof(Ticket) - 1 || sscanf(token, "%8x", &i) != 1 ||
        i >= target.library->count || (ticket(i, expected), strcmp(expected, token)))
        return reply(req, "409 Conflict", "书架已更新，请重新选择");
    if (!permitted())
        return ESP_FAIL;
    busy = true;
    auto result = target.library->erase(i, (*target.library)[i].pos.identity);
    invalidate();
    if (result == books::Status::Ok)
        removed++;
    activity = true;
    busy = false;
    ESP_LOGI(tag, "delete status %d, remaining %u", int(result), unsigned(target.library->count));
    if (result == books::Status::Ok)
        return reply(req, "200 OK", "已从 SD 卡删除");
    if (result == books::Status::Changed)
        return reply(req, "409 Conflict", "原文件已变化，请重新启动阅读器");
    return reply(req, "500 Storage", "没有删除，请检查 SD 卡");
}
bool route(const char* path, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*)) {
    httpd_uri_t item{};
    item.uri = path;
    item.method = method;
    item.handler = handler;
    return httpd_register_uri_handler(server, &item) == ESP_OK;
}
bool setup() {
    if (!stackReady) {
        if (nvs_flash_init() != ESP_OK || esp_netif_init() != ESP_OK)
            return false;
        auto e = esp_event_loop_create_default();
        if (e != ESP_OK && e != ESP_ERR_INVALID_STATE)
            return false;
        if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onStation, nullptr) != ESP_OK)
            return false;
        stackReady = true;
    }
    uint8_t suffix[3];
    bootloader_random_enable();
    esp_fill_random(suffix, sizeof suffix);
    bootloader_random_disable();
    snprintf(info.ssid, sizeof info.ssid, "XABC-%02X%02X%02X", suffix[0], suffix[1], suffix[2]);
    if (!encode(info, Join))
        return false;
    net = esp_netif_create_default_wifi_ap();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = false;
    if (!net || esp_wifi_init(&cfg) != ESP_OK)
        return false;
    initialized = true;
    wifi_config_t ap{};
    strcpy((char*)ap.ap.ssid, info.ssid);
    ap.ap.channel = 6;
    ap.ap.max_connection = 1;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || esp_wifi_set_mode(WIFI_MODE_AP) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &ap) != ESP_OK || esp_wifi_start() != ESP_OK)
        return false;
    started = true;
    return true;
}
void closeServer() {
    if (server) {
        ESP_ERROR_CHECK(httpd_stop(server));
        server = nullptr;
        ESP_LOGI(tag, "web closed");
    }
    // No outstanding HTTP handler can still reference this table.
    invalidate();
}
bool openServer() {
    httpd_config_t h = HTTPD_DEFAULT_CONFIG();
    h.stack_size = 16384;
    h.max_open_sockets = 3;
    h.max_uri_handlers = 4;
    h.lru_purge_enable = true;
    h.recv_wait_timeout = 3;
    h.send_wait_timeout = 3;
    return httpd_start(&server, &h) == ESP_OK && route("/", HTTP_GET, home) &&
           route("/book", HTTP_PUT, upload) && route("/books", HTTP_GET, listBooks) &&
           route("/book", HTTP_DELETE, deleteBook);
}
} // namespace
void start(LinkState state, const char* dir, books::Library& shelf) {
    access.disconnected();
    displayed = 0;
    stopping = false;
    busy = false;
    activity = false;
    received = 0;
    removed = 0;
    invalidate();
    info = {};
    struct stat st{};

    if (state != Join)
        info.stage = state;
    else if (shelf.scanError || (stat(dir, &st) ? mkdir(dir, 0700) != 0 : !S_ISDIR(st.st_mode)))
        info.stage = Unavailable;
    else {
        inbox::recover(dir);
        target = {dir, &shelf, nullptr};
        // The same single HTTP worker fills and drains this buffer. SD-SPI can
        // DMA straight from internal RAM instead of copying sector by sector.
        target.chunk = static_cast<uint8_t*>(heap_caps_malloc_prefer(
            inbox::chunkBytes, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA, MALLOC_CAP_SPIRAM));
        if (!target.chunk || !setup()) {
            stop();
            info.stage = Unavailable;
        }
    }
    ESP_LOGI(tag, "transfer stage %d, %u KiB internal free", int(info.stage),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
#ifdef XABC_TEST
    if (started)
        printf("TEST-LINK %s\n", info.ssid);
#endif
    xb_transfer(&info);
}
void approve() {
    // Bind the tap to the exact association that caused this prompt, including
    // a rapid reconnect by a device using the very same Wi-Fi address.
    if (!started || server || info.stage != RequestAccess || !sameStation() || !access.allow(displayed))
        return;
    if (!openServer()) {
        stop();
        info.stage = Unavailable;
        xb_transfer(&info);
        return;
    }
    ESP_LOGI(tag, "web approved");
}
bool poll(bool& active) {
    active = activity.exchange(false) || busy.load();
    if (!started)
        return false;
    if (server && !permitted())
        closeServer();
    auto stage = Join;
    uint32_t request = 0;
    if (server) {
        stage = Browse;
    } else if ((request = access.pending()) != 0) {
        wifi_sta_list_t list{};
        if (esp_wifi_ap_get_sta_list(&list) != ESP_OK || list.num != 1 || access.pending() != request)
            return false;
        memcpy(peer, list.sta[0].mac, sizeof peer);
        snprintf(info.addressEnd, sizeof info.addressEnd, "%02X%02X", peer[4], peer[5]);
        stage = RequestAccess;
    }
    auto n = received.load();
    auto gone = removed.load();
    if (stage == info.stage && displayed == request && n == info.received && gone == info.removed)
        return false;
    displayed = request;
    if (stage == RequestAccess)
        info.stage = stage;
    else if (stage != info.stage)
        encode(info, stage);
    info.received = n;
    info.removed = gone;
    xb_transfer(&info);
    ESP_LOGI(tag, "stage %d, received %u", int(stage), n);
    return true;
}
unsigned stop() {
    stopping = true;
    access.disconnected();
    displayed = 0;
    closeServer();
    if (started) {
        ESP_ERROR_CHECK(esp_wifi_stop());
        started = false;
    }
    if (initialized) {
        ESP_ERROR_CHECK(esp_wifi_deinit());
        initialized = false;
    }
    if (net) {
        esp_netif_destroy_default_wifi(net);
        net = nullptr;
    }
    heap_caps_free(target.chunk);
    target = {};
    info = {};
    xb_transfer(nullptr);
    ESP_LOGI(tag, "hotspot off, received %u, deleted %u", received.load(), removed.load());
    return received.load() + removed.load();
}
} // namespace transfer
