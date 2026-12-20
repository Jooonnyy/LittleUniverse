#pragma once

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "mascot_store.h"

// BLE image transfer + remote control. See docs/BLE-PROTOCOL.md.
//
// Service characteristics:
//   CMD    (write)  : 'B' begin / 'E' end / 'R' restore /
//                     'C' set scene / 'M' toggle mirror
//   DATA   (write)  : u16 LE sequence + payload chunk
//   STATUS (notify) : 'P' progress% / 'O' ok / 'X' error code /
//                     'I' info (scene, mirror, custom mascot)
//
// Callbacks run on the BLE task; anything touching LittleFS or the
// mascot buffer is deferred to bleImageLoop() on the main task.

#define LU_SERVICE_UUID "8227e4a5-8f9f-4a8c-8a57-f2dfc503b54c"
#define LU_CMD_UUID     "5b7d7dce-1c3f-4e06-a460-85885a787c3b"
#define LU_DATA_UUID    "05196c20-14f3-4202-a9bc-bce5caa83d2c"
#define LU_STATUS_UUID  "02ae1cae-ff42-454d-951a-02fdf52e442b"

extern int selectedScene;
extern bool mirrorMode;

static BLECharacteristic *luStatusChar = nullptr;
static bool luConnected = false;

// Transfer state
static uint8_t *luRxBuffer = nullptr;
static size_t luRxCapacity = 0;
static bool luReceiving = false;
static uint8_t luSlot = 0;
static int luImgW = 0;
static int luImgH = 0;
static uint32_t luExpectedLen = 0;
static uint32_t luExpectedCrc = 0;
static uint32_t luReceivedLen = 0;
static uint16_t luExpectedSeq = 0;

// Deferred actions for the main loop
static volatile bool luPendingSave = false;
static volatile bool luPendingRestore = false;
static volatile int luPendingProgress = -1;
static volatile int luPendingError = -1;

static void luNotify(const uint8_t *data, size_t len) {
    if (!luConnected || !luStatusChar) return;
    luStatusChar->setValue((uint8_t *)data, len);
    luStatusChar->notify();
}

static void luNotifyInfo() {
    uint8_t msg[4] = {'I', (uint8_t)selectedScene,
                      (uint8_t)(mirrorMode ? 1 : 0),
                      (uint8_t)(customMascotActive ? 1 : 0)};
    luNotify(msg, sizeof(msg));
}

class LuServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer *server) override {
        luConnected = true;
        Serial.println("BLE connected");
    }
    void onDisconnect(BLEServer *server) override {
        luConnected = false;
        luReceiving = false;
        Serial.println("BLE disconnected, advertising again");
        BLEDevice::startAdvertising();
    }
};

class LuCmdCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *chr) override {
        String value = chr->getValue();
        if (value.length() < 1) return;
        const uint8_t *d = (const uint8_t *)value.c_str();

        switch (d[0]) {
            case 'B': {  // Begin: slot, w u16, h u16, total u32, crc u32
                if (value.length() < 14) { luPendingError = 1; return; }
                luSlot = d[1];
                luImgW = d[2] | (d[3] << 8);
                luImgH = d[4] | (d[5] << 8);
                luExpectedLen = d[6] | (d[7] << 8) | (d[8] << 16) |
                                ((uint32_t)d[9] << 24);
                luExpectedCrc = d[10] | (d[11] << 8) | (d[12] << 16) |
                                ((uint32_t)d[13] << 24);
                if (luSlot != 0) { luPendingError = 2; return; }  // mascot only for now
                if (luImgW <= 0 || luImgH <= 0 ||
                    luImgW > MASCOT_MAX_W || luImgH > MASCOT_MAX_H ||
                    luExpectedLen != mascotPayloadSize(luImgW, luImgH)) {
                    luPendingError = 3;
                    return;
                }
                if (!luRxBuffer) {
                    luRxCapacity = mascotPayloadSize(MASCOT_MAX_W, MASCOT_MAX_H);
                    luRxBuffer = (uint8_t *)ps_malloc(luRxCapacity);
                    if (!luRxBuffer) luRxBuffer = (uint8_t *)malloc(luRxCapacity);
                    if (!luRxBuffer) { luPendingError = 4; return; }
                }
                luReceivedLen = 0;
                luExpectedSeq = 0;
                luReceiving = true;
                luPendingProgress = 0;
                Serial.print("BLE image begin: ");
                Serial.print(luImgW);
                Serial.print("x");
                Serial.print(luImgH);
                Serial.print(", ");
                Serial.print(luExpectedLen);
                Serial.println(" bytes");
                break;
            }
            case 'E':  // End: verify + save on the main loop
                if (!luReceiving) { luPendingError = 5; return; }
                luReceiving = false;
                if (luReceivedLen != luExpectedLen) {
                    luPendingError = 6;
                    return;
                }
                luPendingSave = true;
                break;
            case 'R':  // Restore built-in mascot
                luPendingRestore = true;
                break;
            case 'C':  // Set scene
                if (value.length() >= 2 && d[1] < 9) {
                    selectedScene = d[1];
                    luNotifyInfo();
                }
                break;
            case 'M':  // Toggle prism mirror
                mirrorMode = !mirrorMode;
                luNotifyInfo();
                break;
            default:
                luPendingError = 1;
                break;
        }
    }
};

class LuDataCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *chr) override {
        if (!luReceiving || !luRxBuffer) return;
        String value = chr->getValue();
        if (value.length() < 3) return;
        const uint8_t *d = (const uint8_t *)value.c_str();
        uint16_t seq = d[0] | (d[1] << 8);
        if (seq != luExpectedSeq) {
            luPendingError = 7;  // out-of-order chunk
            luReceiving = false;
            return;
        }
        size_t chunkLen = value.length() - 2;
        if (luReceivedLen + chunkLen > luExpectedLen) {
            luPendingError = 8;
            luReceiving = false;
            return;
        }
        memcpy(luRxBuffer + luReceivedLen, d + 2, chunkLen);
        luReceivedLen += chunkLen;
        luExpectedSeq++;
        luPendingProgress =
            (int)(luReceivedLen * 100 / luExpectedLen);
    }
};

static void bleImageBegin() {
    BLEDevice::init("LittleUniverse");
    BLEDevice::setMTU(247);

    BLEServer *server = BLEDevice::createServer();
    server->setCallbacks(new LuServerCallbacks());

    BLEService *service = server->createService(LU_SERVICE_UUID);

    BLECharacteristic *cmdChar = service->createCharacteristic(
        LU_CMD_UUID, BLECharacteristic::PROPERTY_WRITE);
    cmdChar->setCallbacks(new LuCmdCallbacks());

    BLECharacteristic *dataChar = service->createCharacteristic(
        LU_DATA_UUID, BLECharacteristic::PROPERTY_WRITE);
    dataChar->setCallbacks(new LuDataCallbacks());

    luStatusChar = service->createCharacteristic(
        LU_STATUS_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
    luStatusChar->addDescriptor(new BLE2902());

    service->start();

    BLEAdvertising *advertising = BLEDevice::getAdvertising();
    advertising->addServiceUUID(LU_SERVICE_UUID);
    advertising->setScanResponse(true);
    BLEDevice::startAdvertising();

    Serial.println("BLE advertising as LittleUniverse");
}

// Call every loop iteration: handles deferred save/restore and
// progress/error notifications on the main task.
static void bleImageLoop() {
    if (luPendingProgress >= 0) {
        uint8_t msg[2] = {'P', (uint8_t)luPendingProgress};
        luNotify(msg, sizeof(msg));
        luPendingProgress = -1;
    }
    if (luPendingError >= 0) {
        uint8_t msg[2] = {'X', (uint8_t)luPendingError};
        luNotify(msg, sizeof(msg));
        Serial.print("BLE transfer error: ");
        Serial.println(luPendingError);
        luPendingError = -1;
    }
    if (luPendingSave) {
        luPendingSave = false;
        if (luCrc32(luRxBuffer, luExpectedLen) != luExpectedCrc) {
            uint8_t msg[2] = {'X', 9};  // CRC mismatch, old image kept
            luNotify(msg, sizeof(msg));
            Serial.println("BLE image CRC mismatch");
        } else if (mascotSave(luImgW, luImgH, luRxBuffer, luExpectedLen)) {
            uint8_t msg[1] = {'O'};
            luNotify(msg, sizeof(msg));
            luNotifyInfo();
            Serial.println("BLE mascot saved");
        } else {
            uint8_t msg[2] = {'X', 10};  // save failed
            luNotify(msg, sizeof(msg));
            Serial.println("BLE mascot save failed");
        }
    }
    if (luPendingRestore) {
        luPendingRestore = false;
        mascotClear();
        uint8_t msg[1] = {'O'};
        luNotify(msg, sizeof(msg));
        luNotifyInfo();
        Serial.println("Built-in mascot restored");
    }
}
