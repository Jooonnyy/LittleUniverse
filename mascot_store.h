#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include "mascot_bitmap.h"

// Persistent per-scene mascot image store.
//
// Each of the nine scenes has its own image slot, saved in
// LittleFS as /mascot<slot>.bin (slot 0-8): a small header
// followed by RGB565 pixels and a 1-bit transparency mask, same
// layout as the built-in bitmap. Only the currently selected
// scene's image is loaded into PSRAM; scenes without a saved
// image (or with an invalid one) show the built-in mascot.

#define MASCOT_MAX_W 160
#define MASCOT_MAX_H 160
#define MASCOT_SLOTS 9
#define MASCOT_LEGACY_FILE "/mascot.bin"

// File header: magic "LUM1", width u16 LE, height u16 LE,
// payload length u32 LE, payload CRC32 u32 LE.
#define MASCOT_HEADER_SIZE 16

static uint8_t *customMascotData = nullptr;  // PSRAM, payload only
static int customMascotW = 0;
static int customMascotH = 0;
static bool customMascotActive = false;
static int customMascotSlot = -1;  // scene whose image is loaded

static void mascotSlotPath(int slot, char *buf, size_t bufSize, bool tmp) {
    snprintf(buf, bufSize, "/mascot%d.%s", slot, tmp ? "tmp" : "bin");
}

static bool mascotHasCustom(int slot) {
    char path[20];
    mascotSlotPath(slot, path, sizeof(path), false);
    return LittleFS.exists(path);
}

// Bit i set = scene i has a saved custom image.
static uint16_t mascotCustomMask() {
    uint16_t mask = 0;
    for (int i = 0; i < MASCOT_SLOTS; i++) {
        if (mascotHasCustom(i)) mask |= (uint16_t)(1u << i);
    }
    return mask;
}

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
    // Migrate the old single-image file to scene slot 0.
    if (LittleFS.exists(MASCOT_LEGACY_FILE)) {
        char path[20];
        mascotSlotPath(0, path, sizeof(path), false);
        if (!LittleFS.exists(path)) {
            LittleFS.rename(MASCOT_LEGACY_FILE, path);
            Serial.println("Legacy mascot moved to scene slot 0");
        } else {
            LittleFS.remove(MASCOT_LEGACY_FILE);
        }
    }
    return true;
}

// Load one scene's saved image into PSRAM. Returns true if a
// valid image loaded; otherwise the built-in mascot shows.
static bool mascotLoad(int slot) {
    customMascotActive = false;
    customMascotSlot = slot;
    char path[20];
    mascotSlotPath(slot, path, sizeof(path), false);
    if (!LittleFS.exists(path)) return false;

    File f = LittleFS.open(path, "r");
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
    Serial.print("Saved mascot loaded (slot ");
    Serial.print(slot);
    Serial.print("): ");
    Serial.print(w);
    Serial.print("x");
    Serial.println(h);
    return true;
}

// Save a received payload (already CRC-verified by the caller).
// Writes to a temp file first, then renames over the old image,
// so a power cut mid-save cannot corrupt the previous mascot.
static bool mascotSave(int slot, int w, int h, const uint8_t *payload, size_t payloadLen) {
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

    char tmpPath[20], path[20];
    mascotSlotPath(slot, tmpPath, sizeof(tmpPath), true);
    mascotSlotPath(slot, path, sizeof(path), false);
    File f = LittleFS.open(tmpPath, "w");
    if (!f) return false;
    bool ok = f.write(header, MASCOT_HEADER_SIZE) == MASCOT_HEADER_SIZE &&
              f.write(payload, payloadLen) == payloadLen;
    f.close();
    if (!ok) {
        LittleFS.remove(tmpPath);
        return false;
    }

    LittleFS.remove(path);
    if (!LittleFS.rename(tmpPath, path)) return false;

    // Refresh the displayed image only if this scene is showing.
    if (slot == customMascotSlot) return mascotLoad(slot);
    return true;
}

// Delete one scene's saved image; built-in bitmap takes over.
static bool mascotClear(int slot) {
    char path[20];
    mascotSlotPath(slot, path, sizeof(path), false);
    bool ok = LittleFS.remove(path);
    if (slot == customMascotSlot) customMascotActive = false;
    return ok;
}
