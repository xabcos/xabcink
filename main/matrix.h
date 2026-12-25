#pragma once
#include "qr/qrcodegen.h"
#include "reader.h"
#include <cstdio>
namespace transfer {
inline bool encode(TransferInfo& info, LinkState stage) {
    char text[100];
    if (stage == Join)
        snprintf(text, sizeof text, "WIFI:T:nopass;S:%s;;", info.ssid);
    else
        snprintf(text, sizeof text, "http://192.168.4.1/");
    info.stage = stage;
    uint8_t scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(5)];
    static_assert(sizeof(info.qr) == sizeof scratch);
    return qrcodegen_encodeText(text, scratch, info.qr, qrcodegen_Ecc_MEDIUM, 1, 5, qrcodegen_Mask_AUTO,
                                true);
}
} // namespace transfer
