unsigned readyMetadata() {
    unsigned n = 0;
    for (unsigned i = 0; i < shelf.count; ++i)
        n += shelf[i].cached;
    return n;
}
// Compiled into the isolated diagnostic image only. The release has no serial controls.
bool diagnostic() {
    char c = 0;
    if (read(STDIN_FILENO, &c, 1) != 1)
        return false;
    if (c == 'R' && !card && !ramBench && xb_value(VIEW) == Shelf && !present() &&
        bench::begin()) {
        ramBench = true;
        bookFolder = cacheDir = "/ram/Books";
        importBooks();
        xb_source(2, 0);
        ESP_LOGI(tag, "RAM diagnostic volume ready");
        show();
    }
    if (c == 'w') {
        if (xb_value(VIEW) != Shelf)
            xb_action(Back, 0, 0);
        post(OpenTransfer);
    }
    if (c == 'j' && xb_value(VIEW) == SendBooks)
        post(Tap, 342, 644, 1); // A contact that predates the visible prompt.
    if (c == 'f' && xb_value(VIEW) == SendBooks) {
        simulateTransferFailure = true;
        post(Clean);
    }
    if (c == 'a' && xb_value(VIEW) == SendBooks)
        post(Tap, 342, 644);
    if (c == 'x' && xb_value(VIEW) == SendBooks) {
        post(Tap, 112, 644);
        post(Tap, 112, 644);
    }
    if (c == 'q' && xb_value(VIEW) == SendBooks)
        post(Back);
    if (c == 't' && xb_value(VIEW) == SendBooks) {
        finishTransfer();
        show();
    }
    if (c == 'p' && xb_value(VIEW) == Page)
        post(Tap, 440, 26);
    if (c == 'u' && xb_value(VIEW) == Page) {
        // Simulate the contact portion of a tap separately from the release.
        wakePanel();
        delayMs(40);
        post(Down);
    }
    if (c == 'v') {
        ESP_LOGI(tag, "cache %u ready, internal %u, stack %u", readyMetadata(),
                 unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                 unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    }
    if (c == 'c')
        post(Clean);
    if (c == 'd')
        post(Down);
    if (c == 'o')
        post(Ok);
    if (c == 'b')
        post(Back);
    if (c == 'l')
        post(Hold, 250, 300);
    if (c == 'm')
        post(Hold, 200, 560);
    if (c == 'k')
        post(Tap, 180, 590);
    if (c == 'y')
        post(Tap, 350, 713);
    if (c == 'n')
        post(Tap, 120, 713);
    if (c == 'r' && xb_value(VIEW) == Shelf && !shelf.count) {
        ESP_LOGI(tag, "empty diagnostic folder removed %d", rmdir(bookFolder) == 0);
    }
    if (c == 'i' && xb_value(VIEW) == Shelf && shelf.count) {
        importBooks();
        show();
    }
    // Exercise the real panel with bundled text only. No SD writes, network
    // setup, or dependency on the contents of a reader's card.
    if (c == 'P' && card && !ramBench && xb_value(VIEW) == Shelf && !shelf.count) {
        ESP_ERROR_CHECK(xb_load(sample, sample_end - sample) ? ESP_OK : ESP_ERR_INVALID_CRC);
        bool ok = xb_action(Ok, 0, 0) && xb_value(VIEW) == Page && show();
        unsigned turns = 0;
        for (unsigned i = 0; ok && i < 8; ++i) {
            if (i == 2) {
                standbyPanel();
                delayMs(1650);
            } else
                delayMs(240);
            ok = xb_action(i % 2 ? Up : Down, 0, 0) && show();
            if (ok)
                ++turns;
        }
        for (int i = 0; ok && i < 2; ++i)
            ok = xb_action(Tap, 440, 26) && show();
        ESP_ERROR_CHECK(xb_load(sample, sample_end - sample) ? ESP_OK : ESP_ERR_INVALID_CRC);
        xb_source(2, shelf.skipped);
        bool returned = show(true);
        ESP_LOGI(tag, "panel test %u turns %s", turns, ok && returned ? "OK" : "failed");
    }
    // No paths or book text leave this read-only check. The live HTTP
    // worker and progress writer are both disabled for its entire lifetime.
    if ((c == 'B' || c == 'V') && card && !ramBench && xb_value(VIEW) == Shelf && !shelf.count) {
        books::Library sampleBooks;
        auto begin = esp_timer_get_time();
        bool ok = sampleBooks.scan("/sd/Books");
        ESP_LOGI(tag, "read-only index %u books %u skipped %u reads %ld ms", sampleBooks.count,
                 sampleBooks.skipped, sampleBooks.reads, long((esp_timer_get_time() - begin) / 1000));
        if (ok && sampleBooks.count) {
            xb_attach(sampleBooks);
            books::History prior;
            prior.restore(&sampleBooks, storage->resume, nullptr);
            ESP_LOGI(tag, "read-only resume seq %u view %d reads %u", unsigned(prior.sequence()),
                     xb_value(VIEW), sampleBooks.reads);
            unsigned passed = 0, sections = 0, images = 0, failures = 0;
            const auto inspect = c == 'V';
            for (unsigned i = 0; i < sampleBooks.count; ++i) {
                xb_attach(sampleBooks, sampleBooks[i].pos.identity);
                if (xb_action(Ok, 0, 0) && xb_value(VIEW) == Page && xb_value(LENGTH) && xb_draw()) {
                    ++passed;
                    xb_action(Down, 0, 0);
                    xb_draw();
                    if (!inspect)
                        continue;
                    // Walk the actual spine, including covers and inline art. Pass no cache
                    // path to scan(), so nothing is persisted to the owner's SD card.
                    for (unsigned ch = 0; ch < sampleBooks[i].chapters; ++ch) {
                        if (!sampleBooks.seek(i, ch)) {
                            if (!sampleBooks.atBoundary())
                                ++failures;
                            break;
                        }
                        ch = sampleBooks.current();
                        ++sections;
                        const auto* text = sampleBooks.text();
                        if (!sampleBooks.hasImages())
                            continue;
                        for (unsigned k = 0; k < sampleBooks.length(); ++k) {
                            if (text[k] != 0xfffc)
                                continue;
                            const auto size = sampleBooks.imageSize(k);
                            if (!size || !sampleBooks.image(k, size.fit(448, 700)))
                                ++failures;
                            ++images;
                            if (images % 20 == 0)
                                ESP_LOGI(tag, "read-only images %u, errors %u", images, failures);
                            delayMs(1);
                        }
                    }
                    ESP_LOGI(tag, "read-only checked %u, sections %u, art %u, errors %u", i + 1,
                             sections, images, failures);
                }
            }
            if (inspect)
                ESP_LOGI(tag, "read-only totals %u sections, %u images, %u errors", sections, images,
                         failures);
            ESP_LOGI(tag, "read-only opened %u of %u, stack %u", passed, sampleBooks.count,
                     unsigned(uxTaskGetStackHighWaterMark(nullptr)));
        }
        ESP_ERROR_CHECK(xb_load(sample, sample_end - sample) ? ESP_OK : ESP_ERR_INVALID_CRC);
        xb_source(2, shelf.skipped);
        ESP_LOGI(tag, "read-only done");
    }
    // Matched transport baseline on the same firmware and same synthetic
    // pages. Only exercise this on the isolated RAM volume (no SD on SPI).
    bool compare = c == 'A' && ramBench && windowed && !card;
    if ((c == 'g' || compare) && xb_value(VIEW) != SendBooks && shelf.count) {
        auto setClock = [](bool cropped) {
            spi_device_interface_config_t dev{};
            dev.clock_speed_hz = cropped ? 80000000 / 6 : 10000000;
            dev.duty_cycle_pos = cropped ? 171 : 128;
            dev.cs_ena_pretrans = dev.cs_ena_posttrans = 1;
            dev.spics_io_num = PIN_EPD_CS;
            dev.queue_size = 4;
            dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE;
            ESP_ERROR_CHECK(spi_bus_remove_device(panel->config.spi_handle));
            ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &panel->config.spi_handle));
            windowed = cropped;
        };
        if (compare)
            setClock(false);
        books::Session old{};
        memcpy(&old, xb_state(), sizeof old);
        shelf[0].pos.resume = shelf[0].pos.chapter = shelf[0].pos.offset = 0;
        xb_attach(shelf);
        xb_action(Ok, 0, 0);
        ESP_LOGI(tag, "bench start %s", compare ? "baseline" : "optimized");
        show(true);
        for (int i = 1; i <= 43; i++) {
            if (i == 2 || i == 3 || i == 4 || i == 13 || i == 19 || i == 20 || i == 21 || i == 28 ||
                i == 39) {
                standbyPanel();
                delayMs(1630);
            } else
                delayMs((i == 11 || i == 16 || i == 21) ? 2200 : 220);
            if (!xb_action(Down, 0, 0) || !show())
                break;
        }
        ESP_LOGI(tag, "bench done");
        for (int i = 0; i < 2; ++i) {
            xb_action(Tap, 440, 26);
            show();
        }
        if (compare)
            setClock(true);
        xb_attach(shelf);
        memcpy(xb_state(), &old, sizeof old);
        xb_restore();
        show();
    }
    return true;
}
