#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include "mascot_bitmap.h"

// Persistent mascot image store.
//
// The custom mascot (received over BLE) is saved in LittleFS as
// /mascot.bin: a small header followed by RGB565 pixels and a
// 1-bit transparency mask, same layout as the built-in bitmap.
// On boot the saved image is loaded into PSRAM; if none exists or
// it fails validation, the built-in mascot is used instead.

#define MASCOT_MAX_W 160
#define MASCOT_MAX_H 160
#define MASCOT_FILE "/mascot.bin"
#define MASCOT_TMP_FILE "/mascot.tmp"

// File header: magic "LUM1", width u16 LE, height u16 LE,
// payload length u32 LE, payload CRC32 u32 LE.
#define MASCOT_HEADER_SIZE 16

static uint8_t *customMascotData = nullptr;  // PSRAM, payload only
static int customMascotW = 0;
static int customMascotH = 0;
static bool customMascotActive = false;

static uint32_t luCrc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static size_t mascotPayloadSize(int w, int h) {
    return (size_t)w * h * 2 + ((size_t)w * h + 7) / 8;
}

static bool mascotStoreBegin() {
    if (!LittleFS.begin(true)) {  // format on first use
        Serial.println("LittleFS mount failed");
        return false;
    }
    Serial.print("LittleFS total KB: ");
    Serial.println(LittleFS.totalBytes() / 1024);
    return true;
}

// Load saved mascot into PSRAM. Returns true if a valid image loaded.
static bool mascotLoad() {
    customMascotActive = false;
    if (!LittleFS.exists(MASCOT_FILE)) return false;

    File f = LittleFS.open(MASCOT_FILE, "r");
    if (!f) return false;

    uint8_t header[MASCOT_HEADER_SIZE];
    if (f.read(header, MASCOT_HEADER_SIZE) != MASCOT_HEADER_SIZE ||
        memcmp(header, "LUM1", 4) != 0) {
        f.close();
        Serial.println("Saved mascot: bad header");
        return false;
    }

    int w = header[4] | (header[5] << 8);
    int h = header[6] | (header[7] << 8);
    uint32_t payloadLen = header[8] | (header[9] << 8) |
                          (header[10] << 16) | ((uint32_t)header[11] << 24);
    uint32_t expectedCrc = header[12] | (header[13] << 8) |
                           (header[14] << 16) | ((uint32_t)header[15] << 24);

    if (w <= 0 || h <= 0 || w > MASCOT_MAX_W || h > MASCOT_MAX_H ||
        payloadLen != mascotPayloadSize(w, h)) {
        f.close();
        Serial.println("Saved mascot: bad dimensions");
        return false;
    }

    uint8_t *data = (uint8_t *)ps_malloc(payloadLen);
    if (!data) data = (uint8_t *)malloc(payloadLen);
    if (!data) {
        f.close();
        Serial.println("Saved mascot: out of memory");
        return false;
    }

    if (f.read(data, payloadLen) != (int)payloadLen ||
        luCrc32(data, payloadLen) != expectedCrc) {
        free(data);
        f.close();
        Serial.println("Saved mascot: CRC mismatch");
        return false;
    }
    f.close();

    if (customMascotData) free(customMascotData);
    customMascotData = data;
    customMascotW = w;
    customMascotH = h;
    customMascotActive = true;
    Serial.print("Saved mascot loaded: ");
    Serial.print(w);
    Serial.print("x");
    Serial.println(h);
    return true;
}

// Save a received payload (already CRC-verified by the caller).
// Writes to a temp file first, then renames over the old image,
// so a power cut mid-save cannot corrupt the previous mascot.
static bool mascotSave(int w, int h, const uint8_t *payload, size_t payloadLen) {
    uint8_t header[MASCOT_HEADER_SIZE];
    memcpy(header, "LUM1", 4);
    header[4] = w & 0xFF;
    header[5] = (w >> 8) & 0xFF;
    header[6] = h & 0xFF;
    header[7] = (h >> 8) & 0xFF;
    uint32_t crc = luCrc32(payload, payloadLen);
    for (int i = 0; i < 4; i++) {
        header[8 + i] = (payloadLen >> (8 * i)) & 0xFF;
        header[12 + i] = (crc >> (8 * i)) & 0xFF;
    }

    File f = LittleFS.open(MASCOT_TMP_FILE, "w");
    if (!f) return false;
    bool ok = f.write(header, MASCOT_HEADER_SIZE) == MASCOT_HEADER_SIZE &&
              f.write(payload, payloadLen) == payloadLen;
    f.close();
    if (!ok) {
        LittleFS.remove(MASCOT_TMP_FILE);
        return false;
    }

    LittleFS.remove(MASCOT_FILE);
    if (!LittleFS.rename(MASCOT_TMP_FILE, MASCOT_FILE)) return false;

    return mascotLoad();
}

// Delete the saved mascot; built-in bitmap takes over again.
static bool mascotClear() {
    bool ok = LittleFS.remove(MASCOT_FILE);
    customMascotActive = false;
    return ok;
}
