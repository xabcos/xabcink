#pragma once
#include <stdint.h>
constexpr int TextSizes = 5;
enum View {
    Shelf,
    Page,
    Options,
    Contents,
    Sleep,
    SendBooks,
    BookMenu,
    ConfirmDelete,
    DeletePending,
    DeleteError,
    ReadError,
    Illustration
};
enum Input { Tap, Up, Down, Ok, Back, Standby, OpenTransfer, Hold };
enum LinkState { Preview, Join, Browse, NoCard, Unavailable, CardError, PackedBooks, RequestAccess };
struct TransferInfo {
    LinkState stage;
    char ssid[24], addressEnd[5];
    unsigned received;
    unsigned removed;
    // qrcodegen encoded matrix through version 5 (37x37).
    uint8_t qr[173];
};
enum Query {
    VIEW,
    BOOK,
    CHAPTER,
    OFFSET,
    PAGE,
    COUNT,
    SIZE,
    MARK,
    BOOKS,
    CHAPTERS,
    END,
    LENGTH,
    ANCHOR,
    SELECT,
    PROGRESS,
    LIBRARY,
    FOOTER_VISIBLE,
    TYPE_PIXELS
};
extern "C" {
int xb_load(const uint8_t* data, uint32_t bytes);
void xb_source(int status, unsigned skipped = 0);
void xb_transfer(const TransferInfo* info);
int xb_action(int kind, int x, int y);
uint32_t xb_delete_key();
void xb_delete_failed();
void xb_filename(const char* name);
int xb_value(int what);
const uint8_t* xb_draw();
uint8_t* xb_state();
int xb_state_size();
int xb_restore();
}

#ifndef __wasm__
namespace books {
class Library;
}
// Load after the firmware's immutable system pack. Its glyphs must stay resident.
bool xb_load_pack(const uint8_t* data, uint32_t bytes);
void xb_attach(books::Library& library, uint32_t selected = 0);
uint32_t xb_selected_key();
#endif
