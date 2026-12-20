#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <math.h>
#include "buttons.h"
#include "mascot_bitmap.h"
#include "ble_image.h"

// Little Universe - Pixel Dream
// Homepage V1.1 + BLE image transfer
// ESP32-S3 + ST7789 240x240 + prism projection
//
// Controls:
//   KEY_PLUS  (GPIO4) short press: next scene
//   KEY_MINUS (GPIO0) short press: previous scene
//   KEY_PLUS long press (>0.8s): toggle prism mirror mode
//
// Mascot bitmap can be replaced from the phone over BLE and is
// saved in LittleFS; see docs/BLE-PROTOCOL.md.

// ==============================
// Hardware (same as Christmas V1.0)
// ==============================

#define LCD_SCLK 38
#define LCD_MOSI 39
#define LCD_CS   21
#define LCD_DC   45
#define LCD_RST  40
#define LCD_BL   46

#define BAT_EN    2
#define KEY_PLUS  4
#define KEY_MINUS 0

#define W 240
#define H 240

Adafruit_ST7789 tft(&SPI, LCD_CS, LCD_DC, LCD_RST);
GFXcanvas16 canvas(W, H);

// Prism display settings
bool mirrorMode = false;
const uint8_t LCD_ROTATION = 0;

// ==============================
// Pixel Dream palette
// ==============================

uint16_t rgb(int r, int g, int b) {
    return tft.color565(
        constrain(r, 0, 255),
        constrain(g, 0, 255),
        constrain(b, 0, 255)
    );
}

uint16_t dimColor(int r, int g, int b, float brightness) {
    brightness = constrain(brightness, 0.0f, 1.0f);
    return rgb(r * brightness, g * brightness, b * brightness);
}

// Palette from the design brief
uint16_t COL_BG()     { return rgb(8, 11, 18); }       // #080B12
uint16_t COL_PANEL()  { return rgb(17, 24, 39); }      // #111827
uint16_t COL_MINT()   { return rgb(103, 240, 176); }   // #67F0B0
uint16_t COL_BLUE()   { return rgb(115, 191, 255); }   // #73BFFF
uint16_t COL_GOLD()   { return rgb(255, 213, 138); }   // #FFD58A
uint16_t COL_PINK()   { return rgb(255, 145, 184); }   // #FF91B8
uint16_t COL_PURPLE() { return rgb(169, 139, 255); }   // #A98BFF
uint16_t COL_WHITE()  { return rgb(235, 244, 255); }

// ==============================
// Scenes
// ==============================

#define SCENE_COUNT 9

const char *sceneNames[SCENE_COUNT] = {
    "AI SPIRIT",
    "STARRY SKY",
    "CHRISTMAS",
    "OCEAN",
    "MUSIC",
    "ALBUM",
    "PET",
    "CLOCK",
    "ANNIVERSARY"
};

int selectedScene = 0;

// Theme colour per scene
void sceneColor(int scene, int &r, int &g, int &b) {
    switch (scene) {
        case 0: r = 103; g = 240; b = 176; break;  // mint
        case 1: r = 115; g = 191; b = 255; break;  // blue
        case 2: r = 64;  g = 230; b = 135; break;  // green
        case 3: r = 80;  g = 200; b = 255; break;  // ocean blue
        case 4: r = 169; g = 139; b = 255; break;  // purple
        case 5: r = 255; g = 213; b = 138; break;  // gold
        case 6: r = 255; g = 180; b = 120; break;  // warm orange
        case 7: r = 180; g = 220; b = 255; break;  // pale blue
        default: r = 255; g = 145; b = 184; break; // pink
    }
}

// ==============================
// State
// ==============================

unsigned long lastFrame = 0;
float animTime = 0;

// Background stars (fixed positions, twinkling)
#define STAR_COUNT 70
struct Star {
    int16_t x;
    int16_t y;
    float phase;
    uint8_t size;
};
Star stars[STAR_COUNT];

// Orbiting particles around the spirit
#define ORBIT_COUNT 26
struct OrbitParticle {
    float angle;
    float radius;
    float speed;
    float phase;
    uint8_t type;  // 0 mint, 1 gold, 2 pink, 3 blue
};
OrbitParticle orbit[ORBIT_COUNT];

// Per-scene background particles (positions derived from animTime,
// so no per-frame state to keep in sync when scenes switch)
#define BG_COUNT 90
struct BgParticle {
    float x, y, speed, phase;
    uint8_t type, size;
};
BgParticle bg[BG_COUNT];

float randFloat(float a, float b) {
    return a + (b - a) * random(0, 10001) / 10000.0f;
}

void initParticles() {
    for (int i = 0; i < STAR_COUNT; i++) {
        stars[i].x = random(W);
        stars[i].y = random(H);
        stars[i].phase = randFloat(0, 2 * PI);
        stars[i].size = (random(100) < 18) ? 2 : 1;
    }
    for (int i = 0; i < ORBIT_COUNT; i++) {
        orbit[i].angle = randFloat(0, 2 * PI);
        orbit[i].radius = randFloat(52, 66);
        orbit[i].speed = randFloat(0.25f, 0.55f);
        orbit[i].phase = randFloat(0, 2 * PI);
        orbit[i].type = random(4);
    }
    for (int i = 0; i < BG_COUNT; i++) {
        bg[i].x = randFloat(0, W);
        bg[i].y = randFloat(0, H);
        bg[i].speed = randFloat(0.5f, 1.5f);
        bg[i].phase = randFloat(0, 2 * PI);
        bg[i].type = random(4);
        bg[i].size = 1 + random(3);
    }
}

// ==============================
// Pixel drawing helpers
// ==============================

// One "pixel" of the 2x pixel grid
void px(int x, int y, int w, int h, uint16_t color) {
    canvas.fillRect(x, y, w, h, color);
}

// Small 4-point pixel sparkle
void drawSparkle(int cx, int cy, int r, uint16_t color) {
    canvas.drawPixel(cx, cy, color);
    canvas.drawPixel(cx - r, cy, color);
    canvas.drawPixel(cx + r, cy, color);
    canvas.drawPixel(cx, cy - r, color);
    canvas.drawPixel(cx, cy + r, color);
    if (r > 1) {
        canvas.drawPixel(cx - 1, cy, color);
        canvas.drawPixel(cx + 1, cy, color);
        canvas.drawPixel(cx, cy - 1, color);
        canvas.drawPixel(cx, cy + 1, color);
    }
}

void drawCenteredText(const char *text, int y, uint8_t size, uint16_t color) {
    canvas.setTextWrap(false);
    canvas.setTextSize(size);
    canvas.setTextColor(color);
    int textWidth = strlen(text) * 6 * size;
    canvas.setCursor((W - textWidth) / 2, y);
    canvas.print(text);
}

// ==============================
// Background
// ==============================

static float wrapPos(float v, float span) {
    float m = fmodf(v, span);
    return m < 0 ? m + span : m;
}

static void drawHeart(int cx, int cy, int s, uint16_t color) {
    // tiny pixel heart, s = half width (2..4)
    px(cx - s, cy - s + 1, s, s, color);
    px(cx + 1, cy - s + 1, s, s, color);
    px(cx - s, cy, 2 * s + 1, s - 1, color);
    for (int i = 0; i < s; i++) {
        px(cx - s + i, cy + s - 1 + i, 2 * (s - i) + 1, 1, color);
    }
}

static void drawNote(int x, int y, uint16_t color) {
    px(x, y + 6, 4, 3, color);          // note head
    px(x + 3, y - 4, 1, 11, color);     // stem
    px(x + 3, y - 4, 4, 2, color);      // flag
}

static void drawPaw(int cx, int cy, uint16_t color) {
    canvas.fillCircle(cx, cy + 2, 3, color);        // pad
    canvas.fillCircle(cx - 5, cy - 2, 2, color);    // toes
    canvas.fillCircle(cx - 2, cy - 4, 2, color);
    canvas.fillCircle(cx + 2, cy - 4, 2, color);
    canvas.fillCircle(cx + 5, cy - 2, 2, color);
}

void drawBackground() {
    // Pure black reads as transparent through the prism, so keep
    // the base black; each scene gets its own animated layer.
    canvas.fillScreen(0x0000);

    int sr, sg, sb;
    sceneColor(selectedScene, sr, sg, sb);
    float t = animTime;

    // Soft scene-colour halo rings behind the mascot
    for (int i = 0; i < 3; i++) {
        float pulse = 0.5f + 0.5f * sinf(t * 1.2f + i * 1.1f);
        canvas.drawCircle(120, 94, 60 + i * 14,
                          dimColor(sr, sg, sb, 0.05f + 0.05f * pulse));
    }

    // Base twinkling stars (all scenes, denser for starry sky)
    int starN = (selectedScene == 1) ? STAR_COUNT : STAR_COUNT / 2;
    for (int i = 0; i < starN; i++) {
        Star &st = stars[i];
        float twinkle = 0.35f + 0.65f *
            (0.5f + 0.5f * sinf(t * 1.6f + st.phase));
        uint16_t color = dimColor(190, 220, 255, twinkle * 0.7f);
        if (st.size == 2) drawSparkle(st.x, st.y, 1, color);
        else canvas.drawPixel(st.x, st.y, color);
    }

    switch (selectedScene) {
        case 0: {  // AI SPIRIT: rising data sparks + circuit traces
            for (int i = 0; i < 55; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y - t * 22 * q.speed, H);
                int x = (int)(q.x + sinf(t * 2 + q.phase) * 3);
                float tw = 0.4f + 0.6f * (0.5f + 0.5f * sinf(t * 3 + q.phase));
                uint16_t c = (q.type == 0) ? dimColor(103, 240, 176, tw)
                           : (q.type == 1) ? dimColor(115, 191, 255, tw)
                                           : dimColor(235, 244, 255, tw * 0.8f);
                if (q.size == 3) px(x, y, 2, 2, c);
                else canvas.drawPixel(x, y, c);
            }
            const int traceY[4] = {42, 66, 128, 148};
            for (int i = 0; i < 4; i++) {
                canvas.drawFastHLine(8, traceY[i], 52, dimColor(103, 240, 176, 0.18f));
                canvas.drawFastHLine(W - 60, traceY[i], 52, dimColor(103, 240, 176, 0.18f));
                int dx = 8 + (int)wrapPos(t * 46 + i * 31, 52);
                px(dx, traceY[i] - 1, 3, 3, dimColor(103, 240, 176, 0.9f));
                int dx2 = W - 60 + (int)wrapPos(t * 46 + i * 47, 52);
                px(dx2, traceY[i] - 1, 3, 3, dimColor(115, 191, 255, 0.9f));
            }
            break;
        }
        case 1: {  // STARRY SKY: milky way band, moon, shooting star
            for (int i = 0; i < 130; i++) {
                float u = (i * 37 % 240);
                float off = ((i * 53) % 41) - 20;
                int x = (int)u;
                int y = (int)(u * 0.55f + 18 + off);
                if (y < 0 || y >= H) continue;
                float tw = 0.25f + 0.55f * (0.5f + 0.5f * sinf(t * 2 + i));
                canvas.drawPixel(x, y, dimColor(200, 215, 255, tw));
            }
            // crescent moon, top right
            canvas.fillCircle(206, 40, 13, dimColor(255, 231, 170, 0.95f));
            canvas.fillCircle(214, 35, 12, 0x0000);
            // shooting star every ~6 s
            float cyc = fmodf(t, 6.0f);
            if (cyc < 0.9f) {
                float k = cyc / 0.9f;
                int hx = (int)(196 - k * 120);
                int hy = (int)(26 + k * 64);
                for (int j = 0; j < 16; j++) {
                    float f = 1.0f - j / 16.0f;
                    canvas.drawPixel(hx + j * 2, hy - j,
                                     dimColor(235, 244, 255, f));
                }
                drawSparkle(hx, hy, 2, dimColor(255, 255, 255, 1.0f));
            }
            break;
        }
        case 2: {  // CHRISTMAS: falling snow + string lights
            for (int i = 0; i < 75; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y + t * 16 * q.speed, H);
                int x = (int)(q.x + sinf(t * 1.4f + q.phase) * 6);
                float tw = 0.45f + 0.55f * (0.5f + 0.5f * sinf(t * 2.4f + q.phase));
                uint16_t c = dimColor(240, 248, 255, tw);
                if (q.size == 3) px(x, y, 2, 2, c);
                else canvas.drawPixel(x, y, c);
            }
            const int cols[4][3] = {{255,90,90},{255,213,138},{103,240,176},{115,191,255}};
            for (int i = 0; i <= 16; i++) {
                int x = 12 + i * 13;
                int y = 34 + (int)(sinf(i / 16.0f * PI) * 10);
                float tw = 0.35f + 0.65f * (0.5f + 0.5f * sinf(t * 3 + i * 1.7f));
                const int *cc = cols[i % 4];
                canvas.fillCircle(x, y, 2, dimColor(cc[0], cc[1], cc[2], tw));
                if (i < 16) canvas.drawLine(x, y, x + 13,
                    34 + (int)(sinf((i + 1) / 16.0f * PI) * 10),
                    dimColor(120, 160, 140, 0.35f));
            }
            break;
        }
        case 3: {  // OCEAN: rising bubbles + waves + light rays
            for (int i = 0; i < 5; i++) {
                int x0 = 26 + i * 46;
                canvas.drawLine(x0, 0, x0 - 26, 150,
                                dimColor(115, 191, 255, 0.10f + 0.05f * sinf(t + i)));
            }
            for (int i = 0; i < 38; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y - t * 15 * q.speed, H);
                int x = (int)(q.x + sinf(t * 2.2f + q.phase) * 4);
                int r = 1 + q.size;
                canvas.drawCircle(x, y, r, dimColor(160, 220, 255, 0.55f));
                canvas.drawPixel(x - r / 2, y - r / 2,
                                 dimColor(255, 255, 255, 0.8f));
            }
            for (int wv = 0; wv < 2; wv++) {
                for (int x = 0; x < W; x += 3) {
                    int y = 152 + wv * 9 +
                            (int)(sinf(x * 0.07f + t * 2.2f + wv * 1.6f) * 3);
                    canvas.drawPixel(x, y,
                        dimColor(80, 200, 255, wv ? 0.30f : 0.5f));
                }
            }
            break;
        }
        case 4: {  // MUSIC: equalizer bars + floating notes
            const int cols[3][3] = {{169,139,255},{255,145,184},{115,191,255}};
            for (int i = 0; i < 20; i++) {
                float v = 0.5f + 0.5f * sinf(t * 4.2f + i * 1.31f) *
                          sinf(t * 2.3f + i * 0.7f);
                int hgt = 4 + (int)(v * 24);
                const int *cc = cols[i % 3];
                px(10 + i * 11, 188 - hgt, 7, hgt,
                   dimColor(cc[0], cc[1], cc[2], 0.34f));
                px(10 + i * 11, 188 - hgt, 7, 2,
                   dimColor(cc[0], cc[1], cc[2], 0.85f));
            }
            for (int i = 0; i < 12; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y - t * 13 * q.speed, 170);
                int x = (int)(q.x + sinf(t * 1.8f + q.phase) * 5);
                const int *cc = cols[q.type % 3];
                float tw = 0.45f + 0.55f * (0.5f + 0.5f * sinf(t * 2 + q.phase));
                drawNote(x, y, dimColor(cc[0], cc[1], cc[2], tw));
            }
            break;
        }
        case 5: {  // ALBUM: warm drifting bokeh + sparkles
            for (int i = 0; i < 24; i++) {
                BgParticle &q = bg[i];
                int x = (int)wrapPos(q.x + sinf(t * 0.24f + q.phase) * 14, W);
                int y = (int)wrapPos(q.y + cosf(t * 0.19f + q.phase) * 10, H);
                int r = 4 + q.size * 3;
                float tw = 0.5f + 0.5f * sinf(t * 0.9f + q.phase);
                uint16_t c = (q.type % 2)
                    ? dimColor(255, 213, 138, 0.05f + 0.07f * tw)
                    : dimColor(255, 145, 184, 0.05f + 0.07f * tw);
                canvas.fillCircle(x, y, r, c);
                canvas.drawCircle(x, y, r, dimColor(255, 213, 138, 0.10f + 0.10f * tw));
            }
            for (int i = 24; i < 44; i++) {
                BgParticle &q = bg[i];
                float tw = 0.3f + 0.7f * (0.5f + 0.5f * sinf(t * 2.6f + q.phase));
                drawSparkle((int)q.x, (int)q.y, 1,
                            dimColor(255, 231, 190, tw));
            }
            break;
        }
        case 6: {  // PET: fading paw prints + floating hearts
            const int paws[8][2] = {{34,52},{206,58},{28,120},{212,126},
                                    {44,160},{198,164},{70,36},{172,34}};
            for (int i = 0; i < 8; i++) {
                float tw = 0.5f + 0.5f * sinf(t * 1.1f + i * 1.9f);
                drawPaw(paws[i][0], paws[i][1],
                        dimColor(255, 180, 120, 0.14f + 0.30f * tw));
            }
            for (int i = 0; i < 14; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y - t * 11 * q.speed, H);
                int x = (int)(q.x + sinf(t * 1.6f + q.phase) * 5);
                float tw = 0.4f + 0.6f * (0.5f + 0.5f * sinf(t * 2 + q.phase));
                drawHeart(x, y, 2 + (q.size > 2 ? 1 : 0),
                          dimColor(255, 150, 140, tw * 0.85f));
            }
            break;
        }
        case 7: {  // CLOCK: big tick ring + sweeping hands
            const int cx = 120, cy = 94, R = 82;
            for (int i = 0; i < 60; i++) {
                float a = i / 60.0f * 2 * PI;
                bool hour = (i % 5 == 0);
                int r1 = R - (hour ? 9 : 5);
                canvas.drawLine(cx + (int)(cosf(a) * r1), cy + (int)(sinf(a) * r1),
                                cx + (int)(cosf(a) * R), cy + (int)(sinf(a) * R),
                                dimColor(180, 220, 255, hour ? 0.75f : 0.30f));
            }
            canvas.drawCircle(cx, cy, R + 4, dimColor(180, 220, 255, 0.22f));
            float sa = t * (2 * PI / 12.0f) - PI / 2;   // 12 s per revolution
            canvas.drawLine(cx, cy, cx + (int)(cosf(sa) * (R - 14)),
                            cy + (int)(sinf(sa) * (R - 14)),
                            dimColor(255, 145, 184, 0.55f));
            float ma = t * (2 * PI / 240.0f) - PI / 2 + 1.2f;
            canvas.drawLine(cx, cy, cx + (int)(cosf(ma) * (R - 30)),
                            cy + (int)(sinf(ma) * (R - 30)),
                            dimColor(235, 244, 255, 0.4f));
            break;
        }
        default: {  // ANNIVERSARY: falling hearts + confetti
            const int cols[3][3] = {{255,145,184},{255,213,138},{169,139,255}};
            for (int i = 0; i < 20; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y + t * 14 * q.speed, H);
                int x = (int)(q.x + sinf(t * 1.7f + q.phase) * 7);
                const int *cc = cols[q.type % 3];
                float tw = 0.5f + 0.5f * (0.5f + 0.5f * sinf(t * 2.2f + q.phase));
                drawHeart(x, y, 2 + (q.size > 2 ? 1 : 0),
                          dimColor(cc[0], cc[1], cc[2], tw));
            }
            for (int i = 20; i < 55; i++) {
                BgParticle &q = bg[i];
                int y = (int)wrapPos(q.y + t * 24 * q.speed, H);
                int x = (int)(q.x + sinf(t * 3 + q.phase) * 4);
                const int *cc = cols[q.type % 3];
                if (((int)(t * 3 + q.phase) % 2) == 0)
                    px(x, y, 3, 2, dimColor(cc[0], cc[1], cc[2], 0.8f));
                else
                    px(x, y, 2, 3, dimColor(cc[0], cc[1], cc[2], 0.8f));
            }
            break;
        }
    }
}

// ==============================
// Mascot: user-provided cut-out bitmap (mascot_bitmap.h)
// Black background pixels are transparent via the mask, so the
// star field and orbit particles show through on the prism.
// ==============================

void drawMascot(int cx, int cy) {
    // Breathing bob
    int bob = (int)roundf(sinf(animTime * 1.8f) * 2.0f);

    int r, g, b;
    sceneColor(selectedScene, r, g, b);

    // Orbiting particles; ring colour follows the selected scene.
    for (int i = 0; i < ORBIT_COUNT; i++) {
        OrbitParticle &p = orbit[i];
        float a = p.angle + animTime * p.speed;
        int x = cx + (int)(cosf(a) * (p.radius + 16));
        int y = cy + (int)(sinf(a) * (p.radius + 16) * 0.52f);
        float twinkle = 0.5f + 0.5f * sinf(animTime * 3 + p.phase);
        uint16_t color;
        switch (p.type) {
            case 1: color = dimColor(255, 213, 138, 0.4f + 0.6f * twinkle); break;
            case 2: color = dimColor(255, 145, 184, 0.4f + 0.6f * twinkle); break;
            case 3: color = dimColor(115, 191, 255, 0.4f + 0.6f * twinkle); break;
            default: color = dimColor(103, 240, 176, 0.4f + 0.6f * twinkle); break;
        }
        canvas.drawPixel(x, y, color);
        if (twinkle > 0.92f) drawSparkle(x, y, 1, color);
    }

    // Bitmap with transparency mask, written straight into the
    // frame buffer for speed. Uses the BLE-saved custom mascot
    // when present, otherwise the built-in bitmap.
    uint16_t *buffer = canvas.getBuffer();
    int imgW = customMascotActive ? customMascotW : MASCOT_W;
    int imgH = customMascotActive ? customMascotH : MASCOT_H;
    const uint8_t *customMask = customMascotActive
        ? customMascotData + (size_t)imgW * imgH * 2 : nullptr;
    int x0 = cx - imgW / 2;
    int y0 = cy - imgH / 2 + bob;

    for (int y = 0; y < imgH; y++) {
        int screenY = y0 + y;
        if (screenY < 0 || screenY >= H) continue;
        for (int x = 0; x < imgW; x++) {
            int idx = y * imgW + x;
            uint8_t maskByte = customMascotActive
                ? customMask[idx >> 3]
                : pgm_read_byte(&mascotMask[idx >> 3]);
            if (!(maskByte & (1 << (7 - (idx & 7))))) continue;
            int screenX = x0 + x;
            if (screenX < 0 || screenX >= W) continue;
            buffer[screenY * W + screenX] = customMascotActive
                ? ((const uint16_t *)customMascotData)[idx]
                : pgm_read_word(&mascotBitmap[idx]);
        }
    }

    // Soft glow base in the selected scene colour
    int baseY = y0 + imgH + 3;
    canvas.drawFastHLine(cx - 34, baseY, 68, dimColor(r, g, b, 0.28f));
    canvas.drawFastHLine(cx - 24, baseY + 2, 48, dimColor(r, g, b, 0.16f));
}

// ==============================
// Scene icons (16x16 pixel, programmatic)
// Drawn inside a 20x20 cell centred at (cx, cy).
// ==============================

void drawSceneIcon(int scene, int cx, int cy, float brightness) {
    int r, g, b;
    sceneColor(scene, r, g, b);
    uint16_t c = dimColor(r, g, b, brightness);
    uint16_t w = dimColor(235, 244, 255, brightness);
    uint16_t gold = dimColor(255, 213, 138, brightness);
    uint16_t pink = dimColor(255, 145, 184, brightness);

    int x = cx - 8;
    int y = cy - 8;

    switch (scene) {
        case 0:  // AI spirit: mascot face in red hood
            px(x + 2, y + 1, 12, 13, dimColor(214, 40, 48, brightness));
            px(x + 3, y + 3, 10, 10, w);
            px(x + 4, y + 4, 8, 8, dimColor(255, 216, 84, brightness));
            px(x + 5, y + 7, 2, 3, rgb(24, 20, 18));
            px(x + 9, y + 7, 2, 3, rgb(24, 20, 18));
            px(x + 11, y + 0, 4, 3, dimColor(214, 40, 48, brightness));
            break;
        case 1:  // Starry sky: moon + star
            px(x + 3, y + 2, 8, 12, gold);
            px(x + 6, y + 1, 7, 14, rgb(5, 8, 14));
            drawSparkle(x + 12, y + 4, 2, w);
            canvas.drawPixel(x + 13, y + 11, w);
            canvas.drawPixel(x + 10, y + 13, w);
            break;
        case 2:  // Christmas: tree
            px(x + 7, y + 1, 2, 2, gold);
            px(x + 6, y + 3, 4, 3, c);
            px(x + 4, y + 6, 8, 3, c);
            px(x + 2, y + 9, 12, 4, c);
            px(x + 7, y + 13, 2, 3, dimColor(160, 100, 60, brightness));
            canvas.drawPixel(x + 6, y + 7, pink);
            canvas.drawPixel(x + 10, y + 10, gold);
            canvas.drawPixel(x + 5, y + 11, w);
            break;
        case 3:  // Ocean: fish
            px(x + 3, y + 5, 9, 6, c);
            px(x + 12, y + 4, 3, 3, c);
            px(x + 12, y + 9, 3, 3, c);
            canvas.drawPixel(x + 5, y + 7, rgb(5, 8, 14));
            canvas.drawPixel(x + 4, y + 2, w);
            canvas.drawPixel(x + 11, y + 1, w);
            canvas.drawPixel(x + 8, y + 13, c);
            canvas.drawPixel(x + 12, y + 13, c);
            break;
        case 4:  // Music: note
            px(x + 10, y + 2, 2, 10, c);
            px(x + 10, y + 2, 5, 3, c);
            px(x + 5, y + 11, 6, 4, c);
            canvas.drawPixel(x + 3, y + 5, gold);
            canvas.drawPixel(x + 13, y + 9, pink);
            break;
        case 5:  // Album: photo frame
            canvas.drawRect(x + 2, y + 3, 12, 10, gold);
            px(x + 4, y + 9, 4, 3, c);
            px(x + 8, y + 7, 4, 5, c);
            canvas.drawPixel(x + 11, y + 5, pink);
            canvas.drawPixel(x + 12, y + 5, pink);
            break;
        case 6:  // Pet: cat face
            px(x + 3, y + 4, 3, 3, c);
            px(x + 10, y + 4, 3, 3, c);
            px(x + 3, y + 6, 10, 8, c);
            canvas.drawPixel(x + 6, y + 9, rgb(5, 8, 14));
            canvas.drawPixel(x + 10, y + 9, rgb(5, 8, 14));
            canvas.drawPixel(x + 8, y + 11, pink);
            break;
        case 7:  // Clock
            canvas.drawCircle(cx, cy, 7, c);
            canvas.drawFastVLine(cx, cy - 5, 5, w);
            canvas.drawFastHLine(cx, cy, 4, w);
            canvas.drawPixel(cx, cy, gold);
            break;
        default:  // Anniversary: heart
            px(x + 3, y + 4, 4, 4, pink);
            px(x + 9, y + 4, 4, 4, pink);
            px(x + 3, y + 7, 10, 3, pink);
            px(x + 5, y + 10, 6, 2, pink);
            px(x + 7, y + 12, 2, 2, pink);
            drawSparkle(x + 13, y + 3, 1, gold);
            break;
    }
}

void drawSceneBar() {
    // 9 icons, 24 px pitch, centred
    const int pitch = 24;
    const int startX = (W - pitch * (SCENE_COUNT - 1)) / 2;
    const int cy = 198;

    for (int i = 0; i < SCENE_COUNT; i++) {
        int cx = startX + i * pitch;
        bool selected = (i == selectedScene);

        if (selected) {
            int r, g, b;
            sceneColor(i, r, g, b);
            float pulse = 0.75f + 0.25f * sinf(animTime * 3.0f);
            uint16_t frame = dimColor(r, g, b, pulse);
            // Pixel corner brackets instead of a plain box
            int x0 = cx - 11, y0 = cy - 11, x1 = cx + 11, y1 = cy + 11;
            canvas.drawFastHLine(x0, y0, 5, frame);
            canvas.drawFastVLine(x0, y0, 5, frame);
            canvas.drawFastHLine(x1 - 4, y0, 5, frame);
            canvas.drawFastVLine(x1, y0, 5, frame);
            canvas.drawFastHLine(x0, y1, 5, frame);
            canvas.drawFastVLine(x0, y1 - 4, 5, frame);
            canvas.drawFastHLine(x1 - 4, y1, 5, frame);
            canvas.drawFastVLine(x1, y1 - 4, 5, frame);
            // Selection dot under the icon
            px(cx - 1, cy + 15, 3, 2, frame);
        }

        drawSceneIcon(i, cx, cy, selected ? 1.0f : 0.38f);
    }
}

// ==============================
// Homepage layout
// ==============================

void drawHomepage() {
    drawBackground();

    // Title
    drawCenteredText("LITTLE UNIVERSE", 10, 1, COL_WHITE());
    drawCenteredText("PIXEL DREAM", 20, 1, dimColor(169, 139, 255, 0.9f));
    drawSparkle(34, 14, 2, dimColor(255, 213, 138, 0.9f));
    drawSparkle(206, 14, 2, dimColor(103, 240, 176, 0.9f));

    // Central mascot; orbit and glow follow the selected scene colour
    drawMascot(120, 94);

    // Selected scene name
    int r, g, b;
    sceneColor(selectedScene, r, g, b);
    drawCenteredText(sceneNames[selectedScene], 162, 2, rgb(r, g, b));

    // Scene icon bar
    drawSceneBar();

    // Hint
    drawCenteredText("-  SELECT  +", 226, 1, dimColor(150, 170, 200, 0.8f));
}

// ==============================
// Buttons
// ==============================

Button btnPlus  = {KEY_PLUS,  HIGH, 0, false};
Button btnMinus = {KEY_MINUS, HIGH, 0, false};

void selectScene(int delta) {
    selectedScene = (selectedScene + delta + SCENE_COUNT) % SCENE_COUNT;
    mascotLoad(selectedScene);  // each scene has its own image
    Serial.print("Scene: ");
    Serial.println(sceneNames[selectedScene]);
}

void updateButtons() {
    unsigned long now = millis();

    int plusEvent = updateButton(btnPlus, now);
    int minusEvent = updateButton(btnMinus, now);

    if (plusEvent == 1) selectScene(+1);
    if (minusEvent == 1) selectScene(-1);

    if (plusEvent == 2) {
        mirrorMode = !mirrorMode;
        Serial.print("Mirror mode: ");
        Serial.println(mirrorMode ? "ON" : "OFF");
    }
}

// ==============================
// LCD refresh (same as Christmas V1.0)
// ==============================

void displayFrame() {
    uint16_t *buffer = canvas.getBuffer();

    if (mirrorMode) {
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W / 2; x++) {
                int a = y * W + x;
                int b = y * W + W - 1 - x;
                uint16_t temp = buffer[a];
                buffer[a] = buffer[b];
                buffer[b] = temp;
            }
        }
    }

    tft.drawRGBBitmap(0, 0, buffer, W, H);
}

// ==============================
// Setup / loop
// ==============================

void setup() {
    Serial.begin(115200);

    pinMode(BAT_EN, OUTPUT);
    digitalWrite(BAT_EN, HIGH);

    pinMode(KEY_PLUS, INPUT_PULLUP);
    pinMode(KEY_MINUS, INPUT_PULLUP);

    pinMode(LCD_BL, OUTPUT);
    digitalWrite(LCD_BL, LOW);

    SPI.begin(LCD_SCLK, -1, LCD_MOSI, LCD_CS);

    tft.init(W, H);
    tft.setSPISpeed(40000000);
    tft.setRotation(LCD_ROTATION);
    tft.invertDisplay(true);
    tft.fillScreen(0x0000);

    digitalWrite(LCD_BL, HIGH);

    if (canvas.getBuffer() == nullptr) {
        Serial.println("Frame buffer error!");
        while (true) delay(1000);
    }

    randomSeed(micros());
    initParticles();

    if (mascotStoreBegin()) {
        mascotLoad(selectedScene);  // scene 0 image if saved
    }
    bleImageBegin();

    Serial.println("Little Universe - Pixel Dream Homepage V1.1");
}

void loop() {
    updateButtons();
    bleImageLoop();

    unsigned long now = millis();
    if (now - lastFrame < 33) return;

    float dt = lastFrame == 0 ? 0.033f : (now - lastFrame) / 1000.0f;
    lastFrame = now;
    dt = constrain(dt, 0.0f, 0.1f);
    animTime += dt;

    drawHomepage();
    displayFrame();
}
