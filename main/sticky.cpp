// Seeed reTerminal Sticky. Pin setup and panel timings follow the MIT-licensed
// Seeed dashboard example at the revision pinned in tools/fetch.py.
#include "reader.h"
#include "panel.h"
#include "epub.h"
#include "history.h"
#include "card_paths.h"
#include "refresh.h"
#include "gesture.h"
#include <atomic>
#include "transfer.h"
#ifdef XABC_TEST
#include "probe.h"
#include <fcntl.h>
#endif
#include "board.h"
#include "pin_config.h"
#include "sticky_power.h"
#include "epaper_panel.h"
#include "epaper_panel_priv.h"
#include "esp_pm.h"
#include "esp_rom_crc.h"
#include "gt911.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "esp_sleep.h"
#include "esp_psram.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#ifdef XABC_TEST
#include "../tests/ramdisk.h"
#endif
extern const uint8_t sample[] asm("_binary_system_xb_start");
extern const uint8_t sample_end[] asm("_binary_system_xb_end");

namespace {
constexpr auto tag = "xabcink";
constexpr auto mountpoint = "/sd";
struct CardStorage {
    const char* dir;
    const char* resume[2];
    const char* pack[2];
};
constexpr CardStorage current{"/sd/XABCINK",
                              {"/sd/XABCINK/RESUME.A", "/sd/XABCINK/RESUME.B"},
                              {"/sd/XABCINK/PACK.A", "/sd/XABCINK/PACK.B"}};
constexpr CardStorage previousCard{"/sd/XABCBOOK",
                                   {"/sd/XABCBOOK/RESUME.A", "/sd/XABCBOOK/RESUME.B"},
                                   {"/sd/XABCBOOK/PACK.A", "/sd/XABCBOOK/PACK.B"}};
const CardStorage* storage = &current;
constexpr int sleep_seconds = 300;
constexpr int keypins[] = {PIN_BTN_UP, PIN_BTN_DOWN, PIN_POWER_BTN};
constexpr int Clean = 20, HoldDown = 21, WakePanel = 22;
constexpr gpio_num_t pin(int n) { return static_cast<gpio_num_t>(n); }
static seeed_epaper_panel_handle_t panel = nullptr;
static sdmmc_card_t* card = nullptr;
static uint8_t* frame;
static GT911 touch;
static bool touchReady, canSave;
static ink::Schedule cadence;
static std::atomic<bool> panelSuspended;
static bool windowed;
static esp_pm_lock_handle_t fastCpu;
static bool runningFast;
void performance(bool fast) {
    if (fast == runningFast)
        return;
    ESP_ERROR_CHECK(fast ? esp_pm_lock_acquire(fastCpu) : esp_pm_lock_release(fastCpu));
    runningFast = fast;
}
static uint8_t* previous;
static books::Library shelf;
static books::History history;
static uint32_t beforeTransfer;
static std::atomic<int> visible{-1};
static std::atomic<bool> keysEnabled;
#ifdef XABC_TEST
const char* bookFolder = testShelfPath;
const char* cacheDir = bookFolder;
bool ramBench;
bool simulateTransferFailure;
#else
constexpr auto bookFolder = "/sd/Books";
const char* cacheDir = current.dir;
#endif
bool present() {
#ifdef XABC_TEST
    if (ramBench)
        return true;
#endif
    return !gpio_get_level(pin(PIN_SD_DETECT));
}
bool mounted() {
#ifdef XABC_TEST
    if (ramBench)
        return true;
#endif
    return card;
}
static bool usingPack;
RTC_NOINIT_ATTR books::Record rtc;
struct Event {
    int kind, x, y;
    int64_t began;
};
static QueueHandle_t queue;
static TaskHandle_t inputTask;
void delayMs(int n) { vTaskDelay(pdMS_TO_TICKS(n)); }
void output(int n, int value) {
    // GPIO41/42 may still be muxed to the debug port after reset. Setting
    // only the direction leaves their GPIO output disconnected from the pad.
    gpio_config_t cfg{};
    cfg.pin_bit_mask = 1ULL << n;
    cfg.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_set_level(pin(n), value));
    ESP_ERROR_CHECK(gpio_config(&cfg));
}
void input(int n) {
    gpio_config_t cfg{};
    cfg.pin_bit_mask = 1ULL << n;
    cfg.mode = GPIO_MODE_INPUT;
    cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&cfg));
}
void startBus() {
    output(PIN_EPD_EN, 1);
    delayMs(100);
    spi_bus_config_t bus{};
    bus.mosi_io_num = PIN_EPD_MOSI;
    bus.miso_io_num = PIN_EPD_MISO;
    bus.sclk_io_num = PIN_EPD_CLK;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    bus.max_transfer_sz = 48000;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t dev{};
    // Probe at the read clock. Once identified, the pinned driver only writes.
    dev.clock_speed_hz = 2000000;
    dev.cs_ena_pretrans = dev.cs_ena_posttrans = 1;
    dev.spics_io_num = PIN_EPD_CS;
    dev.queue_size = 4;
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE;
    seeed_epaper_panel_config_t cfg{};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &cfg.spi_handle));
    cfg.pin_cs = pin(PIN_EPD_CS);
    cfg.pin_dc = pin(PIN_EPD_DC);
    cfg.pin_rst = pin(PIN_EPD_RST);
    cfg.pin_busy = pin(PIN_EPD_BUSY);
    cfg.pin_enable = GPIO_NUM_NC;
    cfg.busy_timeout_ms = 30000;
    cfg.reset_low_ms = 20;
    cfg.reset_high_ms = 10;
    cfg.busy_level = 0;
    cfg.busy_level_valid = true;
    cfg.enable_level = 1;
    cfg.enable_level_valid = true;
    cfg.mirror_x = true;
    ESP_ERROR_CHECK(seeed_epaper_new_panel(SEEED_EPAPER_PANEL_SSD1677, &cfg, &panel));
    seeed_epaper_panel_model_t model;
    ESP_ERROR_CHECK(seeed_epaper_panel_get_model(panel, &model));
    // IDF 5.4 fixes SCLK per device. Rebind before any SD device or task can
    // use this bus. The pinned Seeed panel owns a copy of the device handle.
    windowed = model == SEEED_EPAPER_PANEL_SSD1677;
    ESP_ERROR_CHECK(spi_bus_remove_device(cfg.spi_handle));
    dev.clock_speed_hz = windowed ? 80000000 / 6 : 10000000;
    dev.duty_cycle_pos = windowed ? 171 : 128; // 4 high, 2 low ticks at 80 MHz.
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &panel->config.spi_handle));
    frame = static_cast<uint8_t*>(heap_caps_malloc(48000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    previous = static_cast<uint8_t*>(heap_caps_calloc(48000, 1, MALLOC_CAP_SPIRAM));
    if (!frame || !previous)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    ESP_LOGI(tag, "panel %s, PSRAM %u KiB", model == SEEED_EPAPER_PANEL_SSD1677 ? "SSD1677" : "SSD2677",
             unsigned(esp_psram_get_size() / 1024));
}
bool mountSd() {
    input(PIN_SD_DETECT);
    output(PIN_SD_EN, 0);
    delayMs(30);
    bool absent = gpio_get_level(pin(PIN_SD_DETECT));
#ifndef XABC_TEST
    if (absent)
        return false;
#endif
    output(PIN_SD_CS, 1);
    output(PIN_SD_EN, 1);
    delayMs(100);
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = pin(PIN_SD_CS);
    slot.host_id = SPI2_HOST;
#ifdef XABC_TEST
    if (absent) {
        // Check for a stuck detect switch without mounting the filesystem.
        sdspi_dev_handle_t handle;
        auto result = host.init();
        if (result == ESP_OK)
            result = sdspi_host_init_device(&slot, &handle);
        if (result == ESP_OK) {
            sdmmc_card_t probe{};
            host.slot = handle;
            result = sdmmc_card_init(&host, &probe);
            ESP_ERROR_CHECK(sdspi_host_remove_device(handle));
        }
        ESP_LOGI(tag, "SD contact high, card probe %s", esp_err_to_name(result));
        output(PIN_SD_EN, 0);
        return false;
    }
#endif
    esp_vfs_fat_sdmmc_mount_config_t conf{};
    conf.format_if_mount_failed = false;
    conf.max_files = 3;
    conf.allocation_unit_size = 16384;
    esp_err_t e = esp_vfs_fat_sdspi_mount(mountpoint, &host, &slot, &conf, &card);
    if (e != ESP_OK) {
        ESP_LOGW(tag, "SD unavailable: %s", esp_err_to_name(e));
        card = nullptr;
        output(PIN_SD_EN, 0);
        return false;
    }
    storage = books::cardPath(current.dir, previousCard.dir) == current.dir ? &current : &previousCard;
#ifndef XABC_TEST
    cacheDir = storage->dir;
#endif
    return true;
}
bool importBooks() {
    auto start = esp_timer_get_time();
    bool ok = shelf.scan(bookFolder, cacheDir);
    ESP_LOGI(tag, "SD index %ld ms, cached %u", long((esp_timer_get_time() - start) / 1000),
             shelf.hits);
    ESP_LOGI(tag, "EPUB %u books, %u skipped, %u chapters read", shelf.count, shelf.skipped, shelf.reads);
    if (ok && shelf.count)
        xb_attach(shelf);
    return ok && shelf.count;
}
[[maybe_unused]] bool prepareSave() {
    struct stat st{};
    return (stat(storage->dir, &st) == 0 && S_ISDIR(st.st_mode)) || mkdir(storage->dir, 0700) == 0;
}
void restore();
void updateShelf(uint32_t key) {
    xb_attach(shelf, key);
#ifndef XABC_TEST
    canSave = prepareSave();
    if (!key && shelf.count)
        restore();
#endif
    ESP_LOGI(tag, "updated shelf %u books", shelf.count);
}
void finishTransfer() {
    auto changes = transfer::stop();
    if (xb_value(VIEW) == SendBooks)
        xb_action(Back, 0, 0);
    if (changes)
        updateShelf(beforeTransfer);
}
void removeSelection() {
    uint32_t keep = xb_selected_key();
    auto state = mounted() && present() ? shelf.erase(xb_value(SELECT), xb_delete_key())
                                       : books::Status::Disk;
    ESP_LOGI(tag, "shelf delete status %d", int(state));
    if (state == books::Status::Ok)
        updateShelf(keep);
    else
        xb_delete_failed();
}
[[maybe_unused]] bool readPack() {
    struct stat st{};
    const char* cardfile = books::cardPath("/sd/XABCINK.XB", "/sd/XABCBOOK.XB");
    if (stat(cardfile, &st) != 0 || st.st_size < 68 || st.st_size > 5242880)
        return false;
    FILE* f = fopen(cardfile, "rb");
    if (!f)
        return false;
    size_t n = st.st_size;
    auto* p = static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    bool good = p && fread(p, 1, n, f) == n && xb_load_pack(p, n);
    fclose(f);
    if (!good)
        heap_caps_free(p);
    return good;
}
uint32_t cardTag() {
    if (!card)
        return 0;
    auto bytes = reinterpret_cast<const uint8_t*>(&card->cid);
    return esp_rom_crc32_le(usingPack ? 1 : 0, bytes, sizeof(card->cid)) | 1u;
}
const char* const* savePaths() {
    return canSave ? (usingPack ? storage->pack : storage->resume) : nullptr;
}
[[maybe_unused]] void restore() {
    const auto* wake = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED ? nullptr : &rtc;
    history.restore(card && !usingPack ? &shelf : nullptr, savePaths(), wake, cardTag(),
                    usingPack ? storage->resume : nullptr);
}
[[maybe_unused]] void checkpoint() {
    if (shelf.scanError)
        return;
    if (!history.save(card && !usingPack ? &shelf : nullptr, savePaths(), rtc, cardTag()))
        ESP_LOGW(tag, "resume write failed");
}
void startInput() {
    for (auto k : keypins)
        input(k);
    // Bring up GT911 from a known power state even after a warm reboot.
    output(PIN_TOUCH_EN, 0);
    delayMs(35);
    output(PIN_TOUCH_RST, 0);
    input(PIN_TOUCH_INT);
    output(PIN_TOUCH_EN, 1);
    delayMs(250);
    i2c_master_bus_config_t cfg{};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = pin(PIN_TOUCH_SDA);
    cfg.scl_io_num = pin(PIN_TOUCH_SCL);
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = 1;
    i2c_master_bus_handle_t bus = nullptr;
    touchReady = i2c_new_master_bus(&cfg, &bus) == ESP_OK &&
                 touch.begin(PIN_TOUCH_INT, PIN_TOUCH_RST, 800, 480, bus);
    if (touchReady) {
        uint16_t width = 0, height = 0;
        touch.readResolution(width, height);
        ESP_LOGI(tag, "GT911 ready: address 0x%02x, sensor %ux%u", touch.address(), width, height);
    }
    ESP_LOGI(tag, "input %s", touchReady ? "keys + touch" : "keys");
}
void post(int kind, int x = 0, int y = 0, int64_t began = 0) {
    // Only touch events have a contact start time. Hardware keys remain
    // available if the screen needs recovery.
    if (!began && (kind == Tap || kind == Hold))
        began = esp_timer_get_time();
    Event e{kind, x, y, began};
    xQueueSend(queue, &e, 0);
}
void pollInput(void*) {
    startInput();
    // Poll through boot. The main loop rejects contacts that started before
    // the first image became visible, including fingers held across startup.
    int held[3] = {-1, -1, -1};
    Gesture gesture;
    for (;;) {
        // Keys held across startup stay disarmed until their first release.
        int count = keysEnabled.load() ? 3 : 0;
        for (int i = 0; i < count; i++) {
            bool pressed = !gpio_get_level(pin(keypins[i]));
            if (pressed) {
                if (held[i] == 0 && visible == Page && panelSuspended)
                    post(WakePanel);
                if (held[i] < 0)
                    continue;
                if (++held[i] == 45)
                    post(i == 2 ? Standby : i ? HoldDown : Clean);
            } else {
                if (held[i] >= 2 && held[i] < 45)
                    post(i == 2 ? Ok : i ? Down : Up);
                held[i] = 0;
            }
        }
        if (touchReady) {
            GTPoint pt{};
            int n = touch.read_points(&pt, 1);
            auto now = esp_timer_get_time();
            if (n > 0 && pt.x <= 800 && pt.y <= 480) {
                if (!gesture.down && visible == Page && panelSuspended)
                    post(WakePanel);
                gesture.contact(touch_x(pt.x), touch_y(pt.y), now, visible.load() == Shelf);
            } else if (n != 0 && n != GT911::kNoUpdate)
                gesture.down = false;
            int kind = n == 0 ? gesture.lift(now) : gesture.tick(now);
            if (kind >= 0)
                post(kind, gesture.x, gesture.y, gesture.started);
        }
        delayMs(20);
    }
}
void wakePanel() {
    if (!panelSuspended.exchange(false))
        return;
    // Explicit resume clears SSD1677's standby flag before prepare().
    auto result = seeed_epaper_panel_resume(panel);
    if (result != ESP_OK) {
        ESP_LOGW(tag, "resume %s, rebuilding baseline", esp_err_to_name(result));
        cadence.finish(ink::Update::None, 0, false);
    }
}
bool show(bool clean = false) {
    using ink::Update;
#ifdef XABC_TEST
    if (simulateTransferFailure && xb_value(VIEW) == SendBooks) {
        simulateTransferFailure = false;
        cadence.finish(Update::Full, 0, false);
        return false;
    }
#endif
    int64_t a = esp_timer_get_time();
    to_panel(xb_draw(), frame);
    ink::Region box;
    unsigned changed = ink::difference(frame, previous, &box);
    auto kind = cadence.next(changed, clean);
    if (kind == Update::None)
        return true;
    int64_t b = esp_timer_get_time();
    wakePanel();
    kind = cadence.next(changed, clean);
    auto send = [&]() {
        if (kind == Update::Full || !windowed) {
            box = {};
            return seeed_epaper_panel_refresh_area(
                panel, nullptr, frame, 100, SEEED_EPAPER_PIXEL_FORMAT_MONO1_MSB,
                kind == Update::Full ? SEEED_EPAPER_REFRESH_FULL : SEEED_EPAPER_REFRESH_PARTIAL);
        }
        const seeed_epaper_area_t area = {box.x, box.y, box.width, box.height};
        auto status = seeed_epaper_panel_write_bitmap_diff(
            panel, &area, previous + box.offset(), frame + box.offset(), 100,
            SEEED_EPAPER_PIXEL_FORMAT_MONO1_MSB, SEEED_EPAPER_REFRESH_PARTIAL);
        return status == ESP_OK
                   ? seeed_epaper_panel_commit(panel, &area, SEEED_EPAPER_REFRESH_PARTIAL)
                   : status;
    };
    esp_err_t result = send();
    if (result != ESP_OK && kind == Update::Partial) {
        kind = Update::Full;
        result = send();
    }
    cadence.finish(kind, changed, result == ESP_OK);
    if (result == ESP_OK) {
        auto* tmp = previous;
        previous = frame;
        frame = tmp;
    }
    auto end = esp_timer_get_time();
    ESP_LOGI(tag, "view %d | draw %ld us | %s %ld ms | %s | delta %u | cycle %u", xb_value(VIEW),
             long(b - a), kind == Update::Partial ? "partial" : "full",
             long((end - b) / 1000), esp_err_to_name(result), changed,
             cadence.count());
#ifdef XABC_TEST
    seeed_epaper_refresh_timing_t t{};
    seeed_epaper_panel_get_last_refresh_timing(panel, &t);
    ESP_LOGI(tag, "area %u B | drive %u ms | sync %u ms", box.bytes(), unsigned(t.drive_ms),
             unsigned(t.state_sync_ms));
#endif
    return result == ESP_OK;
}
void standbyPanel() {
    if (panelSuspended)
        return;
#ifdef XABC_TEST
    auto a = esp_timer_get_time();
#endif
    auto result = seeed_epaper_panel_standby(panel);
    panelSuspended = result == ESP_OK;
    if (result != ESP_OK) {
        ESP_LOGW(tag, "standby %s", esp_err_to_name(result));
        cadence.finish(ink::Update::None, 0, false);
    }
#ifdef XABC_TEST
    ESP_LOGI(tag, "standby %s %ld ms", esp_err_to_name(result),
             long((esp_timer_get_time() - a) / 1000));
#endif
}
#ifdef XABC_TEST
#include "../tests/device.h"
#endif
[[noreturn]] void sleepNow() {
    vTaskSuspend(inputTask);
    if (xb_value(VIEW) == SendBooks)
        finishTransfer();
#ifndef XABC_TEST
    checkpoint();
#endif
    xb_action(Standby, 0, 0);
    show(false);
    if (card)
        esp_vfs_fat_sdcard_unmount(mountpoint, card);
    seeed_epaper_panel_sleep(panel);
    sticky_power_enter_deep_sleep();
}
} // namespace
extern "C" void app_main() {
    ESP_ERROR_CHECK(board_init());
    sticky_power_log_wakeup_reason();
    esp_pm_config_t policy{};
    policy.max_freq_mhz = 240;
    policy.min_freq_mhz = 80;
    ESP_ERROR_CHECK(esp_pm_configure(&policy));
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "reader", &fastCpu));
    performance(true);
    queue = xQueueCreate(4, sizeof(Event));
    if (!queue || xTaskCreate(pollInput, "reader_keys", 4608, nullptr, 4, &inputTask) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    // Verify the font pack on core 1 during independent SPI power-up delays.
    // The reader is not accessed by the input task. Join before importing.
    auto checked = xSemaphoreCreateBinary();
    auto verifyFonts = [](void* done) {
        ESP_ERROR_CHECK(xb_load(sample, sample_end - sample) ? ESP_OK : ESP_ERR_INVALID_CRC);
        xSemaphoreGive(static_cast<SemaphoreHandle_t>(done));
        vTaskDelete(nullptr);
    };
    if (!checked || xTaskCreatePinnedToCore(verifyFonts, "fonts", 4096, checked, 3, nullptr, 1) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    startBus();
    bool loaded = mountSd();
    xSemaphoreTake(checked, portMAX_DELAY);
    vSemaphoreDelete(checked);
    loaded = loaded && importBooks();
    if (card && !loaded) {
        if (shelf.scanError) {
            // A partial directory is neither a writable shelf nor an empty card.
            ESP_LOGW(tag, "book directory scan failed, leaving card untouched");
            esp_vfs_fat_sdcard_unmount(mountpoint, card);
            card = nullptr;
            output(PIN_SD_EN, 0);
        }
#ifndef XABC_TEST
        if (card)
            usingPack = loaded = readPack();
#endif
        if (!loaded && !xb_load(sample, sample_end - sample))
            ESP_ERROR_CHECK(ESP_ERR_INVALID_CRC);
    }
    xb_source(loaded ? 0 : card ? 2 : gpio_get_level(pin(PIN_SD_DETECT)) ? 1 : 3, shelf.skipped);
#ifndef XABC_TEST
    if (loaded || card)
        canSave = prepareSave();
    restore();
    ESP_LOGI(tag, "resume seq %u, chapter reads %u, stack %u, type %d px", unsigned(history.sequence()),
             shelf.reads, unsigned(uxTaskGetStackHighWaterMark(nullptr)), xb_value(TYPE_PIXELS));
    if (!xb_value(BOOKS) && xb_value(VIEW) != Shelf)
        xb_action(Back, 0, 0);
#endif
    ESP_LOGI(tag, "%d books | %s | progress %s", xb_value(BOOKS),
             loaded ? "SD"
             : card ? "empty SD"
                    : "built-in demo",
             canSave ? "SD + RTC" : "RTC");
    bool standby = false, dirty = false, warming = false;
    visible = show() ? xb_value(VIEW) : -1;
    int64_t touchAfter = esp_timer_get_time();
    keysEnabled = true;
#ifdef XABC_TEST
    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
    ESP_LOGI(tag, "diagnostics ready");
#endif
    int64_t last = esp_timer_get_time(), lastTransfer = last, woke = 0;
    for (;;) {
#ifdef XABC_TEST
        performance(true);
        if (diagnostic()) {
            standby = false;
            last = esp_timer_get_time();
        }
#endif
        Event e;
        bool redraw = false, clean = false;
        performance(xb_value(VIEW) == SendBooks);
        if (xQueueReceive(queue, &e, pdMS_TO_TICKS(warming ? 5 : 250)) == pdTRUE) {
            performance(true);
            if (e.kind == WakePanel) {
                // Hide the standby exit behind the contact. Never turn a page
                // until release, or count a speculative wake as user activity.
                if (xb_value(VIEW) == Page && panelSuspended) {
                    wakePanel();
                    woke = esp_timer_get_time();
                    standby = false;
                }
                continue;
            }
            if (e.kind == Standby)
                sleepNow();
            int before = xb_value(VIEW);
            // A contact begun on the previous screen cannot act on the new one.
            if (e.began && e.began < touchAfter) {
#ifdef XABC_TEST
                ESP_LOGI(tag, "discarded earlier touch");
#endif
                continue;
            }
            if (e.began && visible.load() < 0)
                e.kind = Clean; // An unknown screen can only be redrawn, never activated.
            if (e.kind == HoldDown)
                e.kind = before == Shelf ? OpenTransfer : Down;
            if (e.kind == Clean)
                clean = redraw = true;
            else if (xb_action(e.kind, e.x, e.y)) {
                if (before == SendBooks && xb_value(VIEW) == SendBooks) {
                    transfer::approve();
                    lastTransfer = esp_timer_get_time();
                } else if (before == SendBooks)
                    finishTransfer();
                else if (xb_value(VIEW) == BookMenu) {
                    auto i = unsigned(xb_value(SELECT));
                    if (i < shelf.count)
                        xb_filename(shelf[i].name);
                } else if (xb_value(VIEW) == DeletePending)
                    removeSelection();
                else if (xb_value(VIEW) == SendBooks) {
#ifndef XABC_TEST
                    if (dirty)
                        checkpoint();
#endif
                    beforeTransfer = xb_selected_key();
                    shelf.close();
                    auto state = !present()  ? NoCard
                                 : !mounted() ? CardError
                                 : usingPack  ? PackedBooks
                                              : Join;
                    transfer::start(state, bookFolder, shelf);
                    lastTransfer = esp_timer_get_time();
                }
                redraw = true;
                dirty = true;
            }
            last = esp_timer_get_time();
        }
        if (xb_value(VIEW) == SendBooks) {
            bool activity = false;
            if (transfer::poll(activity))
                redraw = true;
            // Unapproved connections and screen redraws must not keep the hotspot alive.
            if (activity)
                lastTransfer = esp_timer_get_time();
            if (esp_timer_get_time() - lastTransfer > sleep_seconds * 1000000LL) {
                finishTransfer();
                redraw = true;
                dirty = true;
            }
        }
        if (redraw) {
            bool displayed = show(clean);
            // show() already retries a failed partial refresh with a full one.
            // Never keep a live hotspot behind an unreadable approval/exit screen.
            if (!displayed && xb_value(VIEW) == SendBooks) {
                ESP_LOGW(tag, "transfer display failed, closing hotspot");
                finishTransfer();
                dirty = true;
                displayed = show(true);
            }
            if (!displayed)
                ESP_LOGW(tag, "display update failed");
            const int next = displayed ? xb_value(VIEW) : -1;
            // Preserve quick consecutive page turns in the same reading view.
            if (visible.load() != next || next == BookMenu || next == ConfirmDelete ||
                next == SendBooks)
                touchAfter = esp_timer_get_time();
            visible = next;
            standby = false;
            last = esp_timer_get_time();
        }
        int64_t idle = esp_timer_get_time() - last;
        warming = false;
        const bool quiet = esp_timer_get_time() - woke > 1500000;
        if (!standby && idle > 1500000 && quiet) {
            standbyPanel();
            standby = true;
        }
        if (xb_value(VIEW) != SendBooks) {
            if (dirty && idle > 3000000 && quiet) {
#ifndef XABC_TEST
                checkpoint();
#endif
                dirty = false;
            }
            if (idle > 3000000 && quiet && mounted() && present() && !usingPack &&
                (xb_value(VIEW) == Shelf || xb_value(VIEW) == Page)) {
                warming = shelf.idle();
            }
#ifndef XABC_TEST
            if (idle > sleep_seconds * 1000000LL) {
                performance(true);
                sleepNow();
            }
#endif
        }
    }
}
