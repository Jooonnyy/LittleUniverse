#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <math.h>

// Little Universe - Pixel Dream
// Homepage V1.0
// ESP32-S3 + ST7789 240x240 + prism projection
//
// Controls:
//   KEY_PLUS  (GPIO4) short press: next scene
//   KEY_MINUS (GPIO0) short press: previous scene
//   KEY_PLUS long press (>0.8s): toggle prism mirror mode
//
// All artwork is drawn programmatically in pixel style.
// No image assets are used.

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

void drawBackground() {
    // Pure black reads as transparent through the prism,
    // so keep the base black and let stars carry the depth.
    canvas.fillScreen(0x0000);

    for (int i = 0; i < STAR_COUNT; i++) {
        Star &s = stars[i];
        float twinkle = 0.35f + 0.65f *
            (0.5f + 0.5f * sinf(animTime * 1.6f + s.phase));
        uint16_t color = dimColor(190, 220, 255, twinkle * 0.8f);
        if (s.size == 2) {
            drawSparkle(s.x, s.y, 1, color);
        } else {
            canvas.drawPixel(s.x, s.y, color);
        }
    }
}

// ==============================
// AI spirit (programmatic pixel robot)
// ==============================

void drawSpirit(int cx, int cy) {
    // Breathing bob
    int bob = (int)roundf(sinf(animTime * 1.8f) * 2.0f);
    cy += bob;

    int r, g, b;
    sceneColor(selectedScene, r, g, b);
    uint16_t theme = rgb(r, g, b);
    uint16_t themeDim = dimColor(r, g, b, 0.45f);

    // Orbiting particles (behind spirit drawn first in loop order:
    // here we draw the back half, spirit, then front half via two calls
    // is overkill for the homepage; a single ring reads fine.)
    for (int i = 0; i < ORBIT_COUNT; i++) {
        OrbitParticle &p = orbit[i];
        float a = p.angle + animTime * p.speed;
        int x = cx + (int)(cosf(a) * p.radius);
        int y = cy + (int)(sinf(a) * p.radius * 0.42f);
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

    // Antenna with glowing star tip
    px(cx - 1, cy - 44, 2, 10, themeDim);
    float pulse = 0.8f + 0.2f * sinf(animTime * 2.5f);
    drawSparkle(cx, cy - 48, 3, dimColor(255, 225, 130, pulse));
    canvas.drawPixel(cx, cy - 48, COL_WHITE());

    // Ears
    px(cx - 34, cy - 14, 6, 16, themeDim);
    px(cx + 28, cy - 14, 6, 16, themeDim);
    px(cx - 33, cy - 10, 4, 8, theme);
    px(cx + 29, cy - 10, 4, 8, theme);

    // Head: pixel-rounded rectangle (cut corners)
    uint16_t headFill = COL_PANEL();
    px(cx - 24, cy - 34, 48, 52, headFill);
    px(cx - 28, cy - 30, 56, 44, headFill);
    // Head outline in theme colour
    canvas.drawFastHLine(cx - 24, cy - 34, 48, theme);
    canvas.drawFastHLine(cx - 24, cy + 17, 48, theme);
    canvas.drawFastVLine(cx - 28, cy - 30, 44, theme);
    canvas.drawFastVLine(cx + 27, cy - 30, 44, theme);
    canvas.drawPixel(cx - 27, cy - 33, theme);
    canvas.drawPixel(cx + 26, cy - 33, theme);
    canvas.drawPixel(cx - 27, cy + 16, theme);
    canvas.drawPixel(cx + 26, cy + 16, theme);

    // Face screen
    px(cx - 20, cy - 26, 40, 36, rgb(5, 8, 14));

    // Eyes: blink every ~3.4 s
    float blinkCycle = fmodf(animTime, 3.4f);
    bool blinking = blinkCycle > 3.26f;
    uint16_t eyeColor = COL_MINT();
    if (blinking) {
        px(cx - 14, cy - 12, 8, 2, eyeColor);
        px(cx + 6,  cy - 12, 8, 2, eyeColor);
    } else {
        px(cx - 14, cy - 16, 8, 10, eyeColor);
        px(cx + 6,  cy - 16, 8, 10, eyeColor);
        // Eye highlights
        px(cx - 12, cy - 15, 3, 3, COL_WHITE());
        px(cx + 8,  cy - 15, 3, 3, COL_WHITE());
    }

    // Cheeks
    uint16_t cheek = dimColor(255, 145, 184, 0.75f);
    px(cx - 18, cy - 2, 6, 3, cheek);
    px(cx + 12, cy - 2, 6, 3, cheek);

    // Mouth: small pixel smile, gently animated
    int mouthOpen = (sinf(animTime * 2.2f) > 0.55f) ? 1 : 0;
    uint16_t mouth = COL_GOLD();
    if (mouthOpen) {
        px(cx - 4, cy + 1, 8, 4, mouth);
        px(cx - 2, cy + 2, 4, 2, rgb(120, 60, 40));
    } else {
        canvas.drawPixel(cx - 5, cy + 1, mouth);
        px(cx - 4, cy + 2, 8, 2, mouth);
        canvas.drawPixel(cx + 4, cy + 1, mouth);
    }

    // Body
    px(cx - 14, cy + 20, 28, 16, headFill);
    canvas.drawFastHLine(cx - 14, cy + 20, 28, themeDim);
    canvas.drawFastVLine(cx - 14, cy + 20, 16, themeDim);
    canvas.drawFastVLine(cx + 13, cy + 20, 16, themeDim);
    // Chest core: theme-coloured heart-ish pixel gem
    px(cx - 4, cy + 24, 8, 6, theme);
    px(cx - 2, cy + 30, 4, 3, theme);
    canvas.drawPixel(cx - 2, cy + 25, COL_WHITE());

    // Arms: gentle wave
    int wave = (int)roundf(sinf(animTime * 2.2f) * 3.0f);
    px(cx - 22, cy + 22 - wave, 8, 4, themeDim);
    px(cx + 14, cy + 22 + wave, 8, 4, themeDim);
    px(cx - 24, cy + 20 - wave, 4, 4, theme);
    px(cx + 20, cy + 20 + wave, 4, 4, theme);

    // Soft shadow / glow base
    canvas.drawFastHLine(cx - 26, cy + 44, 52, dimColor(r, g, b, 0.25f));
    canvas.drawFastHLine(cx - 18, cy + 46, 36, dimColor(r, g, b, 0.15f));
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
        case 0:  // AI spirit: robot face
            px(x + 2, y + 3, 12, 10, c);
            px(x + 4, y + 5, 8, 6, rgb(5, 8, 14));
            px(x + 5, y + 7, 2, 2, w);
            px(x + 9, y + 7, 2, 2, w);
            px(x + 7, y + 0, 2, 3, c);
            canvas.drawPixel(x + 7, y - 1, gold);
            canvas.drawPixel(x + 8, y - 1, gold);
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

    // Central spirit; its accent colour follows the selected scene
    drawSpirit(120, 92);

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

struct Button {
    uint8_t pin;
    bool prev;
    unsigned long pressedAt;
    bool longFired;
};

Button btnPlus  = {KEY_PLUS,  HIGH, 0, false};
Button btnMinus = {KEY_MINUS, HIGH, 0, false};

void selectScene(int delta) {
    selectedScene = (selectedScene + delta + SCENE_COUNT) % SCENE_COUNT;
    Serial.print("Scene: ");
    Serial.println(sceneNames[selectedScene]);
}

// Returns: 0 nothing, 1 short press (on release), 2 long press (while held)
int updateButton(Button &btn, unsigned long now) {
    bool level = digitalRead(btn.pin);
    int event = 0;

    if (btn.prev == HIGH && level == LOW) {
        btn.pressedAt = now;
        btn.longFired = false;
    } else if (level == LOW && !btn.longFired &&
               now - btn.pressedAt > 800) {
        btn.longFired = true;
        event = 2;
    } else if (btn.prev == LOW && level == HIGH) {
        if (!btn.longFired && now - btn.pressedAt > 30) {
            event = 1;
        }
    }

    btn.prev = level;
    return event;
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

    Serial.println("Little Universe - Pixel Dream Homepage V1.0");
}

void loop() {
    updateButtons();

    unsigned long now = millis();
    if (now - lastFrame < 33) return;

    float dt = lastFrame == 0 ? 0.033f : (now - lastFrame) / 1000.0f;
    lastFrame = now;
    dt = constrain(dt, 0.0f, 0.1f);
    animTime += dt;

    drawHomepage();
    displayFrame();
}
