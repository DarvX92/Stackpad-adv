#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cctype>
#include <cmath>

// ============================================================
// CONFIGURAZIONE HARDWARE & COSTANTI
// ============================================================
static constexpr int SD_SCK_PIN  = 40;
static constexpr int SD_MISO_PIN = 39;
static constexpr int SD_MOSI_PIN = 14;
static constexpr int SD_CS_PIN   = 12;

static constexpr size_t MAX_CARD_BODY   = 260;
static constexpr size_t MAX_CARD_FOOTER = 36;
static constexpr size_t MAX_NOTE_TITLE  = 64;
static constexpr size_t MAX_NOTE_BODY   = 4096;
static constexpr int    MAX_CARDS       = 64;
static constexpr int    MAX_NOTES       = 48;

static constexpr uint32_t ACCENT_HOLD_MS     = 350;
static constexpr uint32_t ENTER_SAVE_MS      = 550;
static constexpr uint32_t CONFIRM_TIMEOUT_MS = 3000;
static constexpr uint32_t DOUBLE_SHIFT_MS    = 450;
static constexpr uint32_t REPEAT_DELAY_MS    = 400;
static constexpr uint32_t REPEAT_RATE_MS     = 65;
static constexpr uint32_t OSD_DURATION_MS    = 1200;
static constexpr uint32_t BAT_POLL_MS        = 15000;
static constexpr uint32_t DIM_WARN_MS        = 10000;

static constexpr uint32_t CPU_FREQ_ACTIVE    = 160;
static constexpr uint32_t CPU_FREQ_SLEEP     = 80;

static constexpr uint8_t BRIGHTNESS_LEVELS[] = { 45, 80, 120, 170, 215, 255 };
static constexpr int     NUM_BRIGHTNESS      = sizeof(BRIGHTNESS_LEVELS) / sizeof(BRIGHTNESS_LEVELS[0]);

// Volume UI: 0 = MUTO, 1..5 livelli attivi
static constexpr uint8_t VOL_LEVELS[] = { 0, 38, 72, 112, 158, 210 };
static constexpr int     NUM_VOL      = sizeof(VOL_LEVELS) / sizeof(VOL_LEVELS[0]);

// Timeout schermo (0 = MAI)
static constexpr uint32_t TIMEOUT_MS[]    = { 30000UL, 60000UL, 120000UL, 300000UL, 600000UL, 0UL };
static constexpr const char* TIMEOUT_LBL[] = { "30s", "1m", "2m", "5m", "10m", "MAI" };
static constexpr int      NUM_TIMEOUT     = sizeof(TIMEOUT_MS) / sizeof(TIMEOUT_MS[0]);

static constexpr int OPT_COUNT = 7;

// Motore Foley procedurale
static constexpr uint32_t SFX_RATE        = 16000;
static constexpr int      SFX_MAX_SAMPLES = 2880; // 180 ms max @ 16 kHz
static constexpr int      SFX_SLOTS       = 3;
static constexpr float    PI_F            = 3.14159265f;

// USB HID codes
static constexpr uint8_t HID_8           = 0x25;
static constexpr uint8_t HID_9           = 0x26;
static constexpr uint8_t HID_0           = 0x27;
static constexpr uint8_t HID_ENTER       = 0x28;
static constexpr uint8_t HID_ESC         = 0x29;
static constexpr uint8_t HID_BACKSPACE   = 0x2A;
static constexpr uint8_t HID_TAB         = 0x2B;
static constexpr uint8_t HID_SPACE       = 0x2C;
static constexpr uint8_t HID_MINUS       = 0x2D;
static constexpr uint8_t HID_EQUAL       = 0x2E;
static constexpr uint8_t HID_SEMICOLON   = 0x33;
static constexpr uint8_t HID_GRAVE       = 0x35;
static constexpr uint8_t HID_COMMA       = 0x36;
static constexpr uint8_t HID_DOT         = 0x37;
static constexpr uint8_t HID_SLASH       = 0x38;
static constexpr uint8_t HID_RIGHT_ARROW = 0x4F;
static constexpr uint8_t HID_LEFT_ARROW  = 0x50;
static constexpr uint8_t HID_DOWN_ARROW  = 0x51;
static constexpr uint8_t HID_UP_ARROW    = 0x52;

// ============================================================
// PALETTE & STILE (7 Temi Opachi / Riposanti)
// ============================================================
static constexpr uint16_t c565(uint32_t hex) {
    return (uint16_t)(((hex & 0xF80000) >> 8) | ((hex & 0x00FC00) >> 5) | ((hex & 0x0000F8) >> 3));
}

struct Palette {
    uint16_t bg;
    uint16_t surface;
    uint16_t surfaceAlt;
    uint16_t line;
    uint16_t lineSoft;
    uint16_t text;
    uint16_t textMuted;
    uint16_t accentDefault;
    uint16_t onAccent;
    uint16_t tabs[5];
};

static const Palette PALETTES[] = {
    // 0: Asfalto Opaco
    {
        c565(0x181A1D), c565(0x23262B), c565(0x1E2125),
        c565(0x454A52), c565(0x32363D),
        c565(0xD8D4CB), c565(0x84888E),
        c565(0xDF5B2E), c565(0x181A1D),
        { c565(0xDF5B2E), c565(0xC9A23C), c565(0x64A36F), c565(0x5288B8), c565(0x84888E) }
    },
    // 1: Carta E-ink
    {
        c565(0xB9B5AC), c565(0xCBC7BE), c565(0xC1BDB4),
        c565(0x7E7A70), c565(0x9D988E),
        c565(0x232320), c565(0x5F5C55),
        c565(0xC2461F), c565(0xDFDDD6),
        { c565(0xC2461F), c565(0x9C781B), c565(0x3E7549), c565(0x33628C), c565(0x5F5C55) }
    },
    // 2: Ambra CRT
    {
        c565(0x14110E), c565(0x1F1A15), c565(0x1A1511),
        c565(0x4E3F30), c565(0x33291F),
        c565(0xE0A956), c565(0x8C6E42),
        c565(0xD97828), c565(0x14110E),
        { c565(0xD97828), c565(0xE0A956), c565(0x8EA356), c565(0x6D9499), c565(0x8C6E42) }
    },
    // 3: Verde Fosforo
    {
        c565(0x111915), c565(0x1A2620), c565(0x15201B),
        c565(0x3B5446), c565(0x26382E),
        c565(0xB8D6BC), c565(0x6D8C73),
        c565(0x5FB37D), c565(0x111915),
        { c565(0x5FB37D), c565(0xA6B856), c565(0x4FA38E), c565(0xC47A4E), c565(0x6D8C73) }
    },
    // 4: Notte Nordica
    {
        c565(0x161B22), c565(0x1F2630), c565(0x1A2029),
        c565(0x3E4C5E), c565(0x2B3542),
        c565(0xD4DCE6), c565(0x7C8B9E),
        c565(0x5A9EC4), c565(0x161B22),
        { c565(0x5A9EC4), c565(0xC4A05A), c565(0x5FA885), c565(0xC46A5A), c565(0x7C8B9E) }
    },
    // 5: Pergamena
    {
        c565(0xC8BEA8), c565(0xD6CEBC), c565(0xCFC6B2),
        c565(0x8A7F6B), c565(0xABA08B),
        c565(0x2E261E), c565(0x695D4F),
        c565(0x8F3D38), c565(0xEAE4D6),
        { c565(0x8F3D38), c565(0x9E7822), c565(0x456E4B), c565(0x385B7A), c565(0x695D4F) }
    },
    // 6: Oliva Militare
    {
        c565(0x1B1E18), c565(0x262A21), c565(0x20241C),
        c565(0x4B5242), c565(0x343A2E),
        c565(0xD5D0BE), c565(0x8A8775),
        c565(0xC4A23E), c565(0x1B1E18),
        { c565(0xC4A23E), c565(0xB86A42), c565(0x6C995F), c565(0x5C8594), c565(0x8A8775) }
    }
};

static const char* THEME_NAMES[] = {
    "ASFALTO OPACO",
    "CARTA E-INK",
    "AMBRA CRT",
    "VERDE FOSFORO",
    "NOTTE NORDICA",
    "PERGAMENA",
    "OLIVA MILITARE"
};
static constexpr int NUM_THEMES = sizeof(PALETTES) / sizeof(PALETTES[0]);

// ============================================================
// STRUTTURE DATI & STATO GLOBALE
// ============================================================
enum ScreenMode {
    SCR_STACK = 0,
    SCR_TRAY,
    SCR_CARD_EDIT,
    SCR_ARCH,
    SCR_NOTE_LIST,
    SCR_NOTE_EDIT,
    SCR_OPT
};

enum ShiftMode {
    SHIFT_OFF = 0,
    SHIFT_ONCE,
    SHIFT_CAPS
};

enum UiFont {
    F_MONO0 = 0, // Font0 (6x8 tecnico)
    F_SANS16,    // Font2 (16px pulito)
    F_FREE9,     // FreeSans9pt7b (geometrico card)
    F_FREE9B     // FreeSansBold9pt7b (titoli)
};

enum SfxId {
    SFX_CARD_NEXT = 0,
    SFX_CARD_PREV,
    SFX_LIFT,
    SFX_ARCHIVE,
    SFX_RESTORE,
    SFX_TRAY_OPEN,
    SFX_TRAY_CLOSE,
    SFX_OPEN,
    SFX_TICK,
    SFX_SWITCH,
    SFX_VOL_TICK,
    SFX_SAVE,
    SFX_DELETE
};

struct CardItem {
    uint32_t id = 0;
    uint8_t  color = 0;     // 0..4
    bool     archived = false;
    String   footer;
    String   body;
};

struct NoteItem {
    uint32_t id = 0;
    String   title;
    String   body;
};

struct Settings {
    uint8_t theme      = 0;  // 0..NUM_THEMES-1
    uint8_t brightIdx  = 3;  // 0..5 (default ~67%)
    uint8_t vertRot    = 0;  // 0 o 2
    uint8_t volIdx     = 3;  // 0 = MUTO, 1..5
    uint8_t lastVol    = 3;  // ultimo volume > 0 per toggle mute
    uint8_t timeoutIdx = 1;  // 0..5 (default 1 = 1m)
};

struct WrapLine {
    int start = 0;
    int end   = 0;
};

struct AccentEntry {
    char        base;
    uint8_t     count;
    const char* lower[5];
    const char* upper[5];
};

static const AccentEntry ACCENT_TABLE[] = {
    { 'a', 4, { "à", "á", "â", "ä", nullptr }, { "À", "Á", "Â", "Ä", nullptr } },
    { 'e', 5, { "è", "é", "ê", "ë", "€"     }, { "È", "É", "Ê", "Ë", "€"     } },
    { 'i', 4, { "ì", "í", "î", "ï", nullptr }, { "Ì", "Í", "Î", "Ï", nullptr } },
    { 'o', 5, { "ò", "ó", "ô", "ö", "°"     }, { "Ò", "Ó", "Ô", "Ö", "°"     } },
    { 'u', 4, { "ù", "ú", "û", "ü", nullptr }, { "Ù", "Ú", "Û", "Ü", nullptr } },
    { 'c', 1, { "ç", nullptr, nullptr, nullptr, nullptr }, { "Ç", nullptr, nullptr, nullptr, nullptr } },
    { 'n', 1, { "ñ", nullptr, nullptr, nullptr, nullptr }, { "Ñ", nullptr, nullptr, nullptr, nullptr } },
    { '.', 3, { "…", "·", "•", nullptr, nullptr }, { "…", "·", "•", nullptr, nullptr } },
    { '-', 2, { "–", "—", nullptr, nullptr, nullptr }, { "–", "—", nullptr, nullptr, nullptr } },
    { '=', 2, { "≠", "≈", nullptr, nullptr, nullptr }, { "≠", "≈", nullptr, nullptr, nullptr } },
};
static constexpr int ACCENT_TABLE_LEN = sizeof(ACCENT_TABLE) / sizeof(ACCENT_TABLE[0]);

// Istanza grafica e archiviazione
static M5Canvas    canvas;
static bool        canvasCreated = false;
static Preferences prefs;
static bool        sdAvailable = false;
static bool        isVertical  = true;

// Cache larghezze ASCII per font
static uint8_t asciiWidthCache[4][128];
static bool    fontCacheReady = false;

// Audio Foley procedurale (ping-pong su 3 buffer statici)
static int16_t  sfxBuf[SFX_SLOTS][SFX_MAX_SAMPLES];
static int      sfxSlot = 0;
static uint32_t sfxRng  = 0x9E3779B9u;

// Dati
static Settings              settings;
static std::vector<CardItem> cards;
static std::vector<NoteItem> notes;
static uint32_t              nextCardId = 1;
static uint32_t              nextNoteId = 1;

// Navigazione
static ScreenMode screen = SCR_STACK;
static int        stackIdx = 0;
static int        archIdx = 0;
static int        archScroll = 0;
static int        noteListIdx = 0; // 0 = + NUOVA NOTA, 1..N = notes[i-1]
static int        noteListScroll = 0;
static int        optIdx = 0;
static int        optScroll = 0;

// Conferme, animazioni, dirty rendering & HUD OSD
static bool     uiDirty          = true;
static bool     prevCursorBlink  = true;
static uint32_t cursorBlinkEpoch = 0;
static bool     archivePending   = false;
static uint32_t archivePendingAt = 0;
static bool     delPending       = false;
static uint32_t delPendingAt     = 0;
static int      delPendingTarget = -1;

static char     osdLabel[16] = "";
static int      osdVal       = 0;
static int      osdMax       = 0;
static uint32_t osdUntilMs   = 0;

static float    animSlideX   = 0.0f;
static float    animArchY    = 0.0f;
static float    trayProgress = 0.0f; // 0.0 = chiuso (STACK), 1.0 = aperto (TRAY)
static uint32_t lastFrameMs  = 0;

// Power management & timeout schermo
static uint32_t lastActivityMs  = 0;
static bool     screenDimmed    = false;
static bool     screenAsleep    = false;
static bool     waitWakeRelease = false;

// Stato batteria
static int      batLevel  = 100;
static uint32_t lastBatMs = 0;

// Stato Editor (condiviso tra CARD_EDIT e NOTE_EDIT)
static bool     isNewItem = false;
static uint32_t editingId = 0;
static int      editFocus = 0; // Card: 0=body, 1=footer | Note: 0=title, 1=body
static uint8_t  editColor = 0;
static String   editField0;    // Card: body | Note: title
static String   editField1;    // Card: footer | Note: body
static int      editCursor = 0;
static int      editScroll = 0;
static bool     navMode    = false; // Modalità navigazione cursore con Ctrl

// Selettore colore (hold Opt in CARD_EDIT)
static bool     colorPickerOpen   = false;
static int      colorPickerIdx    = 0;
static bool     colorPickerCancel = false;

// Shift / Caps
static ShiftMode shiftMode        = SHIFT_OFF;
static bool      prevShiftDown    = false;
static bool      shiftHadOtherKey = false;
static uint32_t  lastShiftTapMs   = 0;

// Popup accenti (hold lettera)
static bool     holdActive      = false;
static bool     holdPopupOpen   = false;
static char     holdKeyLower    = 0;
static bool     holdWasUpper    = false;
static int      holdInsertedPos = 0;
static int      holdEntryIdx    = -1;
static int      holdPopupIdx    = 0;
static uint32_t holdStartMs     = 0;

// Hold Enter per salvare & debounce cambio schermata
static bool     enterDown        = false;
static bool     enterSaveFired   = false;
static uint32_t enterStartMs     = 0;
static bool     waitEnterRelease = false;
static bool     waitSpaceRelease = false;

// Tracking tasti frame precedente & ripetizione
static std::vector<char>    prevChars;
static std::vector<uint8_t> prevHids;
static bool                 prevOptDown   = false;
static bool                 prevCtrlDown  = false;
static bool                 prevTabDown   = false;
static bool                 prevDelDown   = false;
static bool                 prevSpaceDown = false;
static bool                 prevEscDown   = false;

static uint32_t delRepeatAt   = 0;
static uint32_t spaceRepeatAt = 0;
static uint32_t arrowRepeatAt = 0;
static char     heldArrowKey  = 0;

static void renderCurrent();

static const Palette& pal() {
    uint8_t idx = (settings.theme < NUM_THEMES) ? settings.theme : 0;
    return PALETTES[idx];
}

static void resetCursorBlink(uint32_t now) {
    cursorBlinkEpoch = now;
    prevCursorBlink  = true;
    uiDirty          = true;
}

// ============================================================
// MOTORE AUDIO DIEGETICO (Foley procedurale carta / meccanica)
// ============================================================
struct Biquad {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;

    void setBandPass(float fc, float Q, float fs) {
        if (fc < 60.0f) fc = 60.0f;
        if (fc > fs * 0.46f) fc = fs * 0.46f;
        if (Q < 0.4f) Q = 0.4f;
        float w0 = 2.0f * PI_F * fc / fs;
        float sn = sinf(w0);
        float cs = cosf(w0);
        float alpha = sn / (2.0f * Q);
        float a0 = 1.0f + alpha;
        b0 =  alpha / a0;
        b1 =  0.0f;
        b2 = -alpha / a0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setLowPass(float fc, float Q, float fs) {
        if (fc < 60.0f) fc = 60.0f;
        if (fc > fs * 0.46f) fc = fs * 0.46f;
        if (Q < 0.4f) Q = 0.4f;
        float w0 = 2.0f * PI_F * fc / fs;
        float sn = sinf(w0);
        float cs = cosf(w0);
        float alpha = sn / (2.0f * Q);
        float a0 = 1.0f + alpha;
        float oneMinus = 1.0f - cs;
        b0 = (oneMinus * 0.5f) / a0;
        b1 = oneMinus / a0;
        b2 = (oneMinus * 0.5f) / a0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    float process(float x) {
        float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x;
        y2 = y1; y1 = y;
        return y;
    }
};

static inline float sfxNoise() {
    uint32_t x = sfxRng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    sfxRng = x;
    return (float)(int32_t)(x >> 8) / 8388608.0f;
}

static inline float sfxRandUnit() {
    sfxNoise();
    return (float)(sfxRng & 0xFFFFu) / 65535.0f;
}

static void applyVolume() {
    M5Cardputer.Speaker.setVolume(VOL_LEVELS[settings.volIdx]);
}

static void showOsd(const char* label, int val, int maxVal) {
    snprintf(osdLabel, sizeof(osdLabel), "%s", label);
    osdVal = val;
    osdMax = maxVal;
    osdUntilMs = millis() + OSD_DURATION_MS;
    uiDirty = true;
}

static void sfxFinalizeAndPlay(int16_t* buf, int len, float gain) {
    if (len < 16) return;
    int fadeIn  = std::min(48, len / 6);
    int fadeOut = std::min(112, len / 3);
    for (int i = 0; i < len; i++) {
        float v = (buf[i] / 24000.0f) * gain;
        if (i < fadeIn)  v *= (float)i / (float)fadeIn;
        if (i >= len - fadeOut) v *= (float)(len - 1 - i) / (float)fadeOut;
        v = v / (1.0f + 0.35f * fabsf(v));
        int32_t s = (int32_t)(v * 23500.0f);
        if (s > 32700)  s = 32700;
        if (s < -32700) s = -32700;
        buf[i] = (int16_t)s;
    }
    M5Cardputer.Speaker.playRaw(buf, (size_t)len, SFX_RATE, false, 1, 0, true);
}

static void playSfx(SfxId id, float pitchScale = 1.0f) {
    if (settings.volIdx == 0) return;
    sfxRng ^= (micros() ^ ((uint32_t)id * 2654435761u));
    if (sfxRng == 0) sfxRng = 0x13579BDFu;

    int16_t* buf = sfxBuf[sfxSlot];
    sfxSlot = (sfxSlot + 1) % SFX_SLOTS;

    float jitter = (0.93f + 0.14f * sfxRandUnit()) * pitchScale;
    const float fs = (float)SFX_RATE;
    int len = 0;
    float gain = 1.0f;

    switch (id) {
        case SFX_CARD_NEXT:
        case SFX_CARD_PREV: {
            bool fwd = (id == SFX_CARD_NEXT);
            len = (int)((fwd ? 0.078f : 0.084f) * fs * (0.94f + 0.12f * sfxRandUnit()));
            if (len > SFX_MAX_SAMPLES) len = SFX_MAX_SAMPLES;
            Biquad bp, edge;
            float fStart = (fwd ? 1550.0f : 2350.0f) * jitter;
            float fPeak  = (fwd ? 3550.0f : 1550.0f) * jitter;
            float fEnd   = (fwd ? 2150.0f : 1080.0f) * jitter;
            edge.setBandPass((fwd ? 2900.0f : 2100.0f) * jitter, 2.8f, fs);
            float grainPhase = sfxRandUnit() * 6.28f;
            float grainRate  = (75.0f + 45.0f * sfxRandUnit()) / fs;

            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                if ((i & 7) == 0) {
                    float fc = (t < 0.45f)
                        ? (fStart + (fPeak - fStart) * (t / 0.45f))
                        : (fPeak  + (fEnd  - fPeak)  * ((t - 0.45f) / 0.55f));
                    bp.setBandPass(fc, 1.55f, fs);
                }
                float env = (t < 0.16f) ? (t / 0.16f) : powf(1.0f - (t - 0.16f) / 0.84f, 1.45f);
                grainPhase += 2.0f * PI_F * grainRate;
                float texture = 0.80f + 0.20f * sinf(grainPhase);
                float n = sfxNoise();
                float sig = bp.process(n) * env * texture * 1.65f;

                float snapT = t - 0.72f;
                if (snapT > 0.0f && snapT < 0.12f) {
                    float sEnv = expf(-snapT * 52.0f);
                    sig += edge.process(n) * sEnv * 0.9f;
                }
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.45f;
            break;
        }

        case SFX_LIFT: {
            len = (int)(0.056f * fs);
            Biquad bp;
            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                if ((i & 7) == 0) bp.setBandPass((1800.0f + 2200.0f * t) * jitter, 2.0f, fs);
                float env = sinf(PI_F * t);
                float sig = bp.process(sfxNoise()) * env * 1.25f;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.42f;
            break;
        }

        case SFX_ARCHIVE: {
            len = (int)(0.168f * fs);
            if (len > SFX_MAX_SAMPLES) len = SFX_MAX_SAMPLES;
            Biquad bp, lp;
            lp.setLowPass(430.0f, 1.0f, fs);
            float phase = 0.0f;
            int thudStart = (int)(0.098f * fs);

            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                float n = sfxNoise();
                float sig = 0.0f;

                if (t < 0.72f) {
                    float st = t / 0.72f;
                    if ((i & 7) == 0) {
                        float fc = (st < 0.4f)
                            ? (1400.0f + 2400.0f * (st / 0.4f))
                            : (3800.0f - 2100.0f * ((st - 0.4f) / 0.6f));
                        bp.setBandPass(fc * jitter, 1.45f, fs);
                    }
                    float sEnv = (st < 0.14f) ? (st / 0.14f) : powf(1.0f - (st - 0.14f) / 0.86f, 1.3f);
                    sig += bp.process(n) * sEnv * 1.55f;
                }

                if (i >= thudStart) {
                    float tt = (float)(i - thudStart) / fs;
                    float f = (175.0f - 95.0f * std::min(1.0f, tt / 0.045f)) * jitter;
                    phase += 2.0f * PI_F * f / fs;
                    float tEnv = expf(-tt * 58.0f);
                    sig += (sinf(phase) * 0.65f + lp.process(n) * 0.8f) * tEnv * 0.85f;
                }
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.55f;
            break;
        }

        case SFX_RESTORE: {
            len = (int)(0.125f * fs);
            Biquad bp;
            float phase = 0.0f;
            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                float tt = (float)i / fs;
                float n = sfxNoise();
                float sig = 0.0f;
                if (tt < 0.025f) {
                    phase += 2.0f * PI_F * (145.0f * jitter) / fs;
                    sig += sinf(phase) * expf(-tt * 120.0f) * 0.45f;
                }
                if ((i & 7) == 0) bp.setBandPass((1250.0f + 2100.0f * t) * jitter, 1.7f, fs);
                float env = (t < 0.2f) ? (t / 0.2f) : powf(1.0f - (t - 0.2f) / 0.8f, 1.4f);
                sig += bp.process(n) * env * 1.4f;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.50f;
            break;
        }

        case SFX_TRAY_OPEN:
        case SFX_TRAY_CLOSE: {
            bool open = (id == SFX_TRAY_OPEN);
            len = (int)((open ? 0.042f : 0.032f) * fs);
            Biquad bp1, bp2;
            bp1.setBandPass((open ? 1900.0f : 1280.0f) * jitter, 3.2f, fs);
            bp2.setBandPass(3150.0f * jitter, 3.6f, fs);
            int tap2 = (int)(0.015f * fs);
            for (int i = 0; i < len; i++) {
                float tt = (float)i / fs;
                float n = sfxNoise();
                float sig = bp1.process(n) * expf(-tt * 230.0f) * 1.45f;
                if (open && i >= tap2) {
                    float t2 = (float)(i - tap2) / fs;
                    sig += bp2.process(n) * expf(-t2 * 260.0f) * 1.0f;
                }
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.82f;
            break;
        }

        case SFX_OPEN: {
            len = (int)(0.058f * fs);
            Biquad bp;
            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                if ((i & 7) == 0) bp.setBandPass((1650.0f + 1650.0f * t) * jitter, 1.8f, fs);
                float env = (t < 0.22f) ? (t / 0.22f) : powf(1.0f - (t - 0.22f) / 0.78f, 1.5f);
                float sig = bp.process(sfxNoise()) * env * 1.25f;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.45f;
            break;
        }

        case SFX_TICK:
        case SFX_VOL_TICK: {
            len = (int)(0.020f * fs);
            Biquad bp;
            float baseF = (id == SFX_VOL_TICK ? 1450.0f : 1850.0f) * jitter;
            bp.setBandPass(baseF, 3.0f, fs);
            float phase = 0.0f;
            for (int i = 0; i < len; i++) {
                float tt = (float)i / fs;
                phase += 2.0f * PI_F * (baseF * 0.55f) / fs;
                float env = expf(-tt * 280.0f);
                float sig = (bp.process(sfxNoise()) * 1.15f + sinf(phase) * 0.28f) * env;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = (id == SFX_VOL_TICK) ? 0.85f : 0.62f;
            break;
        }

        case SFX_SWITCH: {
            len = (int)(0.028f * fs);
            Biquad bp;
            bp.setBandPass(1350.0f * jitter, 2.8f, fs);
            float phase = 0.0f;
            for (int i = 0; i < len; i++) {
                float tt = (float)i / fs;
                phase += 2.0f * PI_F * (420.0f * jitter) / fs;
                float env = expf(-tt * 200.0f);
                float sig = (bp.process(sfxNoise()) * 1.25f + sinf(phase) * 0.35f) * env;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.78f;
            break;
        }

        case SFX_SAVE: {
            len = (int)(0.095f * fs);
            Biquad bp, lp;
            bp.setBandPass(960.0f * jitter, 1.8f, fs);
            lp.setLowPass(500.0f, 1.1f, fs);
            float phase = 0.0f;
            int settle = (int)(0.044f * fs);
            for (int i = 0; i < len; i++) {
                float tt = (float)i / fs;
                float n = sfxNoise();
                float f = (210.0f - 120.0f * std::min(1.0f, tt / 0.040f)) * jitter;
                phase += 2.0f * PI_F * f / fs;
                float tEnv = expf(-tt * 72.0f);
                float sig = (sinf(phase) * 0.75f + lp.process(n) * 0.65f + bp.process(n) * 0.45f) * tEnv;
                if (i >= settle) {
                    float st = (float)(i - settle) / fs;
                    sig += bp.process(n) * expf(-st * 260.0f) * 0.55f;
                }
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.95f;
            break;
        }

        case SFX_DELETE: {
            len = (int)(0.128f * fs);
            Biquad bp;
            float spikeEnv = 0.0f;
            for (int i = 0; i < len; i++) {
                float t = (float)i / (float)len;
                if ((i & 7) == 0) {
                    float fc = (t < 0.5f)
                        ? (2500.0f + 2200.0f * (t / 0.5f))
                        : (4700.0f - 2800.0f * ((t - 0.5f) / 0.5f));
                    bp.setBandPass(fc * jitter, 1.5f, fs);
                }
                if (sfxRandUnit() > 0.945f) spikeEnv = 0.55f + 0.45f * sfxRandUnit();
                else spikeEnv *= 0.965f;
                float env = (t < 0.08f) ? (t / 0.08f) : powf(1.0f - (t - 0.08f) / 0.92f, 1.15f);
                float sig = bp.process(sfxNoise()) * env * (0.55f + 0.95f * spikeEnv) * 1.45f;
                buf[i] = (int16_t)(sig * 24000.0f);
            }
            gain = 0.95f;
            break;
        }
    }

    sfxFinalizeAndPlay(buf, len, gain);
}

// ============================================================
// UTILITA POWER MANAGEMENT (Timeout, Dim, Display Sleep, CPU)
// ============================================================
static void enterSleep() {
    if (screenAsleep) return;
    M5Cardputer.Speaker.stop();
    M5Cardputer.Display.setBrightness(0);
    M5Cardputer.Display.sleep();
    setCpuFrequencyMhz(CPU_FREQ_SLEEP);
    screenAsleep = true;
    screenDimmed = false;
}

static void wakeScreen() {
    if (!screenAsleep) return;
    setCpuFrequencyMhz(CPU_FREQ_ACTIVE);
    M5Cardputer.Display.wakeup();
    screenAsleep = false;
    screenDimmed = false;
    resetCursorBlink(millis());
    renderCurrent();
    M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
}

static void updatePowerTimeout(uint32_t now) {
    uint32_t tout = TIMEOUT_MS[settings.timeoutIdx];
    if (tout == 0 || screenAsleep) {
        if (screenDimmed && tout == 0) {
            screenDimmed = false;
            M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
        }
        return;
    }

    uint32_t idle = now - lastActivityMs;
    if (idle >= tout) {
        enterSleep();
        return;
    }
    if (tout > DIM_WARN_MS && idle >= (tout - DIM_WARN_MS)) {
        if (!screenDimmed) {
            screenDimmed = true;
            uint8_t dimBr = std::max((uint8_t)12, (uint8_t)(BRIGHTNESS_LEVELS[settings.brightIdx] / 4));
            M5Cardputer.Display.setBrightness(dimBr);
        }
    } else if (screenDimmed) {
        screenDimmed = false;
        M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
    }
}

// ============================================================
// UTILITA UTF-8 & DISEGNO GLIFI (accenti, simboli e frecce)
// ============================================================
static int utf8CharLen(uint8_t b) {
    if ((b & 0x80) == 0x00) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    return 1;
}

static uint32_t decodeUtf8(const char* p, int remaining, int& outLen) {
    if (remaining <= 0) { outLen = 0; return 0; }
    uint8_t b0 = (uint8_t)p[0];
    if ((b0 & 0x80) == 0) { outLen = 1; return b0; }
    if ((b0 & 0xE0) == 0xC0 && remaining >= 2) {
        outLen = 2;
        return ((uint32_t)(b0 & 0x1F) << 6) | ((uint32_t)p[1] & 0x3F);
    }
    if ((b0 & 0xF0) == 0xE0 && remaining >= 3) {
        outLen = 3;
        return ((uint32_t)(b0 & 0x0F) << 12) | (((uint32_t)p[1] & 0x3F) << 6) | ((uint32_t)p[2] & 0x3F);
    }
    if ((b0 & 0xF8) == 0xF0 && remaining >= 4) {
        outLen = 4;
        return ((uint32_t)(b0 & 0x07) << 18) | (((uint32_t)p[1] & 0x3F) << 12) |
               (((uint32_t)p[2] & 0x3F) << 6) | ((uint32_t)p[3] & 0x3F);
    }
    outLen = 1;
    return '?';
}

static int prevUtf8Pos(const String& s, int pos) {
    if (pos <= 0) return 0;
    pos--;
    while (pos > 0 && (((uint8_t)s[pos]) & 0xC0) == 0x80) pos--;
    return pos;
}

static int nextUtf8Pos(const String& s, int pos) {
    int n = (int)s.length();
    if (pos >= n) return n;
    int len = utf8CharLen((uint8_t)s[pos]);
    return std::min(n, pos + len);
}

struct FontSpec {
    const lgfx::IFont* font;
    int lineH;
    int capY;
    int xY;
    int baseY;
    int symW;
};

static FontSpec getFontSpec(UiFont f) {
    switch (f) {
        case F_MONO0:  return { &fonts::Font0,             10, 0, 2,  7,  6 };
        case F_SANS16: return { &fonts::Font2,             17, 2, 5, 12,  8 };
        case F_FREE9:  return { &fonts::FreeSans9pt7b,     20, 2, 6, 14, 10 };
        case F_FREE9B: return { &fonts::FreeSansBold9pt7b, 20, 2, 6, 14, 10 };
    }
    return { &fonts::Font0, 10, 0, 2, 7, 6 };
}

static void applyFont(UiFont f) {
    canvas.setFont(getFontSpec(f).font);
    canvas.setTextDatum(TL_DATUM);
}

static void initFontWidthCache() {
    for (int fi = 0; fi < 4; fi++) {
        UiFont f = (UiFont)fi;
        applyFont(f);
        for (int c = 0; c < 128; c++) {
            if (c < 32 || c == 127) {
                asciiWidthCache[fi][c] = 0;
            } else {
                char buf[2] = { (char)c, 0 };
                int w = canvas.textWidth(buf);
                asciiWidthCache[fi][c] = (uint8_t)std::max(0, std::min(255, w));
            }
        }
    }
    fontCacheReady = true;
}

static bool mapLatinAccent(uint32_t cp, char& base, uint8_t& acc) {
    switch (cp) {
        case 0x00E0: base='a'; acc=1; return true; case 0x00C0: base='A'; acc=1; return true;
        case 0x00E1: base='a'; acc=2; return true; case 0x00C1: base='A'; acc=2; return true;
        case 0x00E2: base='a'; acc=3; return true; case 0x00C2: base='A'; acc=3; return true;
        case 0x00E4: base='a'; acc=4; return true; case 0x00C4: base='A'; acc=4; return true;
        case 0x00E8: base='e'; acc=1; return true; case 0x00C8: base='E'; acc=1; return true;
        case 0x00E9: base='e'; acc=2; return true; case 0x00C9: base='E'; acc=2; return true;
        case 0x00EA: base='e'; acc=3; return true; case 0x00CA: base='E'; acc=3; return true;
        case 0x00EB: base='e'; acc=4; return true; case 0x00CB: base='E'; acc=4; return true;
        case 0x00EC: base='i'; acc=1; return true; case 0x00CC: base='I'; acc=1; return true;
        case 0x00ED: base='i'; acc=2; return true; case 0x00CD: base='I'; acc=2; return true;
        case 0x00EE: base='i'; acc=3; return true; case 0x00CE: base='I'; acc=3; return true;
        case 0x00EF: base='i'; acc=4; return true; case 0x00CF: base='I'; acc=4; return true;
        case 0x00F2: base='o'; acc=1; return true; case 0x00D2: base='O'; acc=1; return true;
        case 0x00F3: base='o'; acc=2; return true; case 0x00D3: base='O'; acc=2; return true;
        case 0x00F4: base='o'; acc=3; return true; case 0x00D4: base='O'; acc=3; return true;
        case 0x00F6: base='o'; acc=4; return true; case 0x00D6: base='O'; acc=4; return true;
        case 0x00F9: base='u'; acc=1; return true; case 0x00D9: base='U'; acc=1; return true;
        case 0x00FA: base='u'; acc=2; return true; case 0x00DA: base='U'; acc=2; return true;
        case 0x00FB: base='u'; acc=3; return true; case 0x00DB: base='U'; acc=3; return true;
        case 0x00FC: base='u'; acc=4; return true; case 0x00DC: base='U'; acc=4; return true;
        case 0x00E7: base='c'; acc=6; return true; case 0x00C7: base='C'; acc=6; return true;
        case 0x00F1: base='n'; acc=5; return true; case 0x00D1: base='N'; acc=5; return true;
        default: return false;
    }
}

static inline int asciiCharWidth(char c, UiFont f) {
    uint8_t uc = (uint8_t)c;
    if (fontCacheReady && uc < 128) return asciiWidthCache[(int)f][uc];
    char buf[2] = { c, 0 };
    return canvas.textWidth(buf);
}

static int codepointWidth(uint32_t cp, UiFont f) {
    FontSpec sp = getFontSpec(f);
    if (cp == '\n' || cp == '\r') return 0;
    if (cp < 0x80) return asciiCharWidth((char)cp, f);
    char base; uint8_t acc;
    if (mapLatinAccent(cp, base, acc)) return asciiCharWidth(base, f);
    switch (cp) {
        case 0x00B0: return (f == F_MONO0) ? 5 : 6;
        case 0x00B7: return (f == F_MONO0) ? 4 : 5;
        case 0x2022: return (f == F_MONO0) ? 5 : 6;
        case 0x2013: return sp.symW;
        case 0x2014: return sp.symW + 4;
        case 0x2026: return sp.symW + 2;
        case 0x20AC: return sp.symW + 1;
        case 0x2260: return sp.symW + 1;
        case 0x2248: return sp.symW + 1;
        case 0x2190: // ←
        case 0x2191: // ↑
        case 0x2192: // →
        case 0x2193: // ↓
            return (f == F_MONO0) ? 7 : (sp.symW + 1);
        default:     return asciiCharWidth('?', f);
    }
}

static int measureUtf8(const char* s, int len, UiFont f) {
    if (!fontCacheReady) applyFont(f);
    int w = 0, i = 0;
    while (i < len) {
        int step = 0;
        uint32_t cp = decodeUtf8(s + i, len - i, step);
        if (step <= 0) break;
        w += codepointWidth(cp, f);
        i += step;
    }
    return w;
}

static int measureUtf8(const String& s, UiFont f) {
    return measureUtf8(s.c_str(), (int)s.length(), f);
}

static int drawGlyph(int x, int y, uint32_t cp, UiFont f, uint16_t fg, uint16_t bg, bool eraseIDot) {
    FontSpec sp = getFontSpec(f);
    int adv = codepointWidth(cp, f);

    if (cp < 0x80) {
        char buf[2] = { (char)cp, 0 };
        canvas.setTextColor(fg);
        canvas.drawString(buf, x, y);
        return adv;
    }

    char base = 0; uint8_t acc = 0;
    if (mapLatinAccent(cp, base, acc)) {
        char buf[2] = { base, 0 };
        canvas.setTextColor(fg);
        canvas.drawString(buf, x, y);
        bool isUpper = (base >= 'A' && base <= 'Z');
        if (base == 'i' && eraseIDot) {
            canvas.fillRect(x, y + sp.capY, adv, std::max(2, sp.xY - sp.capY + 1), bg);
        }
        int cx = x + adv / 2;
        int ay = isUpper ? (y + sp.capY - 2) : (y + sp.xY - 3);
        if (base == 'i') ay = y + sp.xY - 3;

        switch (acc) {
            case 1: canvas.drawLine(cx - 2, ay - 1, cx, ay + 1, fg); break;
            case 2: canvas.drawLine(cx + 1, ay - 1, cx - 1, ay + 1, fg); break;
            case 3:
                canvas.drawLine(cx - 2, ay + 1, cx, ay - 1, fg);
                canvas.drawLine(cx, ay - 1, cx + 2, ay + 1, fg);
                break;
            case 4:
                canvas.drawPixel(cx - 2, ay, fg);
                canvas.drawPixel(cx + 1, ay, fg);
                if (f >= F_SANS16) {
                    canvas.drawPixel(cx - 2, ay + 1, fg);
                    canvas.drawPixel(cx + 1, ay + 1, fg);
                }
                break;
            case 5:
                canvas.drawPixel(cx - 2, ay + 1, fg);
                canvas.drawPixel(cx - 1, ay, fg);
                canvas.drawPixel(cx, ay, fg);
                canvas.drawPixel(cx + 1, ay + 1, fg);
                canvas.drawPixel(cx + 2, ay, fg);
                break;
            case 6:
                canvas.drawPixel(cx, y + sp.baseY + 1, fg);
                canvas.drawPixel(cx, y + sp.baseY + 2, fg);
                canvas.drawPixel(cx - 1, y + sp.baseY + 2, fg);
                break;
        }
        return adv;
    }

    int midY = y + (sp.capY + sp.baseY) / 2;
    switch (cp) {
        case 0x00B0: canvas.drawRect(x + 1, y + sp.capY, 3, 3, fg); break;
        case 0x00B7: canvas.drawPixel(x + adv / 2, midY, fg); break;
        case 0x2022: canvas.fillRect(x + adv / 2 - 1, midY - 1, 2, 2, fg); break;
        case 0x2013:
        case 0x2014: canvas.drawFastHLine(x + 1, midY, adv - 2, fg); break;
        case 0x2026:
            canvas.drawPixel(x + 1, y + sp.baseY - 1, fg);
            canvas.drawPixel(x + adv / 2, y + sp.baseY - 1, fg);
            canvas.drawPixel(x + adv - 2, y + sp.baseY - 1, fg);
            break;
        case 0x20AC: {
            int h = std::max(6, sp.baseY - sp.capY - 1);
            int top = y + sp.capY + 1;
            int w = adv - 2;
            canvas.drawFastHLine(x + 3, top, w - 3, fg);
            canvas.drawFastHLine(x + 3, top + h, w - 3, fg);
            canvas.drawFastVLine(x + 2, top + 1, h - 1, fg);
            canvas.drawFastHLine(x + 1, top + h / 2 - 1, w - 2, fg);
            canvas.drawFastHLine(x + 1, top + h / 2 + 1, w - 2, fg);
            break;
        }
        case 0x2260:
            canvas.drawFastHLine(x + 1, midY - 2, adv - 2, fg);
            canvas.drawFastHLine(x + 1, midY + 2, adv - 2, fg);
            canvas.drawLine(x + 2, midY + 4, x + adv - 3, midY - 4, fg);
            break;
        case 0x2248:
            for (int dx = 1; dx < adv - 1; dx++) {
                int wave = ((dx / 2) % 2 == 0) ? 0 : 1;
                canvas.drawPixel(x + dx, midY - 2 + wave, fg);
                canvas.drawPixel(x + dx, midY + 1 + wave, fg);
            }
            break;
        case 0x2190: { // ←
            int head = (f == F_MONO0) ? 2 : 3;
            canvas.drawFastHLine(x + 1, midY, adv - 2, fg);
            canvas.drawLine(x + 1, midY, x + 1 + head, midY - head, fg);
            canvas.drawLine(x + 1, midY, x + 1 + head, midY + head, fg);
            break;
        }
        case 0x2192: { // →
            int head = (f == F_MONO0) ? 2 : 3;
            int tipX = x + adv - 2;
            canvas.drawFastHLine(x + 1, midY, adv - 2, fg);
            canvas.drawLine(tipX, midY, tipX - head, midY - head, fg);
            canvas.drawLine(tipX, midY, tipX - head, midY + head, fg);
            break;
        }
        case 0x2191: { // ↑
            int cx = x + adv / 2;
            int top = y + sp.capY;
            int bot = y + sp.baseY - (f == F_MONO0 ? 1 : 0);
            int head = (f == F_MONO0) ? 2 : 3;
            canvas.drawFastVLine(cx, top, bot - top + 1, fg);
            canvas.drawLine(cx, top, cx - head, top + head, fg);
            canvas.drawLine(cx, top, cx + head, top + head, fg);
            break;
        }
        case 0x2193: { // ↓
            int cx = x + adv / 2;
            int top = y + sp.capY;
            int bot = y + sp.baseY - (f == F_MONO0 ? 1 : 0);
            int head = (f == F_MONO0) ? 2 : 3;
            canvas.drawFastVLine(cx, top, bot - top + 1, fg);
            canvas.drawLine(cx, bot, cx - head, bot - head, fg);
            canvas.drawLine(cx, bot, cx + head, bot - head, fg);
            break;
        }
        default:
            canvas.setTextColor(fg);
            canvas.drawString("?", x, y);
            break;
    }
    return adv;
}

static int drawUtf8(int x, int y, const char* s, int len, UiFont f, uint16_t fg, uint16_t bg, bool eraseIDot = true) {
    applyFont(f);
    int cx = x, i = 0;
    while (i < len) {
        int step = 0;
        uint32_t cp = decodeUtf8(s + i, len - i, step);
        if (step <= 0) break;
        cx += drawGlyph(cx, y, cp, f, fg, bg, eraseIDot);
        i += step;
    }
    return cx - x;
}

static int drawUtf8(int x, int y, const String& s, UiFont f, uint16_t fg, uint16_t bg, bool eraseIDot = true) {
    return drawUtf8(x, y, s.c_str(), (int)s.length(), f, fg, bg, eraseIDot);
}

static String truncateUtf8(const String& s, int maxW, UiFont f) {
    if (measureUtf8(s, f) <= maxW) return s;
    const String ell = "…";
    int ellW = measureUtf8(ell, f);
    String out;
    int i = 0, w = 0, n = (int)s.length();
    if (!fontCacheReady) applyFont(f);
    while (i < n) {
        if (s[i] == '\n') break;
        int step = 0;
        uint32_t cp = decodeUtf8(s.c_str() + i, n - i, step);
        if (step <= 0) break;
        int cw = codepointWidth(cp, f);
        if (w + cw + ellW > maxW) break;
        out += s.substring(i, i + step);
        w += cw;
        i += step;
    }
    out += ell;
    return out;
}

static void wrapLines(const String& text, int maxW, UiFont f, std::vector<WrapLine>& out) {
    out.clear();
    if (!fontCacheReady) applyFont(f);
    const char* s = text.c_str();
    int n = (int)text.length();
    int lineStart = 0;
    int lastSpaceEnd = -1;
    int lastSpaceStart = -1;
    int w = 0, i = 0;

    while (i < n) {
        if (s[i] == '\n') {
            out.push_back({ lineStart, i });
            i++;
            lineStart = i;
            lastSpaceEnd = -1;
            lastSpaceStart = -1;
            w = 0;
            continue;
        }
        int step = 0;
        uint32_t cp = decodeUtf8(s + i, n - i, step);
        if (step <= 0) break;
        int cw = codepointWidth(cp, f);

        if (w + cw > maxW && i > lineStart) {
            if (lastSpaceStart > lineStart) {
                out.push_back({ lineStart, lastSpaceStart });
                lineStart = lastSpaceEnd;
                i = lineStart;
            } else {
                out.push_back({ lineStart, i });
                lineStart = i;
            }
            lastSpaceEnd = -1;
            lastSpaceStart = -1;
            w = 0;
            continue;
        }

        if (cp == ' ') {
            lastSpaceStart = i;
            lastSpaceEnd = i + step;
        }
        w += cw;
        i += step;
    }
    out.push_back({ lineStart, n });
}

// ============================================================
// PRIMITIVE GEOMETRICHE (Spigoli netti + taglio 45° alto-dx)
// ============================================================
static void fillChamferRect(int x, int y, int w, int h, int cut, uint16_t col) {
    if (w <= 0 || h <= 0) return;
    if (cut <= 0) { canvas.fillRect(x, y, w, h, col); return; }
    cut = std::min(cut, std::min(w, h) - 1);
    canvas.fillRect(x, y + cut, w, h - cut, col);
    canvas.fillRect(x, y, w - cut, cut, col);
    canvas.fillTriangle(x + w - 1 - cut, y, x + w - 1, y + cut, x + w - 1 - cut, y + cut, col);
}

static void drawChamferRect(int x, int y, int w, int h, int cut, uint16_t col) {
    if (w <= 0 || h <= 0) return;
    if (cut <= 0) { canvas.drawRect(x, y, w, h, col); return; }
    cut = std::min(cut, std::min(w, h) - 1);
    canvas.drawFastHLine(x, y, w - cut, col);
    canvas.drawFastVLine(x + w - 1, y + cut, h - cut, col);
    canvas.drawFastHLine(x, y + h - 1, w, col);
    canvas.drawFastVLine(x, y, h, col);
    canvas.drawLine(x + w - 1 - cut, y, x + w - 1, y + cut, col);
}

static void drawDashedHLine(int x, int y, int w, uint16_t col, int dash = 2, int gap = 3) {
    for (int dx = 0; dx < w; dx += dash + gap) {
        int seg = std::min(dash, w - dx);
        canvas.drawFastHLine(x + dx, y, seg, col);
    }
}

static void drawMuteIcon(int x, int y, uint16_t col) {
    canvas.fillRect(x, y + 2, 2, 3, col);
    canvas.drawPixel(x + 2, y + 1, col);
    canvas.drawPixel(x + 2, y + 5, col);
    canvas.drawFastVLine(x + 3, y, 7, col);
    canvas.drawPixel(x + 5, y + 2, col);
    canvas.drawPixel(x + 7, y + 2, col);
    canvas.drawPixel(x + 6, y + 3, col);
    canvas.drawPixel(x + 5, y + 4, col);
    canvas.drawPixel(x + 7, y + 4, col);
}

static void drawBattery(int x, int y, int level, uint16_t col, uint16_t bg) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", level);
    int tw = measureUtf8(buf, (int)strlen(buf), F_MONO0);
    int bx = x - 14;
    int bw = 12;
    canvas.drawRect(bx, y + 1, bw, 6, col);
    canvas.fillRect(bx + bw, y + 3, 2, 2, col);
    int fillW = (bw - 4) * std::max(0, std::min(100, level)) / 100;
    if (fillW > 0) canvas.fillRect(bx + 2, y + 3, fillW, 2, col);
    drawUtf8(bx - tw - 4, y, buf, (int)strlen(buf), F_MONO0, col, bg);
}

// ============================================================
// STORAGE: microSD (primario) + Preferences NVS (fallback)
// ============================================================
static void updateNextIds() {
    nextCardId = 1;
    for (const auto& c : cards) if (c.id >= nextCardId) nextCardId = c.id + 1;
    nextNoteId = 1;
    for (const auto& n : notes) if (n.id >= nextNoteId) nextNoteId = n.id + 1;
}

static String serializeCards() {
    String out;
    out.reserve(cards.size() * 120 + 64);
    for (const auto& c : cards) {
        out += "===CARD===\n";
        out += "id:" + String(c.id) + "\n";
        out += "color:" + String(c.color) + "\n";
        out += "arch:" + String(c.archived ? 1 : 0) + "\n";
        out += "footer:" + c.footer + "\n";
        out += "len:" + String(c.body.length()) + "\n";
        out += c.body + "\n";
    }
    return out;
}

static void parseCards(const String& data) {
    cards.clear();
    int pos = 0;
    int n = (int)data.length();
    while (pos < n) {
        int hdr = data.indexOf("===CARD===\n", pos);
        if (hdr < 0) break;
        pos = hdr + 11;
        CardItem c;
        int bodyLen = -1;
        while (pos < n) {
            int nl = data.indexOf('\n', pos);
            if (nl < 0) { pos = n; break; }
            String line = data.substring(pos, nl);
            pos = nl + 1;
            if (line.startsWith("id:"))         c.id = (uint32_t)line.substring(3).toInt();
            else if (line.startsWith("color:")) c.color = (uint8_t)std::max(0L, std::min(4L, line.substring(6).toInt()));
            else if (line.startsWith("arch:"))  c.archived = (line.substring(5).toInt() != 0);
            else if (line.startsWith("footer:")) c.footer = line.substring(7);
            else if (line.startsWith("len:"))   { bodyLen = (int)line.substring(4).toInt(); break; }
        }
        if (bodyLen >= 0 && pos + bodyLen <= n) {
            c.body = data.substring(pos, pos + bodyLen);
            pos += bodyLen;
            if (pos < n && data[pos] == '\n') pos++;
            cards.push_back(c);
        }
        if ((int)cards.size() >= MAX_CARDS) break;
    }
}

static void saveSettings() {
    prefs.putUChar("theme",   settings.theme);
    prefs.putUChar("bright",  settings.brightIdx);
    prefs.putUChar("vrot",    settings.vertRot);
    prefs.putUChar("vol",     settings.volIdx);
    prefs.putUChar("lastvol", settings.lastVol);
    prefs.putUChar("tout",    settings.timeoutIdx);
    if (sdAvailable) {
        SD.mkdir("/stack");
        File f = SD.open("/stack/settings.cfg.tmp", FILE_WRITE);
        if (f) {
            f.printf("theme=%d\nbright=%d\nvrot=%d\nvol=%d\nlastvol=%d\ntimeout=%d\n",
                     settings.theme, settings.brightIdx, settings.vertRot,
                     settings.volIdx, settings.lastVol, settings.timeoutIdx);
            f.close();
            SD.remove("/stack/settings.cfg");
            SD.rename("/stack/settings.cfg.tmp", "/stack/settings.cfg");
        }
    }
}

static void saveCards() {
    String data = serializeCards();
    if (sdAvailable) {
        SD.mkdir("/stack");
        File f = SD.open("/stack/cards.txt.tmp", FILE_WRITE);
        if (f) {
            f.print(data);
            f.close();
            SD.remove("/stack/cards.txt");
            if (SD.rename("/stack/cards.txt.tmp", "/stack/cards.txt")) {
                return;
            }
        }
        sdAvailable = false;
    }
    if (data.length() < 14000) {
        prefs.putString("cards", data);
    }
}

static void saveNote(const NoteItem& note) {
    if (sdAvailable) {
        SD.mkdir("/stack");
        SD.mkdir("/stack/notes");
        String path = "/stack/notes/" + String(note.id) + ".txt";
        String tmp  = path + ".tmp";
        File f = SD.open(tmp.c_str(), FILE_WRITE);
        if (f) {
            f.print("TITLE:" + note.title + "\n---\n" + note.body);
            f.close();
            SD.remove(path.c_str());
            if (SD.rename(tmp.c_str(), path.c_str())) {
                return;
            }
        }
        sdAvailable = false;
    }
    String key = "n_" + String(note.id);
    prefs.putString(key.c_str(), "TITLE:" + note.title + "\n---\n" + note.body);
    String ids;
    for (const auto& nt : notes) {
        if (ids.length()) ids += ",";
        ids += String(nt.id);
    }
    prefs.putString("n_ids", ids);
}

static void deleteNoteStorage(uint32_t id) {
    if (sdAvailable) {
        String path = "/stack/notes/" + String(id) + ".txt";
        SD.remove(path.c_str());
    }
    String key = "n_" + String(id);
    prefs.remove(key.c_str());
    String ids;
    for (const auto& nt : notes) {
        if (ids.length()) ids += ",";
        ids += String(nt.id);
    }
    prefs.putString("n_ids", ids);
}

static void parseNoteContent(uint32_t id, const String& raw, NoteItem& out) {
    out.id = id;
    int sep = raw.indexOf("\n---\n");
    if (raw.startsWith("TITLE:") && sep >= 0) {
        out.title = raw.substring(6, sep);
        out.body  = raw.substring(sep + 5);
    } else {
        out.title = "";
        out.body  = raw;
    }
}

static void loadAll() {
    settings.theme      = (uint8_t)std::max(0, std::min(NUM_THEMES - 1, (int)prefs.getUChar("theme", 0)));
    settings.brightIdx  = std::min((int)prefs.getUChar("bright", 3), NUM_BRIGHTNESS - 1);
    settings.vertRot    = (prefs.getUChar("vrot", 0) == 2) ? 2 : 0;
    settings.volIdx     = std::min((int)prefs.getUChar("vol", 3), NUM_VOL - 1);
    settings.lastVol    = std::max(1, std::min((int)prefs.getUChar("lastvol", 3), NUM_VOL - 1));
    settings.timeoutIdx = std::min((int)prefs.getUChar("tout", 1), NUM_TIMEOUT - 1);

    if (sdAvailable) {
        File sf = SD.open("/stack/settings.cfg", FILE_READ);
        if (sf) {
            while (sf.available()) {
                String line = sf.readStringUntil('\n');
                line.trim();
                if (line.startsWith("theme="))   settings.theme = (uint8_t)std::max(0, std::min(NUM_THEMES - 1, (int)line.substring(6).toInt()));
                if (line.startsWith("bright="))  settings.brightIdx = std::max(0, std::min(NUM_BRIGHTNESS - 1, (int)line.substring(7).toInt()));
                if (line.startsWith("vrot="))    settings.vertRot = (line.substring(5).toInt() == 2) ? 2 : 0;
                if (line.startsWith("vol="))     settings.volIdx = std::max(0, std::min(NUM_VOL - 1, (int)line.substring(4).toInt()));
                if (line.startsWith("lastvol=")) settings.lastVol = std::max(1, std::min(NUM_VOL - 1, (int)line.substring(8).toInt()));
                if (line.startsWith("timeout=")) settings.timeoutIdx = std::max(0, std::min(NUM_TIMEOUT - 1, (int)line.substring(8).toInt()));
            }
            sf.close();
        }
        File cf = SD.open("/stack/cards.txt", FILE_READ);
        if (cf) {
            String raw = cf.readString();
            cf.close();
            parseCards(raw);
        }
        notes.clear();
        File dir = SD.open("/stack/notes");
        if (dir && dir.isDirectory()) {
            while (true) {
                File entry = dir.openNextFile();
                if (!entry) break;
                String full = entry.name();
                int sl = full.lastIndexOf('/');
                String base = (sl >= 0) ? full.substring(sl + 1) : full;
                if (!entry.isDirectory() && base.endsWith(".txt")) {
                    uint32_t id = (uint32_t)base.substring(0, base.length() - 4).toInt();
                    if (id > 0) {
                        NoteItem nt;
                        parseNoteContent(id, entry.readString(), nt);
                        notes.push_back(nt);
                    }
                }
                entry.close();
                if ((int)notes.size() >= MAX_NOTES) break;
            }
            dir.close();
        }
    } else {
        String raw = prefs.getString("cards", "");
        if (raw.length()) parseCards(raw);
        notes.clear();
        String ids = prefs.getString("n_ids", "");
        int pos = 0;
        while (pos < (int)ids.length()) {
            int comma = ids.indexOf(',', pos);
            String tok = (comma < 0) ? ids.substring(pos) : ids.substring(pos, comma);
            uint32_t id = (uint32_t)tok.toInt();
            if (id > 0) {
                String k = "n_" + String(id);
                String rawN = prefs.getString(k.c_str(), "");
                NoteItem nt;
                parseNoteContent(id, rawN, nt);
                notes.push_back(nt);
            }
            if (comma < 0) break;
            pos = comma + 1;
        }
    }

    std::sort(notes.begin(), notes.end(), [](const NoteItem& a, const NoteItem& b) {
        return a.id > b.id;
    });
    updateNextIds();

    if (!prefs.getBool("init", false) && cards.empty()) {
        cards.push_back({ nextCardId++, 0, false, "GUIDA · 1/2", "Scorri ← e →\nDoppio ↑ archivia\nOK per modificare" });
        cards.push_back({ nextCardId++, 3, false, "GUIDA · 2/2", "Premi ↓ per menu\n0/9 vol · 8 muto\n=/- luminosità" });
        prefs.putBool("init", true);
        saveCards();
    } else {
        prefs.putBool("init", true);
    }
}

// ============================================================
// HELPER LISTE & ORIENTAMENTO
// ============================================================
static std::vector<int> getActiveIndices() {
    std::vector<int> res;
    res.reserve(cards.size());
    for (int i = 0; i < (int)cards.size(); i++) if (!cards[i].archived) res.push_back(i);
    return res;
}

static std::vector<int> getArchIndices() {
    std::vector<int> res;
    res.reserve(cards.size());
    for (int i = 0; i < (int)cards.size(); i++) if (cards[i].archived) res.push_back(i);
    return res;
}

static void applyOrientation(bool vertical) {
    int targetRot = vertical ? (settings.vertRot == 2 ? 3 : 1) : 0;
    uiDirty = true;
    if (canvasCreated && vertical == isVertical && M5Cardputer.Display.getRotation() == targetRot) return;
    isVertical = vertical;
    if (canvasCreated) {
        canvas.deleteSprite();
        canvasCreated = false;
    }
    M5Cardputer.Display.setRotation(targetRot);
    canvas.setColorDepth(16);
    if (canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height())) {
        canvas.setTextWrap(false);
        canvasCreated = true;
    }
}

static String& curEditBuf() {
    return (editFocus == 0) ? editField0 : editField1;
}

static size_t curEditMaxLen() {
    if (screen == SCR_CARD_EDIT) return (editFocus == 0) ? MAX_CARD_BODY : MAX_CARD_FOOTER;
    return (editFocus == 0) ? MAX_NOTE_TITLE : MAX_NOTE_BODY;
}

static void openCardEditor(bool isNew, uint32_t id = 0) {
    isNewItem = isNew;
    editingId = id;
    editFocus = 0;
    navMode = false;
    heldArrowKey = 0;
    colorPickerOpen = false;
    holdActive = false;
    holdPopupOpen = false;
    enterDown = false;
    enterSaveFired = false;
    enterStartMs = millis();
    trayProgress = 0.0f;
    if (isNew) {
        editColor  = 0;
        editField0 = "";
        editField1 = "";
        editCursor = 0;
    } else {
        for (const auto& c : cards) {
            if (c.id == id) {
                editColor  = c.color;
                editField0 = c.body;
                editField1 = c.footer;
                editCursor = (int)editField0.length();
                break;
            }
        }
    }
    editScroll = 0;
    screen = SCR_CARD_EDIT;
    applyOrientation(false);
    resetCursorBlink(millis());
}

static void saveCardEditor() {
    String trimmedBody = editField0;
    trimmedBody.trim();
    String trimmedFooter = editField1;
    trimmedFooter.trim();

    if (trimmedBody.length() > 0) {
        if (isNewItem) {
            if ((int)cards.size() < MAX_CARDS) {
                uint32_t nid = nextCardId++;
                cards.push_back({ nid, editColor, false, trimmedFooter, editField0 });
                editingId = nid;
            }
        } else {
            for (auto& c : cards) {
                if (c.id == editingId) {
                    c.color  = editColor;
                    c.footer = trimmedFooter;
                    c.body   = editField0;
                    break;
                }
            }
        }
        saveCards();
        auto act = getActiveIndices();
        for (int i = 0; i < (int)act.size(); i++) {
            if (cards[act[i]].id == editingId) { stackIdx = i; break; }
        }
    }
    navMode = false;
    heldArrowKey = 0;
    trayProgress = 0.0f;
    screen = SCR_STACK;
    applyOrientation(true);
    uiDirty = true;
}

static void openNoteEditor(bool isNew, uint32_t id = 0) {
    isNewItem = isNew;
    editingId = id;
    navMode = false;
    heldArrowKey = 0;
    holdActive = false;
    holdPopupOpen = false;
    enterDown = false;
    enterSaveFired = false;
    enterStartMs = millis();
    editScroll = 0;
    if (isNew) {
        editField0 = "";
        editField1 = "";
        editFocus  = 0;
        editCursor = 0;
    } else {
        for (const auto& nt : notes) {
            if (nt.id == id) {
                editField0 = nt.title;
                editField1 = nt.body;
                editFocus  = 1;
                editCursor = (int)editField1.length();
                break;
            }
        }
    }
    screen = SCR_NOTE_EDIT;
    applyOrientation(false);
    resetCursorBlink(millis());
}

static void saveNoteEditor() {
    String t = editField0; t.trim();
    String b = editField1;
    String bt = b; bt.trim();
    if (t.length() > 0 || bt.length() > 0) {
        if (isNewItem) {
            if ((int)notes.size() < MAX_NOTES) {
                NoteItem nt = { nextNoteId++, t, b };
                notes.insert(notes.begin(), nt);
                saveNote(nt);
            }
        } else {
            for (auto& nt : notes) {
                if (nt.id == editingId) {
                    nt.title = t;
                    nt.body  = b;
                    saveNote(nt);
                    break;
                }
            }
        }
    }
    navMode = false;
    heldArrowKey = 0;
    screen = SCR_NOTE_LIST;
    delPending = false;
    uiDirty = true;
}

static int findAccentEntry(char lowerC) {
    for (int i = 0; i < ACCENT_TABLE_LEN; i++) {
        if (ACCENT_TABLE[i].base == lowerC) return i;
    }
    return -1;
}

static const char* getAccentOpt(int entryIdx, int optIdx, bool upper) {
    const AccentEntry& e = ACCENT_TABLE[entryIdx];
    return upper ? e.upper[optIdx] : e.lower[optIdx];
}

// ============================================================
// INPUT HELPERS
// ============================================================
static bool hasChar(const std::vector<char>& v, char c) {
    return std::find(v.begin(), v.end(), c) != v.end();
}

static bool hasCharCI(const std::vector<char>& v, char lowerC) {
    for (char c : v) if (tolower((unsigned char)c) == lowerC) return true;
    return false;
}

static bool hasHid(const std::vector<uint8_t>& v, uint8_t h) {
    return std::find(v.begin(), v.end(), h) != v.end();
}

static void insertAtCursor(const String& ins) {
    String& buf = curEditBuf();
    if (buf.length() + ins.length() > curEditMaxLen()) return;
    buf = buf.substring(0, editCursor) + ins + buf.substring(editCursor);
    editCursor += (int)ins.length();
    resetCursorBlink(millis());
}

static void backspaceAtCursor() {
    String& buf = curEditBuf();
    if (editCursor <= 0) return;
    int p = prevUtf8Pos(buf, editCursor);
    buf = buf.substring(0, p) + buf.substring(editCursor);
    editCursor = p;
    resetCursorBlink(millis());
}

static void moveCursorVert(int dir) {
    if (screen != SCR_NOTE_EDIT && screen != SCR_CARD_EDIT) return;
    if (screen == SCR_NOTE_EDIT && editFocus == 0) {
        if (dir > 0) { editFocus = 1; editCursor = 0; editScroll = 0; resetCursorBlink(millis()); }
        return;
    }
    if (screen == SCR_CARD_EDIT && editFocus == 1) {
        if (dir < 0) { editFocus = 0; editCursor = (int)editField0.length(); editScroll = 0; resetCursorBlink(millis()); }
        return;
    }
    String& buf = editFocus == 0 ? editField0 : editField1;
    UiFont f = F_SANS16;
    // Larghezza reale dell'area di testo (Card: 228 - 12 = 216, Note: 224)
    int maxW = (screen == SCR_CARD_EDIT) ? 216 : 224;
    std::vector<WrapLine> lines;
    wrapLines(buf, maxW, f, lines);

    int curLine = 0;
    int curX = 0;
    for (int i = 0; i < (int)lines.size(); i++) {
        if (editCursor >= lines[i].start && editCursor <= lines[i].end) {
            curLine = i;
            if (i + 1 < (int)lines.size() && lines[i + 1].start == editCursor && editCursor == lines[i].end) {
                continue;
            }
            curX = measureUtf8(buf.c_str() + lines[i].start, editCursor - lines[i].start, f);
            break;
        }
    }
    int tgtLine = curLine + dir;
    if (tgtLine < 0) {
        if (screen == SCR_NOTE_EDIT) { editFocus = 0; editCursor = (int)editField0.length(); editScroll = 0; resetCursorBlink(millis()); }
        return;
    }
    if (tgtLine >= (int)lines.size()) {
        if (screen == SCR_CARD_EDIT) { editFocus = 1; editCursor = (int)editField1.length(); editScroll = 0; resetCursorBlink(millis()); }
        return;
    }
    const WrapLine& tl = lines[tgtLine];
    int pos = tl.start;
    int bestPos = pos;
    int bestDiff = 9999;
    int w = 0;
    if (!fontCacheReady) applyFont(f);
    while (pos <= tl.end) {
        int diff = abs(w - curX);
        if (diff <= bestDiff) { bestDiff = diff; bestPos = pos; }
        if (pos == tl.end) break;
        int step = 0;
        uint32_t cp = decodeUtf8(buf.c_str() + pos, tl.end - pos, step);
        if (step <= 0) break;
        w += codepointWidth(cp, f);
        pos += step;
    }
    if (editCursor != bestPos) {
        editCursor = bestPos;
        resetCursorBlink(millis());
    }
}

// ============================================================
// RENDERING: SCHERMATE VERTICALI (135 x 240)
// ============================================================
static void drawVerticalHeader(int curIdx, int total) {
    const Palette& p = pal();
    char cnt[28];
    if (total <= 0) snprintf(cnt, sizeof(cnt), "00 / 00");
    else snprintf(cnt, sizeof(cnt), "%02d / %02d", curIdx + 1, total);
    drawUtf8(8, 7, cnt, (int)strlen(cnt), F_MONO0, p.textMuted, p.bg);
    if (settings.volIdx == 0) {
        drawMuteIcon(68, 7, p.textMuted);
    }
    drawBattery(127, 7, batLevel, p.textMuted, p.bg);
    canvas.drawFastHLine(8, 21, 119, p.lineSoft);
}

static void drawDots(int count, int activeIdx, uint16_t activeCol) {
    const Palette& p = pal();
    if (count <= 0) return;
    int maxShow = 7;
    int start = 0;
    int shown = count;
    if (count > maxShow) {
        shown = maxShow;
        start = std::max(0, std::min(count - maxShow, activeIdx - maxShow / 2));
    }
    int totalW = 0;
    for (int i = 0; i < shown; i++) {
        int real = start + i;
        totalW += (real == activeIdx) ? 14 : 4;
        if (i < shown - 1) totalW += 5;
    }
    int x = (135 - totalW) / 2;
    int y = 224;
    for (int i = 0; i < shown; i++) {
        int real = start + i;
        if (real == activeIdx) {
            canvas.fillRect(x, y, 14, 3, activeCol);
            x += 19;
        } else {
            bool isEdge = (count > maxShow) && ((i == 0 && start > 0) || (i == shown - 1 && start + shown < count));
            if (isEdge) canvas.fillRect(x + 1, y + 1, 2, 2, p.lineSoft);
            else        canvas.fillRect(x, y, 4, 3, p.line);
            x += 9;
        }
    }
}

static void drawOsdBar(uint16_t activeCol) {
    const Palette& p = pal();
    int segW = (osdMax == 5) ? 9 : 7;
    int gap  = 2;
    int totW = osdMax * segW + (osdMax - 1) * gap;
    int sx   = 123 - totW;
    drawUtf8(12, 222, osdLabel, (int)strlen(osdLabel), F_MONO0, p.text, p.bg);
    for (int i = 0; i < osdMax; i++) {
        uint16_t c = (i < osdVal) ? activeCol : p.line;
        canvas.fillRect(sx + i * (segW + gap), 223, segW, 5, c);
    }
}

static void renderStack() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);

    auto active = getActiveIndices();
    int total = (int)active.size();
    if (total > 0) stackIdx = std::max(0, std::min(total - 1, stackIdx));
    else stackIdx = 0;

    drawVerticalHeader(stackIdx, total);

    int cardX = 9;
    int cardW = 117;
    int cardY = 31;
    int cardH = 179;
    int cut   = 8;

    bool showOsdNow = osdMax > 0 && ((int32_t)(osdUntilMs - millis()) > 0);

    if (total == 0) {
        fillChamferRect(cardX, cardY, cardW, cardH, cut, p.surface);
        drawChamferRect(cardX, cardY, cardW, cardH, cut, p.line);
        const char* msg = "VUOTO";
        int mw = measureUtf8(msg, (int)strlen(msg), F_FREE9);
        drawUtf8(cardX + (cardW - mw) / 2, cardY + 70, msg, (int)strlen(msg), F_FREE9, p.textMuted, p.surface);
        const char* hint = "↓ ↓ NUOVA CARD";
        int hw = measureUtf8(hint, (int)strlen(hint), F_MONO0);
        drawUtf8(cardX + (cardW - hw) / 2, cardY + 98, hint, (int)strlen(hint), F_MONO0, p.line, p.surface);
        if (showOsdNow) drawOsdBar(p.accentDefault);
        else            drawDots(0, 0, p.accentDefault);
        return;
    }

    int ox = (int)animSlideX;

    // Peek card precedente (sinistra)
    if (stackIdx > 0) {
        const CardItem& prevC = cards[active[stackIdx - 1]];
        int px = cardX - 5 - cardW + ox;
        int rx = px + cardW - 1;
        if (rx >= 0) {
            fillChamferRect(px, cardY + 4, cardW, cardH - 8, cut, p.surfaceAlt);
            drawChamferRect(px, cardY + 4, cardW, cardH - 8, cut, p.lineSoft);
            canvas.fillRect(px + cardW - 4, cardY + 11, 2, 16, p.tabs[prevC.color]);
        }
    }

    // Peek card successiva (destra)
    if (stackIdx + 1 < total) {
        const CardItem& nextC = cards[active[stackIdx + 1]];
        int nx = cardX + cardW + 5 + ox;
        if (nx < 135) {
            fillChamferRect(nx, cardY + 4, cardW, cardH - 8, cut, p.surfaceAlt);
            drawChamferRect(nx, cardY + 4, cardW, cardH - 8, cut, p.lineSoft);
            canvas.fillRect(nx + 2, cardY + 11, 2, 16, p.tabs[nextC.color]);
        }
    }

    // Card attiva
    const CardItem& c = cards[active[stackIdx]];
    uint16_t tabCol = p.tabs[c.color];
    int cy = cardY + (archivePending ? -10 : 0) + (int)animArchY;
    int cx = cardX + ox;

    fillChamferRect(cx, cy, cardW, cardH, cut, p.surface);
    drawChamferRect(cx, cy, cardW, cardH, cut, archivePending ? tabCol : p.line);

    // Aletta colorata + indice monospace in alto
    canvas.fillRect(cx + 8, cy + 8, 4, 15, tabCol);
    char idxBuf[16];
    snprintf(idxBuf, sizeof(idxBuf), "%02d", stackIdx + 1);
    drawUtf8(cx + 18, cy + 12, idxBuf, (int)strlen(idxBuf), F_MONO0, p.textMuted, p.surface);
    canvas.drawFastHLine(cx + 8, cy + 30, cardW - 16, p.lineSoft);

    // Area testo: auto-fit FreeSans9 -> Font2 se testo lungo
    bool hasFooter = c.footer.length() > 0;
    int bodyTop = cy + 38;
    int bodyH   = hasFooter ? (cardH - 72) : (cardH - 48);
    int textMaxW = cardW - 18;

    UiFont bf = F_FREE9;
    std::vector<WrapLine> lines;
    wrapLines(c.body, textMaxW, bf, lines);
    int maxLines = bodyH / getFontSpec(bf).lineH;
    if ((int)lines.size() > maxLines) {
        bf = F_SANS16;
        wrapLines(c.body, textMaxW, bf, lines);
        maxLines = bodyH / getFontSpec(bf).lineH;
    }

    FontSpec sp = getFontSpec(bf);
    int drawCount = std::min((int)lines.size(), std::max(1, maxLines));
    int blockH = drawCount * sp.lineH;
    int startY = bodyTop + std::max(0, (bodyH - blockH) / 2);

    for (int i = 0; i < drawCount; i++) {
        if (i == drawCount - 1 && (int)lines.size() > drawCount) {
            String seg = c.body.substring(lines[i].start, lines[i].end);
            seg = truncateUtf8(seg + "…", textMaxW, bf);
            drawUtf8(cx + 9, startY + i * sp.lineH, seg, bf, p.text, p.surface);
        } else {
            drawUtf8(cx + 9, startY + i * sp.lineH,
                     c.body.c_str() + lines[i].start,
                     lines[i].end - lines[i].start,
                     bf, p.text, p.surface);
        }
    }

    // Footer opzionale
    if (hasFooter) {
        drawDashedHLine(cx + 8, cy + cardH - 26, cardW - 16, p.lineSoft);
        String ft = truncateUtf8(c.footer, cardW - 18, F_MONO0);
        drawUtf8(cx + 9, cy + cardH - 18, ft, F_MONO0, p.textMuted, p.surface);
    }

    // Avviso archiviazione al primo tap ↑
    if (archivePending) {
        canvas.fillRect(cx + 1, cy + cardH - 22, cardW - 2, 21, tabCol);
        const char* warn = "↑ ARCHIVIA?";
        int ww = measureUtf8(warn, (int)strlen(warn), F_MONO0);
        drawUtf8(cx + (cardW - ww) / 2, cy + cardH - 15, warn, (int)strlen(warn), F_MONO0, p.onAccent, tabCol);
    }

    if (showOsdNow) drawOsdBar(tabCol);
    else            drawDots(total, stackIdx, tabCol);
}

static void drawTrayPanel(int yOff) {
    const Palette& p = pal();
    int x = 9, y = 31 + yOff, w = 117, h = 179;

    if (yOff < 24) {
        canvas.fillRect(0, 212, 135, 28, p.bg);
    }

    if (y < 240) {
        fillChamferRect(x, y, w, h, 8, p.surfaceAlt);
        drawChamferRect(x, y, w, h, 8, p.line);

        int cx = x + w / 2;
        int cy = y + h / 2;

        canvas.drawFastVLine(cx, y + 40, h - 80, p.lineSoft);
        canvas.drawFastHLine(x + 14, cy, w - 28, p.lineSoft);

        auto drawLabel = [&](int lx, int ly, const char* arrow, const char* label, uint16_t col) {
            int aw = measureUtf8(arrow, (int)strlen(arrow), F_MONO0);
            int lw = measureUtf8(label, (int)strlen(label), F_MONO0);
            drawUtf8(lx - aw / 2, ly - 10, arrow, (int)strlen(arrow), F_MONO0, col, p.surfaceAlt);
            drawUtf8(lx - lw / 2, ly + 2,  label, (int)strlen(label), F_MONO0, p.text, p.surfaceAlt);
        };

        drawLabel(cx, y + 26, "↑", "STACK", p.textMuted);
        drawLabel(cx, y + h - 22, "↓", "NUOVA", p.accentDefault);

        drawUtf8(x + 12, cy - 16, "←", (int)strlen("←"), F_MONO0, p.textMuted, p.surfaceAlt);
        drawUtf8(x + 10, cy - 4,  "ARCH", 4, F_MONO0, p.text, p.surfaceAlt);

        int rw = measureUtf8("NOTE", 4, F_MONO0);
        drawUtf8(x + w - 18, cy - 16, "→", (int)strlen("→"), F_MONO0, p.textMuted, p.surfaceAlt);
        drawUtf8(x + w - 10 - rw, cy - 4, "NOTE", 4, F_MONO0, p.text, p.surfaceAlt);

        fillChamferRect(cx - 22, cy - 13, 44, 26, 4, p.surface);
        drawChamferRect(cx - 22, cy - 13, 44, 26, 4, p.line);
        int ow = measureUtf8("OPT", 3, F_MONO0);
        drawUtf8(cx - ow / 2, cy - 4, "OPT", 3, F_MONO0, p.text, p.surface);
    }

    if (yOff < 24) {
        const char* hnt = "↓ CARD · OK OPT";
        int hw = measureUtf8(hnt, (int)strlen(hnt), F_MONO0);
        drawUtf8((135 - hw) / 2, 222 + yOff, hnt, (int)strlen(hnt), F_MONO0, p.textMuted, p.bg);
    }
}

static void renderTray() {
    int yOff = (int)((1.0f - trayProgress) * 195.0f);
    if (yOff > 0) {
        renderStack();
        drawTrayPanel(yOff);
    } else {
        const Palette& p = pal();
        canvas.fillScreen(p.bg);
        auto active = getActiveIndices();
        drawVerticalHeader(stackIdx, (int)active.size());
        drawTrayPanel(0);
    }
}

// ============================================================
// RENDERING: OVERLAY CONDIVISI (Accenti & Selettore Colore)
// ============================================================
static void drawShiftBadge(int xRight, int y, uint16_t navCol) {
    const Palette& p = pal();
    if (navMode) {
        const char* txt = "NAV";
        int w = measureUtf8(txt, 3, F_MONO0) + 8;
        int x = xRight - w;
        canvas.fillRect(x, y - 1, w, 11, navCol);
        canvas.drawRect(x, y - 1, w, 11, navCol);
        drawUtf8(x + 4, y + 1, txt, 3, F_MONO0, p.onAccent, navCol);
        return;
    }
    const char* txt = (shiftMode == SHIFT_CAPS) ? "CAPS" : (shiftMode == SHIFT_ONCE ? "A" : "a");
    int w = measureUtf8(txt, (int)strlen(txt), F_MONO0) + 8;
    int x = xRight - w;
    uint16_t bg = (shiftMode != SHIFT_OFF) ? p.accentDefault : p.surface;
    uint16_t fg = (shiftMode != SHIFT_OFF) ? p.onAccent : p.textMuted;
    canvas.fillRect(x, y - 1, w, 11, bg);
    canvas.drawRect(x, y - 1, w, 11, (shiftMode != SHIFT_OFF) ? p.accentDefault : p.line);
    drawUtf8(x + 4, y + 1, txt, (int)strlen(txt), F_MONO0, fg, bg);
}

static void drawAccentPopup(int anchorX, int anchorY, int lineH, uint16_t accentCol) {
    if (!holdPopupOpen || holdEntryIdx < 0) return;
    const Palette& p = pal();
    const AccentEntry& e = ACCENT_TABLE[holdEntryIdx];
    int cellW = 22;
    int pad   = 4;
    int pw    = e.count * cellW + pad * 2;
    int ph    = 24;
    int px    = std::max(4, std::min(240 - pw - 4, anchorX - pw / 2 + 4));
    int py    = anchorY - ph - 3;
    if (py < 18) py = anchorY + lineH + 3;

    fillChamferRect(px, py, pw, ph, 5, p.surfaceAlt);
    drawChamferRect(px, py, pw, ph, 5, p.line);

    for (int i = 0; i < e.count; i++) {
        int cx = px + pad + i * cellW;
        const char* ch = getAccentOpt(holdEntryIdx, i, holdWasUpper);
        bool sel = (i == holdPopupIdx);
        uint16_t cbg = sel ? accentCol : p.surfaceAlt;
        uint16_t cfg = sel ? p.onAccent : p.text;
        if (sel) canvas.fillRect(cx + 1, py + 3, cellW - 2, ph - 6, cbg);
        int cw = measureUtf8(ch, (int)strlen(ch), F_SANS16);
        drawUtf8(cx + (cellW - cw) / 2, py + 4, ch, (int)strlen(ch), F_SANS16, cfg, cbg);
    }
}

static void drawColorPickerOverlay() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);
    drawUtf8(10, 12, "COLORE ALETTA", 13, F_MONO0, p.textMuted, p.bg);
    canvas.drawFastHLine(10, 26, 220, p.lineSoft);

    int gap = 8;
    int bw = 37;
    int bh = 54;
    int startX = (240 - (5 * bw + 4 * gap)) / 2;
    int y = 44;

    for (int i = 0; i < 5; i++) {
        int bx = startX + i * (bw + gap);
        bool sel = (i == colorPickerIdx);
        fillChamferRect(bx, y + (sel ? -4 : 0), bw, bh + (sel ? 8 : 0), 6, p.tabs[i]);
        if (sel) {
            drawChamferRect(bx - 2, y - 6, bw + 4, bh + 12, 7, p.text);
        }
    }

    const char* hnt = "←  →   RILASCIA OPT";
    int hw = measureUtf8(hnt, (int)strlen(hnt), F_MONO0);
    drawUtf8((240 - hw) / 2, 118, hnt, (int)strlen(hnt), F_MONO0, p.textMuted, p.bg);
}

static void drawEditableArea(int x, int y, int w, int h, const String& text, UiFont f,
                             uint16_t fg, uint16_t bg, uint16_t cursorCol, bool active,
                             int& outCurX, int& outCurY) {
    FontSpec sp = getFontSpec(f);
    std::vector<WrapLine> lines;
    wrapLines(text, w, f, lines);

    int visLines = std::max(1, h / sp.lineH);
    int curLine = 0;
    int curX = 0;
    for (int i = 0; i < (int)lines.size(); i++) {
        if (editCursor >= lines[i].start && editCursor <= lines[i].end) {
            curLine = i;
            if (i + 1 < (int)lines.size() && lines[i + 1].start == editCursor && editCursor == lines[i].end) {
                continue;
            }
            curX = measureUtf8(text.c_str() + lines[i].start, editCursor - lines[i].start, f);
            break;
        }
    }

    if (active) {
        if (curLine < editScroll) editScroll = curLine;
        if (curLine >= editScroll + visLines) editScroll = curLine - visLines + 1;
    }
    int maxScroll = std::max(0, (int)lines.size() - visLines);
    editScroll = std::max(0, std::min(maxScroll, editScroll));

    for (int row = 0; row < visLines; row++) {
        int li = editScroll + row;
        if (li >= (int)lines.size()) break;
        int ly = y + row * sp.lineH;
        const WrapLine& ln = lines[li];
        drawUtf8(x, ly, text.c_str() + ln.start, ln.end - ln.start, f, fg, bg);
    }

    outCurX = x + std::min(w - 3, curX);
    outCurY = y + (curLine - editScroll) * sp.lineH;
    if (active && prevCursorBlink) {
        int cw = navMode ? 3 : 2;
        canvas.fillRect(outCurX, outCurY + 1, cw, sp.lineH - 3, cursorCol);
    }
}

// ============================================================
// RENDERING: SCHERMATE ORIZZONTALI (240 x 135)
// ============================================================
static void renderCardEditor() {
    const Palette& p = pal();
    if (colorPickerOpen) { drawColorPickerOverlay(); return; }

    canvas.fillScreen(p.bg);
    uint16_t tabCol = p.tabs[editColor];

    canvas.fillRect(8, 5, 5, 10, tabCol);
    const char* title = isNewItem ? "NUOVA CARD" : "MODIFICA CARD";
    drawUtf8(17, 6, title, (int)strlen(title), F_MONO0, p.textMuted, p.bg);
    drawShiftBadge(232, 6, tabCol);
    canvas.drawFastHLine(8, 19, 224, p.lineSoft);

    int bx = 6, by = 22, bw = 228, bh = 74;
    fillChamferRect(bx, by, bw, bh, 6, p.surface);
    drawChamferRect(bx, by, bw, bh, 6, (editFocus == 0) ? tabCol : p.line);

    int curX = 12, curY = 26;
    if (editFocus == 0) {
        drawEditableArea(bx + 6, by + 5, bw - 12, bh - 8, editField0, F_SANS16, p.text, p.surface, tabCol, true, curX, curY);
    } else {
        int dx, dy;
        drawEditableArea(bx + 6, by + 5, bw - 12, bh - 8, editField0, F_SANS16, p.textMuted, p.surface, tabCol, false, dx, dy);
    }

    int fy = 100, fh = 21;
    fillChamferRect(bx, fy, bw, fh, 4, p.surface);
    drawChamferRect(bx, fy, bw, fh, 4, (editFocus == 1) ? tabCol : p.lineSoft);
    drawUtf8(bx + 6, fy + 7, "TAG", 3, F_MONO0, p.textMuted, p.surface);
    if (editFocus == 1) {
        int fcX = bx + 30;
        drawUtf8(fcX, fy + 3, editField1, F_SANS16, p.text, p.surface);
        int off = measureUtf8(editField1.c_str(), editCursor, F_SANS16);
        curX = fcX + std::min(bw - 38, off);
        curY = fy + 3;
        if (prevCursorBlink) canvas.fillRect(curX, curY + 1, navMode ? 3 : 2, 13, tabCol);
    } else {
        String ft = editField1.length() ? editField1 : "opzionale";
        drawUtf8(bx + 30, fy + 3, truncateUtf8(ft, bw - 38, F_SANS16), F_SANS16, p.textMuted, p.surface);
    }

    if (enterDown && !enterSaveFired && (millis() - enterStartMs) > 110) {
        uint32_t el = millis() - enterStartMs;
        int progW = std::min(224, (int)((el * 224UL) / ENTER_SAVE_MS));
        drawUtf8(8, 125, "SALVATAGGIO...", 14, F_MONO0, tabCol, p.bg);
        canvas.drawFastHLine(8, 133, 224, p.lineSoft);
        canvas.drawFastHLine(8, 133, progW, tabCol);
    } else {
        const char* hnt = navMode ? "←↑↓→ MUOVI  CTRL/ENT:SCRIVI"
                                  : "CTRL:NAV  OPT:COL  HOLD ENT:SALVA";
        drawUtf8(8, 125, hnt, (int)strlen(hnt), F_MONO0, navMode ? tabCol : p.textMuted, p.bg);
    }

    drawAccentPopup(curX, curY, getFontSpec(F_SANS16).lineH, tabCol);
}

static void renderArch() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);
    auto arch = getArchIndices();
    int total = (int)arch.size();
    if (total > 0) archIdx = std::max(0, std::min(total - 1, archIdx));
    else archIdx = 0;

    char hdr[24];
    snprintf(hdr, sizeof(hdr), "ARCH  %02d", total);
    drawUtf8(8, 6, hdr, (int)strlen(hdr), F_MONO0, p.textMuted, p.bg);
    drawUtf8(118, 6, "OK:RIPR  2xDEL:ELIM", 19, F_MONO0, p.textMuted, p.bg);
    canvas.drawFastHLine(8, 19, 224, p.lineSoft);

    if (total == 0) {
        const char* msg = "ARCHIVIO VUOTO";
        int mw = measureUtf8(msg, (int)strlen(msg), F_MONO0);
        drawUtf8((240 - mw) / 2, 66, msg, (int)strlen(msg), F_MONO0, p.textMuted, p.bg);
        return;
    }

    int vis = 4;
    if (archIdx < archScroll) archScroll = archIdx;
    if (archIdx >= archScroll + vis) archScroll = archIdx - vis + 1;

    for (int r = 0; r < vis; r++) {
        int i = archScroll + r;
        if (i >= total) break;
        const CardItem& c = cards[arch[i]];
        int ry = 24 + r * 26;
        bool sel = (i == archIdx);
        uint16_t bg = sel ? p.surface : p.bg;
        fillChamferRect(8, ry, 224, 23, 4, bg);
        drawChamferRect(8, ry, 224, 23, 4, sel ? p.tabs[c.color] : p.lineSoft);
        canvas.fillRect(12, ry + 5, 3, 13, p.tabs[c.color]);

        String line = c.body;
        line.replace('\n', ' ');
        int maxW = (sel && delPending && delPendingTarget == i) ? 168 : 204;
        drawUtf8(20, ry + 4, truncateUtf8(line, maxW, F_SANS16), F_SANS16, sel ? p.text : p.textMuted, bg);

        if (sel && delPending && delPendingTarget == i) {
            drawUtf8(194, ry + 8, "DEL?", 4, F_MONO0, p.tabs[0], bg);
        }
    }
}

static void renderNoteList() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);
    int totalRows = 1 + (int)notes.size();
    noteListIdx = std::max(0, std::min(totalRows - 1, noteListIdx));

    char hdr[24];
    snprintf(hdr, sizeof(hdr), "NOTE  %02d", (int)notes.size());
    drawUtf8(8, 6, hdr, (int)strlen(hdr), F_MONO0, p.textMuted, p.bg);
    drawUtf8(116, 6, "OK:APRI  2xDEL:ELIM", 19, F_MONO0, p.textMuted, p.bg);
    canvas.drawFastHLine(8, 19, 224, p.lineSoft);

    int vis = 4;
    if (noteListIdx < noteListScroll) noteListScroll = noteListIdx;
    if (noteListIdx >= noteListScroll + vis) noteListScroll = noteListIdx - vis + 1;

    for (int r = 0; r < vis; r++) {
        int i = noteListScroll + r;
        if (i >= totalRows) break;
        int ry = 24 + r * 26;
        bool sel = (i == noteListIdx);
        uint16_t bg = sel ? p.surface : p.bg;
        fillChamferRect(8, ry, 224, 23, 4, bg);
        drawChamferRect(8, ry, 224, 23, 4, sel ? p.accentDefault : p.lineSoft);

        if (i == 0) {
            drawUtf8(16, ry + 4, "+ NUOVA NOTA", 12, F_SANS16, sel ? p.accentDefault : p.textMuted, bg);
        } else {
            const NoteItem& nt = notes[i - 1];
            String label = nt.title.length() ? nt.title : nt.body;
            label.replace('\n', ' ');
            if (!label.length()) label = "(senza titolo)";
            int maxW = (sel && delPending && delPendingTarget == i) ? 168 : 206;
            drawUtf8(16, ry + 4, truncateUtf8(label, maxW, F_SANS16), F_SANS16, sel ? p.text : p.textMuted, bg);
            if (sel && delPending && delPendingTarget == i) {
                drawUtf8(194, ry + 8, "DEL?", 4, F_MONO0, p.accentDefault, bg);
            }
        }
    }
}

static void renderNoteEditor() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);

    drawUtf8(8, 4, isNewItem ? "NUOVA NOTA" : "NOTA", isNewItem ? 10 : 4, F_MONO0, p.textMuted, p.bg);
    drawShiftBadge(232, 4, p.accentDefault);

    int tx = 8, ty = 17, tw = 224;
    if (editFocus == 0) {
        drawUtf8(tx, ty, truncateUtf8(editField0, tw - 4, F_FREE9B), F_FREE9B, p.text, p.bg);
    } else {
        String disp = editField0.length() ? editField0 : "(senza titolo)";
        drawUtf8(tx, ty, truncateUtf8(disp, tw - 4, F_FREE9B), F_FREE9B, p.textMuted, p.bg);
    }
    canvas.drawFastHLine(8, 39, 224, (editFocus == 0) ? p.accentDefault : p.line);

    int curX = tx, curY = ty;
    if (editFocus == 0) {
        int off = measureUtf8(editField0.c_str(), editCursor, F_FREE9B);
        curX = tx + std::min(tw - 4, off);
        curY = ty;
        if (prevCursorBlink) canvas.fillRect(curX, curY + 1, navMode ? 3 : 2, 16, p.accentDefault);
    }

    int bx = 8, by = 43, bw = 224, bh = 80;
    if (editFocus == 1) {
        drawEditableArea(bx, by, bw, bh, editField1, F_SANS16, p.text, p.bg, p.accentDefault, true, curX, curY);
    } else {
        int dx, dy;
        drawEditableArea(bx, by, bw, bh, editField1, F_SANS16, p.textMuted, p.bg, p.accentDefault, false, dx, dy);
    }

    if (enterDown && !enterSaveFired && (millis() - enterStartMs) > 110) {
        uint32_t el = millis() - enterStartMs;
        int progW = std::min(224, (int)((el * 224UL) / ENTER_SAVE_MS));
        drawUtf8(8, 125, "SALVATAGGIO...", 14, F_MONO0, p.accentDefault, p.bg);
        canvas.drawFastHLine(8, 133, 224, p.lineSoft);
        canvas.drawFastHLine(8, 133, progW, p.accentDefault);
    } else {
        const char* hnt = navMode ? "←↑↓→ MUOVI  CTRL/ENT:SCRIVI"
                                  : "CTRL:NAV  TAB:TIT  HOLD ENT:SALVA";
        drawUtf8(8, 125, hnt, (int)strlen(hnt), F_MONO0, navMode ? p.accentDefault : p.textMuted, p.bg);
    }

    UiFont popupRef = (editFocus == 0) ? F_FREE9B : F_SANS16;
    drawAccentPopup(curX, curY, getFontSpec(popupRef).lineH, p.accentDefault);
}

static void renderOptions() {
    const Palette& p = pal();
    canvas.fillScreen(p.bg);
    drawUtf8(8, 6, "OPZIONI", 7, F_MONO0, p.textMuted, p.bg);
    drawUtf8(168, 6, "ESC:STACK", 9, F_MONO0, p.textMuted, p.bg);
    canvas.drawFastHLine(8, 19, 224, p.lineSoft);

    int brPct = (BRIGHTNESS_LEVELS[settings.brightIdx] * 100) / 255;
    char brStr[12];  snprintf(brStr, sizeof(brStr), "%d%%", brPct);
    char volStr[12];
    if (settings.volIdx == 0) snprintf(volStr, sizeof(volStr), "MUTO");
    else                      snprintf(volStr, sizeof(volStr), "%d/%d", settings.volIdx, NUM_VOL - 1);
    char memStr[28];
    snprintf(memStr, sizeof(memStr), "%s %dC %dN", sdAvailable ? "SD" : "NVS", (int)cards.size(), (int)notes.size());

    const char* labels[OPT_COUNT] = {
        "TEMA", "VOLUME UI", "LUMINOSITA", "TIMEOUT", "ROTAZ. VERT.", "MEMORIA", "TORNA STACK"
    };
    const char* values[OPT_COUNT] = {
        THEME_NAMES[settings.theme < NUM_THEMES ? settings.theme : 0],
        volStr,
        brStr,
        TIMEOUT_LBL[settings.timeoutIdx],
        settings.vertRot == 0 ? "0°" : "180°",
        memStr,
        ">"
    };

    const int vis = 6;
    if (optIdx < optScroll) optScroll = optIdx;
    if (optIdx >= optScroll + vis) optScroll = optIdx - vis + 1;

    for (int r = 0; r < vis; r++) {
        int i = optScroll + r;
        if (i >= OPT_COUNT) break;
        int ry = 23 + r * 18;
        bool sel = (i == optIdx);
        uint16_t bg = sel ? p.surface : p.bg;
        fillChamferRect(8, ry, 218, 16, 3, bg);
        drawChamferRect(8, ry, 218, 16, 3, sel ? p.accentDefault : p.lineSoft);
        drawUtf8(15, ry + 4, labels[i], (int)strlen(labels[i]), F_MONO0, sel ? p.text : p.textMuted, bg);
        int vw = measureUtf8(values[i], (int)strlen(values[i]), F_MONO0);
        drawUtf8(219 - vw, ry + 4, values[i], (int)strlen(values[i]), F_MONO0, sel ? p.accentDefault : p.textMuted, bg);
    }

    // Barra di scorrimento minimale sulla destra
    int trackY = 23;
    int trackH = vis * 18 - 2;
    canvas.drawFastVLine(230, trackY, trackH, p.lineSoft);
    int thumbH = std::max(14, (trackH * vis) / OPT_COUNT);
    int maxScroll = OPT_COUNT - vis;
    int thumbY = trackY + ((trackH - thumbH) * optScroll) / std::max(1, maxScroll);
    canvas.fillRect(229, thumbY, 3, thumbH, p.accentDefault);
}

static void renderCurrent() {
    if (screenAsleep) return;
    switch (screen) {
        case SCR_STACK:
            renderStack();
            if (trayProgress > 0.01f) {
                drawTrayPanel((int)((1.0f - trayProgress) * 195.0f));
            }
            break;
        case SCR_TRAY:      renderTray();       break;
        case SCR_CARD_EDIT: renderCardEditor(); break;
        case SCR_ARCH:      renderArch();       break;
        case SCR_NOTE_LIST: renderNoteList();   break;
        case SCR_NOTE_EDIT: renderNoteEditor(); break;
        case SCR_OPT:       renderOptions();    break;
    }
    if (canvasCreated) canvas.pushSprite(&M5Cardputer.Display, 0, 0);
}

// ============================================================
// GESTIONE INPUT (NAVIGAZIONE, QUICK KEYS, EDITOR, FOLEY)
// ============================================================
static void handleVerticalStack(bool pressLeft, bool pressRight, bool pressUp, bool pressDown, bool pressOk,
                                bool pressVolUp, bool pressVolDown, bool pressMute, bool pressBriUp, bool pressBriDown) {
    auto active = getActiveIndices();
    int total = (int)active.size();

    if (pressVolUp) {
        archivePending = false;
        if (settings.volIdx < NUM_VOL - 1) settings.volIdx++;
        if (settings.volIdx > 0) settings.lastVol = settings.volIdx;
        applyVolume();
        saveSettings();
        char lbl[16]; snprintf(lbl, sizeof(lbl), "VOL %d/%d", settings.volIdx, NUM_VOL - 1);
        showOsd(lbl, settings.volIdx, NUM_VOL - 1);
        playSfx(SFX_VOL_TICK, 0.90f + 0.06f * settings.volIdx);
        return;
    }
    if (pressVolDown) {
        archivePending = false;
        if (settings.volIdx > 0) settings.volIdx--;
        if (settings.volIdx > 0) settings.lastVol = settings.volIdx;
        applyVolume();
        saveSettings();
        if (settings.volIdx == 0) {
            showOsd("VOL MUTO", 0, NUM_VOL - 1);
        } else {
            char lbl[16]; snprintf(lbl, sizeof(lbl), "VOL %d/%d", settings.volIdx, NUM_VOL - 1);
            showOsd(lbl, settings.volIdx, NUM_VOL - 1);
            playSfx(SFX_VOL_TICK, 0.90f + 0.06f * settings.volIdx);
        }
        return;
    }
    if (pressMute) {
        archivePending = false;
        if (settings.volIdx > 0) {
            settings.lastVol = settings.volIdx;
            settings.volIdx = 0;
            applyVolume();
            saveSettings();
            showOsd("VOL MUTO", 0, NUM_VOL - 1);
        } else {
            settings.volIdx = (settings.lastVol >= 1 && settings.lastVol < NUM_VOL) ? settings.lastVol : 3;
            applyVolume();
            saveSettings();
            char lbl[16]; snprintf(lbl, sizeof(lbl), "VOL %d/%d", settings.volIdx, NUM_VOL - 1);
            showOsd(lbl, settings.volIdx, NUM_VOL - 1);
            playSfx(SFX_VOL_TICK, 0.90f + 0.06f * settings.volIdx);
        }
        return;
    }
    if (pressBriUp) {
        archivePending = false;
        if (settings.brightIdx < NUM_BRIGHTNESS - 1) settings.brightIdx++;
        M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
        saveSettings();
        int pct = (BRIGHTNESS_LEVELS[settings.brightIdx] * 100) / 255;
        char lbl[16]; snprintf(lbl, sizeof(lbl), "LUX %d%%", pct);
        showOsd(lbl, settings.brightIdx + 1, NUM_BRIGHTNESS);
        playSfx(SFX_TICK, 0.85f + 0.06f * settings.brightIdx);
        return;
    }
    if (pressBriDown) {
        archivePending = false;
        if (settings.brightIdx > 0) settings.brightIdx--;
        M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
        saveSettings();
        int pct = (BRIGHTNESS_LEVELS[settings.brightIdx] * 100) / 255;
        char lbl[16]; snprintf(lbl, sizeof(lbl), "LUX %d%%", pct);
        showOsd(lbl, settings.brightIdx + 1, NUM_BRIGHTNESS);
        playSfx(SFX_TICK, 0.85f + 0.06f * settings.brightIdx);
        return;
    }

    if (pressLeft) {
        if (archivePending) { archivePending = false; uiDirty = true; }
        if (total > 0 && stackIdx > 0) {
            stackIdx--;
            animSlideX = -85.0f;
            uiDirty = true;
            playSfx(SFX_CARD_PREV);
        }
    } else if (pressRight) {
        if (archivePending) { archivePending = false; uiDirty = true; }
        if (total > 0 && stackIdx + 1 < total) {
            stackIdx++;
            animSlideX = 85.0f;
            uiDirty = true;
            playSfx(SFX_CARD_NEXT);
        }
    } else if (pressUp && total > 0) {
        uint32_t now = millis();
        if (archivePending && (now - archivePendingAt) <= CONFIRM_TIMEOUT_MS) {
            cards[active[stackIdx]].archived = true;
            archivePending = false;
            saveCards();
            animArchY = -28.0f;
            uiDirty = true;
            playSfx(SFX_ARCHIVE);
            auto rem = getActiveIndices();
            if (stackIdx >= (int)rem.size()) stackIdx = std::max(0, (int)rem.size() - 1);
        } else {
            archivePending = true;
            archivePendingAt = now;
            uiDirty = true;
            playSfx(SFX_LIFT);
        }
    } else if (pressDown) {
        archivePending = false;
        screen = SCR_TRAY;
        uiDirty = true;
        playSfx(SFX_TRAY_OPEN);
    } else if (pressOk && total > 0) {
        archivePending = false;
        playSfx(SFX_OPEN);
        openCardEditor(false, cards[active[stackIdx]].id);
    }
}

static void handleTray(bool pressLeft, bool pressRight, bool pressUp, bool pressDown, bool pressOk, bool pressEsc) {
    if (pressUp || pressEsc) {
        screen = SCR_STACK;
        uiDirty = true;
        playSfx(SFX_TRAY_CLOSE);
    } else if (pressDown) {
        playSfx(SFX_OPEN);
        openCardEditor(true);
    } else if (pressLeft) {
        archIdx = 0;
        archScroll = 0;
        delPending = false;
        trayProgress = 0.0f;
        screen = SCR_ARCH;
        applyOrientation(false);
        playSfx(SFX_OPEN);
    } else if (pressRight) {
        noteListIdx = 0;
        noteListScroll = 0;
        delPending = false;
        trayProgress = 0.0f;
        screen = SCR_NOTE_LIST;
        applyOrientation(false);
        playSfx(SFX_OPEN);
    } else if (pressOk) {
        optIdx = 0;
        optScroll = 0;
        trayProgress = 0.0f;
        screen = SCR_OPT;
        applyOrientation(false);
        playSfx(SFX_OPEN);
    }
}

static void handleArchive(bool pressUp, bool pressDown, bool pressOk, bool pressDel, bool pressEsc) {
    auto arch = getArchIndices();
    int total = (int)arch.size();

    if (pressEsc) {
        delPending = false;
        trayProgress = 0.0f;
        screen = SCR_STACK;
        applyOrientation(true);
        playSfx(SFX_TRAY_CLOSE);
    } else if (pressUp && total > 0) {
        delPending = false;
        archIdx = (archIdx + total - 1) % total;
        uiDirty = true;
        playSfx(SFX_TICK, 0.92f);
    } else if (pressDown && total > 0) {
        delPending = false;
        archIdx = (archIdx + 1) % total;
        uiDirty = true;
        playSfx(SFX_TICK, 0.98f);
    } else if (pressOk && total > 0) {
        delPending = false;
        cards[arch[archIdx]].archived = false;
        uint32_t restoredId = cards[arch[archIdx]].id;
        saveCards();
        uiDirty = true;
        playSfx(SFX_RESTORE);
        auto act = getActiveIndices();
        for (int i = 0; i < (int)act.size(); i++) {
            if (cards[act[i]].id == restoredId) { stackIdx = i; break; }
        }
        auto rem = getArchIndices();
        if (archIdx >= (int)rem.size()) archIdx = std::max(0, (int)rem.size() - 1);
    } else if (pressDel && total > 0) {
        uint32_t now = millis();
        if (delPending && delPendingTarget == archIdx && (now - delPendingAt) <= CONFIRM_TIMEOUT_MS) {
            cards.erase(cards.begin() + arch[archIdx]);
            saveCards();
            delPending = false;
            uiDirty = true;
            playSfx(SFX_DELETE);
            auto rem = getArchIndices();
            if (archIdx >= (int)rem.size()) archIdx = std::max(0, (int)rem.size() - 1);
        } else {
            delPending = true;
            delPendingTarget = archIdx;
            delPendingAt = now;
            uiDirty = true;
            playSfx(SFX_LIFT);
        }
    }
}

static void handleNoteList(bool pressUp, bool pressDown, bool pressOk, bool pressDel, bool pressEsc) {
    int totalRows = 1 + (int)notes.size();
    if (pressEsc) {
        delPending = false;
        trayProgress = 0.0f;
        screen = SCR_STACK;
        applyOrientation(true);
        playSfx(SFX_TRAY_CLOSE);
    } else if (pressUp) {
        delPending = false;
        noteListIdx = (noteListIdx + totalRows - 1) % totalRows;
        uiDirty = true;
        playSfx(SFX_TICK, 0.92f);
    } else if (pressDown) {
        delPending = false;
        noteListIdx = (noteListIdx + 1) % totalRows;
        uiDirty = true;
        playSfx(SFX_TICK, 0.98f);
    } else if (pressOk) {
        delPending = false;
        playSfx(SFX_OPEN);
        if (noteListIdx == 0) openNoteEditor(true);
        else openNoteEditor(false, notes[noteListIdx - 1].id);
    } else if (pressDel && noteListIdx > 0) {
        uint32_t now = millis();
        if (delPending && delPendingTarget == noteListIdx && (now - delPendingAt) <= CONFIRM_TIMEOUT_MS) {
            uint32_t did = notes[noteListIdx - 1].id;
            notes.erase(notes.begin() + (noteListIdx - 1));
            deleteNoteStorage(did);
            delPending = false;
            uiDirty = true;
            playSfx(SFX_DELETE);
            if (noteListIdx >= 1 + (int)notes.size()) noteListIdx = std::max(0, (int)notes.size());
        } else {
            delPending = true;
            delPendingTarget = noteListIdx;
            delPendingAt = now;
            uiDirty = true;
            playSfx(SFX_LIFT);
        }
    }
}

static void handleOptions(bool pressUp, bool pressDown, bool pressLeft, bool pressRight, bool pressOk, bool pressEsc) {
    if (pressEsc) {
        trayProgress = 0.0f;
        screen = SCR_STACK;
        applyOrientation(true);
        playSfx(SFX_TRAY_CLOSE);
        return;
    }
    if (pressUp)   { optIdx = (optIdx + OPT_COUNT - 1) % OPT_COUNT; uiDirty = true; playSfx(SFX_TICK, 0.92f); }
    if (pressDown) { optIdx = (optIdx + 1) % OPT_COUNT;             uiDirty = true; playSfx(SFX_TICK, 0.98f); }

    bool trigger = pressOk || pressLeft || pressRight;
    if (trigger) {
        if (optIdx == 0) {
            if (pressLeft) settings.theme = (uint8_t)((settings.theme + NUM_THEMES - 1) % NUM_THEMES);
            else           settings.theme = (uint8_t)((settings.theme + 1) % NUM_THEMES);
            saveSettings();
            uiDirty = true;
            playSfx(SFX_SWITCH);
        } else if (optIdx == 1) {
            if (pressLeft) {
                if (settings.volIdx > 0) settings.volIdx--;
            } else if (pressRight) {
                if (settings.volIdx < NUM_VOL - 1) settings.volIdx++;
            } else {
                settings.volIdx = (settings.volIdx + 1) % NUM_VOL;
            }
            if (settings.volIdx > 0) settings.lastVol = settings.volIdx;
            applyVolume();
            saveSettings();
            uiDirty = true;
            if (settings.volIdx > 0) playSfx(SFX_VOL_TICK, 0.90f + 0.06f * settings.volIdx);
        } else if (optIdx == 2) {
            if (pressLeft) settings.brightIdx = (settings.brightIdx + NUM_BRIGHTNESS - 1) % NUM_BRIGHTNESS;
            else           settings.brightIdx = (settings.brightIdx + 1) % NUM_BRIGHTNESS;
            M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
            saveSettings();
            uiDirty = true;
            playSfx(SFX_TICK, 0.85f + 0.06f * settings.brightIdx);
        } else if (optIdx == 3) {
            if (pressLeft) settings.timeoutIdx = (settings.timeoutIdx + NUM_TIMEOUT - 1) % NUM_TIMEOUT;
            else           settings.timeoutIdx = (settings.timeoutIdx + 1) % NUM_TIMEOUT;
            saveSettings();
            uiDirty = true;
            playSfx(SFX_SWITCH);
        } else if (optIdx == 4) {
            settings.vertRot = (settings.vertRot == 0) ? 2 : 0;
            saveSettings();
            uiDirty = true;
            playSfx(SFX_SWITCH);
        } else if (optIdx == 6 && pressOk) {
            trayProgress = 0.0f;
            screen = SCR_STACK;
            applyOrientation(true);
            playSfx(SFX_TRAY_CLOSE);
        }
    }
}

static void handleEditorInput(const Keyboard_Class::KeysState& ks, uint32_t now) {
    const std::vector<char>& curC = ks.word;
    const std::vector<uint8_t>& curH = ks.hid_keys;

    bool isCard   = (screen == SCR_CARD_EDIT);
    bool rawEnt   = ks.enter || hasHid(curH, HID_ENTER);
    bool rawSp    = ks.space || hasHid(curH, HID_SPACE);
    bool optDown  = ks.opt;
    bool ctrlDown = ks.ctrl;
    bool tabDown  = ks.tab || hasHid(curH, HID_TAB);
    bool delDown  = ks.del || hasHid(curH, HID_BACKSPACE);
    bool spDown   = rawSp  && !waitSpaceRelease;
    bool entDown  = rawEnt && !waitEnterRelease;
    bool escDown  = hasHid(curH, HID_ESC) || hasChar(curC, 0x1B) || (ks.fn && hasHid(curH, HID_GRAVE)) || hasChar(curC, '`');

    bool optRise  = optDown  && !prevOptDown;
    bool optFall  = !optDown && prevOptDown;
    bool ctrlRise = ctrlDown && !prevCtrlDown;
    bool tabRise  = tabDown  && !prevTabDown;
    bool delRise  = delDown  && !prevDelDown;
    bool spRise   = spDown   && !prevSpaceDown;
    bool entRise  = entDown  && !enterDown;
    bool entFall  = !entDown && enterDown;
    bool escRise  = escDown  && !prevEscDown;

    auto syncPrev = [&]() {
        prevChars     = curC;
        prevHids      = curH;
        prevOptDown   = optDown;
        prevCtrlDown  = ctrlDown;
        prevTabDown   = tabDown;
        prevDelDown   = delDown;
        prevSpaceDown = spDown;
        prevEscDown   = escDown;
    };

    auto edgeHid = [&](uint8_t h) {
        return hasHid(curH, h) && !hasHid(prevHids, h);
    };
    auto edgeChr = [&](char c) {
        return hasChar(curC, c) && !hasChar(prevChars, c);
    };

    // Frecce USB HID standard (nel caso M5Cardputer mappi Fn+frecce direttamente a 0x4F..0x52)
    bool hidUp    = hasHid(curH, HID_UP_ARROW);
    bool hidDown  = hasHid(curH, HID_DOWN_ARROW);
    bool hidLeft  = hasHid(curH, HID_LEFT_ARROW);
    bool hidRight = hasHid(curH, HID_RIGHT_ARROW);
    bool hidAnyArrow = hidUp || hidDown || hidLeft || hidRight;

    bool arrowUpNow    = hidUp    || hasHid(curH, HID_SEMICOLON) || hasChar(curC, ';') || hasChar(curC, ':');
    bool arrowDownNow  = hidDown  || hasHid(curH, HID_DOT)       || hasChar(curC, '.') || hasChar(curC, '>');
    bool arrowLeftNow  = hidLeft  || hasHid(curH, HID_COMMA)     || hasChar(curC, ',') || hasChar(curC, '<');
    bool arrowRightNow = hidRight || hasHid(curH, HID_SLASH)     || hasChar(curC, '/') || hasChar(curC, '?');

    bool arrowUpRise    = edgeHid(HID_UP_ARROW)    || edgeHid(HID_SEMICOLON) || edgeChr(';') || edgeChr(':');
    bool arrowDownRise  = edgeHid(HID_DOWN_ARROW)  || edgeHid(HID_DOT)       || edgeChr('.') || edgeChr('>');
    bool arrowLeftRise  = edgeHid(HID_LEFT_ARROW)  || edgeHid(HID_COMMA)     || edgeChr(',') || edgeChr('<');
    bool arrowRightRise = edgeHid(HID_RIGHT_ARROW) || edgeHid(HID_SLASH)     || edgeChr('/') || edgeChr('?');

    // Toggle modalità NAV con un tocco su Ctrl (funziona con un solo dito senza Fn)
    if (ctrlRise && !colorPickerOpen && !holdPopupOpen) {
        navMode = !navMode;
        holdActive = false;
        heldArrowKey = 0;
        resetCursorBlink(now);
        playSfx(SFX_SWITCH);
    }

    if (ks.shift && !prevShiftDown) {
        shiftHadOtherKey = false;
    } else if (!ks.shift && prevShiftDown) {
        if (!shiftHadOtherKey && !colorPickerOpen && !holdPopupOpen && !navMode) {
            if (shiftMode == SHIFT_OFF) {
                shiftMode = SHIFT_ONCE;
                lastShiftTapMs = now;
            } else if (shiftMode == SHIFT_ONCE && (now - lastShiftTapMs) <= DOUBLE_SHIFT_MS) {
                shiftMode = SHIFT_CAPS;
            } else {
                shiftMode = SHIFT_OFF;
            }
            uiDirty = true;
        }
    }
    if (ks.shift && (curC.size() > 0 || tabRise || delRise || spRise || entRise)) {
        shiftHadOtherKey = true;
    }
    prevShiftDown = ks.shift;

    if (isCard && optRise && !holdPopupOpen) {
        colorPickerOpen = true;
        colorPickerIdx  = editColor;
        colorPickerCancel = false;
        holdActive = false;
        uiDirty = true;
        playSfx(SFX_TRAY_OPEN);
    }
    if (colorPickerOpen) {
        if (escRise) {
            colorPickerCancel = true;
            colorPickerOpen = false;
            uiDirty = true;
            playSfx(SFX_TRAY_CLOSE);
        } else {
            bool mvL = arrowLeftRise || arrowUpRise;
            bool mvR = arrowRightRise || arrowDownRise || tabRise;
            if (mvL) { colorPickerIdx = (colorPickerIdx + 4) % 5; uiDirty = true; playSfx(SFX_TICK, 0.86f + colorPickerIdx * 0.08f); }
            if (mvR) { colorPickerIdx = (colorPickerIdx + 1) % 5; uiDirty = true; playSfx(SFX_TICK, 0.86f + colorPickerIdx * 0.08f); }
        }
        if (optFall) {
            if (!colorPickerCancel) {
                editColor = (uint8_t)colorPickerIdx;
                playSfx(SFX_SWITCH);
            }
            colorPickerOpen = false;
            uiDirty = true;
        }
        syncPrev();
        return;
    }

    if (holdActive) {
        if (!hasCharCI(curC, holdKeyLower)) {
            if (holdPopupOpen && holdEntryIdx >= 0) {
                const char* rep = getAccentOpt(holdEntryIdx, holdPopupIdx, holdWasUpper);
                String& buf = curEditBuf();
                if (holdInsertedPos >= 0 && holdInsertedPos < (int)buf.length() && rep) {
                    String repS(rep);
                    if (buf.length() - 1 + repS.length() <= curEditMaxLen()) {
                        buf = buf.substring(0, holdInsertedPos) + repS + buf.substring(holdInsertedPos + 1);
                        editCursor = holdInsertedPos + (int)repS.length();
                    }
                }
                resetCursorBlink(now);
                playSfx(SFX_TICK, 0.82f);
            }
            holdActive = false;
            holdPopupOpen = false;
            holdEntryIdx = -1;
        } else {
            if (!holdPopupOpen && (now - holdStartMs) >= ACCENT_HOLD_MS) {
                holdPopupOpen = true;
                holdPopupIdx = 0;
                uiDirty = true;
                playSfx(SFX_TICK, 1.15f);
            }
            if (holdPopupOpen) {
                if (escRise || spRise) {
                    holdPopupOpen = false;
                    holdActive = false;
                    holdEntryIdx = -1;
                    uiDirty = true;
                } else if (delRise) {
                    backspaceAtCursor();
                    holdPopupOpen = false;
                    holdActive = false;
                    holdEntryIdx = -1;
                    uiDirty = true;
                } else {
                    const AccentEntry& e = ACCENT_TABLE[holdEntryIdx];
                    bool mvL = false, mvR = tabRise;
                    if (holdKeyLower != ';' && arrowUpRise)    mvL = true;
                    if (holdKeyLower != ',' && arrowLeftRise)  mvL = true;
                    if (holdKeyLower != '.' && arrowDownRise)  mvR = true;
                    if (holdKeyLower != '/' && arrowRightRise) mvR = true;
                    if (mvL) { holdPopupIdx = (holdPopupIdx + e.count - 1) % e.count; uiDirty = true; playSfx(SFX_TICK, 0.94f + holdPopupIdx * 0.05f); }
                    if (mvR) { holdPopupIdx = (holdPopupIdx + 1) % e.count;           uiDirty = true; playSfx(SFX_TICK, 0.94f + holdPopupIdx * 0.05f); }
                }
                syncPrev();
                return;
            }
        }
    }

    if (escRise) {
        navMode = false;
        heldArrowKey = 0;
        if (isCard) {
            trayProgress = 0.0f;
            screen = SCR_STACK;
            applyOrientation(true);
            playSfx(SFX_TRAY_CLOSE);
        } else {
            saveNoteEditor();
            playSfx(SFX_SAVE);
        }
        syncPrev();
        return;
    }

    if (entRise) {
        enterDown = true;
        enterSaveFired = false;
        enterStartMs = now;
    }
    if (enterDown && !enterSaveFired && (now - enterStartMs) >= ENTER_SAVE_MS) {
        enterSaveFired = true;
        enterDown = false;
        waitEnterRelease = true;
        if (isCard) saveCardEditor();
        else        saveNoteEditor();
        playSfx(SFX_SAVE);
        syncPrev();
        return;
    }
    if (entFall) {
        if (!enterSaveFired) {
            if (navMode) {
                navMode = false;
                heldArrowKey = 0;
                resetCursorBlink(now);
                playSfx(SFX_SWITCH);
            } else if (isCard) {
                if (editFocus == 0) insertAtCursor("\n");
                else { editFocus = 0; editCursor = (int)editField0.length(); editScroll = 0; resetCursorBlink(now); }
            } else {
                if (editFocus == 0) { editFocus = 1; editCursor = 0; editScroll = 0; resetCursorBlink(now); }
                else insertAtCursor("\n");
            }
        }
        enterDown = false;
        enterSaveFired = false;
        uiDirty = true;
    }

    if (tabRise) {
        editFocus = editFocus ? 0 : 1;
        editCursor = (int)curEditBuf().length();
        editScroll = 0;
        resetCursorBlink(now);
    }

    if (delRise) {
        backspaceAtCursor();
        delRepeatAt = now + REPEAT_DELAY_MS;
    } else if (delDown && now >= delRepeatAt) {
        backspaceAtCursor();
        delRepeatAt = now + REPEAT_RATE_MS;
    }

    if (!navMode && !ks.fn && !hidAnyArrow) {
        if (spRise) {
            insertAtCursor(" ");
            spaceRepeatAt = now + REPEAT_DELAY_MS;
        } else if (spDown && now >= spaceRepeatAt) {
            insertAtCursor(" ");
            spaceRepeatAt = now + REPEAT_RATE_MS;
        }
    }

    // Spostamento cursore: modalità NAV (Ctrl), Fn + frecce oppure frecce USB HID dirette
    if (navMode || ks.fn || hidAnyArrow) {
        char navKey = 0;
        if (arrowUpRise)    navKey = 'U';
        if (arrowDownRise)  navKey = 'D';
        if (arrowLeftRise)  navKey = 'L';
        if (arrowRightRise) navKey = 'R';

        auto runNav = [&](char k) {
            String& buf = curEditBuf();
            int oldCur = editCursor;
            if (k == 'L') editCursor = prevUtf8Pos(buf, editCursor);
            if (k == 'R') editCursor = nextUtf8Pos(buf, editCursor);
            if (k == 'U') moveCursorVert(-1);
            if (k == 'D') moveCursorVert(1);
            if (editCursor != oldCur) resetCursorBlink(now);
        };

        if (navKey) {
            runNav(navKey);
            heldArrowKey = navKey;
            arrowRepeatAt = now + REPEAT_DELAY_MS;
        } else if (heldArrowKey) {
            bool still =
                (heldArrowKey == 'U' && arrowUpNow) ||
                (heldArrowKey == 'D' && arrowDownNow) ||
                (heldArrowKey == 'L' && arrowLeftNow) ||
                (heldArrowKey == 'R' && arrowRightNow);
            if (!still) heldArrowKey = 0;
            else if (now >= arrowRepeatAt) {
                runNav(heldArrowKey);
                arrowRepeatAt = now + REPEAT_RATE_MS;
            }
        }
        syncPrev();
        return;
    } else {
        heldArrowKey = 0;
    }

    for (char c : curC) {
        if (c == '`' || c == 0x1B || c == '\n' || c == '\r' || c == '\t' || c == ' ') continue;
        if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) continue;
        if (hasChar(prevChars, c)) continue;

        char outC = c;
        if (outC >= 'a' && outC <= 'z' && !ks.shift && shiftMode != SHIFT_OFF) {
            outC = (char)toupper((unsigned char)outC);
            if (shiftMode == SHIFT_ONCE) shiftMode = SHIFT_OFF;
        }

        int posBefore = editCursor;
        String one(outC);
        insertAtCursor(one);

        char low = (char)tolower((unsigned char)outC);
        int ei = findAccentEntry(low);
        if (ei >= 0 && editCursor > posBefore) {
            holdActive      = true;
            holdPopupOpen   = false;
            holdKeyLower    = low;
            holdWasUpper    = (outC >= 'A' && outC <= 'Z');
            holdInsertedPos = posBefore;
            holdEntryIdx    = ei;
            holdPopupIdx    = 0;
            holdStartMs     = now;
        }
    }

    syncPrev();
}

static void updateInput() {
    uint32_t now = millis();
    auto ks = M5Cardputer.Keyboard.keysState();
    const std::vector<char>& curC = ks.word;
    const std::vector<uint8_t>& curH = ks.hid_keys;

    bool rawEnter = ks.enter || hasHid(curH, HID_ENTER);
    bool rawSpace = ks.space || hasHid(curH, HID_SPACE);
    bool anyKey = !curC.empty() || !curH.empty() || rawEnter || rawSpace ||
                  ks.del || ks.tab || ks.opt || ks.fn || ks.shift || ks.ctrl || ks.alt ||
                  M5Cardputer.BtnA.isPressed();

    // Se lo schermo è spento: qualsiasi tasto (o G0) lo risveglia e viene assorbito
    if (screenAsleep) {
        if (anyKey) {
            lastActivityMs = now;
            waitWakeRelease = true;
            prevChars = curC; prevHids = curH;
            prevOptDown = ks.opt;
            prevCtrlDown = ks.ctrl;
            prevTabDown = ks.tab || hasHid(curH, HID_TAB);
            prevDelDown = ks.del || hasHid(curH, HID_BACKSPACE);
            prevSpaceDown = rawSpace;
            enterDown = rawEnter;
            prevEscDown = hasHid(curH, HID_ESC) || hasChar(curC, 0x1B) || hasChar(curC, '`') || (ks.fn && hasHid(curH, HID_GRAVE));
            prevShiftDown = ks.shift;
            wakeScreen();
        }
        return;
    }

    if (waitWakeRelease) {
        lastActivityMs = now;
        if (!anyKey) waitWakeRelease = false;
        prevChars = curC; prevHids = curH;
        prevOptDown = ks.opt;
        prevCtrlDown = ks.ctrl;
        prevTabDown = ks.tab || hasHid(curH, HID_TAB);
        prevDelDown = ks.del || hasHid(curH, HID_BACKSPACE);
        prevSpaceDown = false;
        enterDown = false;
        prevEscDown = hasHid(curH, HID_ESC) || hasChar(curC, 0x1B) || hasChar(curC, '`') || (ks.fn && hasHid(curH, HID_GRAVE));
        prevShiftDown = ks.shift;
        return;
    }

    if (anyKey) {
        lastActivityMs = now;
        if (screenDimmed) {
            screenDimmed = false;
            M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
        }
    }

    if (!rawEnter) waitEnterRelease = false;
    if (!rawSpace) waitSpaceRelease = false;

    if (archivePending && (now - archivePendingAt) > CONFIRM_TIMEOUT_MS) { archivePending = false; uiDirty = true; }
    if (delPending && (now - delPendingAt) > CONFIRM_TIMEOUT_MS)         { delPending = false;     uiDirty = true; }
    if (osdMax > 0 && (int32_t)(now - osdUntilMs) >= 0)                  { osdMax = 0; osdUntilMs = 0; uiDirty = true; }

    if (screen == SCR_CARD_EDIT || screen == SCR_NOTE_EDIT) {
        handleEditorInput(ks, now);
        return;
    }

    ScreenMode prevScreen = screen;

    auto keyEdge = [&](char c, char alt, uint8_t hid) {
        bool cur = hasChar(curC, c) || (alt && hasChar(curC, alt)) || hasHid(curH, hid);
        bool prv = hasChar(prevChars, c) || (alt && hasChar(prevChars, alt)) || hasHid(prevHids, hid);
        return cur && !prv;
    };

    bool rawSemi  = keyEdge(';', 0, HID_SEMICOLON);
    bool rawDot   = keyEdge('.', 0, HID_DOT);
    bool rawComma = keyEdge(',', 0, HID_COMMA);
    bool rawSlash = keyEdge('/', 0, HID_SLASH);

    // Su schermate verticali invertiamo i tasti se rotazione 180°
    bool vLeft  = (settings.vertRot == 2) ? rawDot   : rawSemi;
    bool vRight = (settings.vertRot == 2) ? rawSemi  : rawDot;
    bool vUp    = (settings.vertRot == 2) ? rawComma : rawSlash;
    bool vDown  = (settings.vertRot == 2) ? rawSlash : rawComma;

    bool effEnter = rawEnter && !waitEnterRelease;
    bool effSpace = rawSpace && !waitSpaceRelease;
    bool okRise   = (effEnter && !enterDown) || (effSpace && !prevSpaceDown);
    bool delRise  = (ks.del || hasHid(curH, HID_BACKSPACE)) && !prevDelDown;
    bool escRise  = (hasHid(curH, HID_ESC) || hasChar(curC, 0x1B) || hasChar(curC, '`') || (ks.fn && hasHid(curH, HID_GRAVE))) && !prevEscDown;

    if (screen == SCR_STACK) {
        bool volUp   = keyEdge('0', ')', HID_0);
        bool volDown = keyEdge('9', '(', HID_9);
        bool muteTog = keyEdge('8', '*', HID_8);
        bool briUp   = keyEdge('=', '+', HID_EQUAL);
        bool briDown = keyEdge('-', '_', HID_MINUS);

        handleVerticalStack(vLeft, vRight, vUp, vDown, okRise,
                            volUp, volDown, muteTog, briUp, briDown);
    } else if (screen == SCR_TRAY) {
        handleTray(vLeft, vRight, vUp, vDown, okRise, escRise);
    } else if (screen == SCR_ARCH) {
        handleArchive(rawSemi, rawDot, okRise, delRise, escRise);
    } else if (screen == SCR_NOTE_LIST) {
        handleNoteList(rawSemi, rawDot, okRise, delRise, escRise);
    } else if (screen == SCR_OPT) {
        handleOptions(rawSemi, rawDot, rawComma, rawSlash, okRise, escRise);
    }

    if (screen != prevScreen) {
        uiDirty = true;
        if (rawEnter) { waitEnterRelease = true; effEnter = false; }
        if (rawSpace) { waitSpaceRelease = true; effSpace = false; }
    }

    prevChars     = curC;
    prevHids      = curH;
    prevOptDown   = ks.opt;
    prevCtrlDown  = ks.ctrl;
    prevTabDown   = ks.tab || hasHid(curH, HID_TAB);
    prevDelDown   = ks.del || hasHid(curH, HID_BACKSPACE);
    prevSpaceDown = effSpace;
    enterDown     = effEnter;
    prevEscDown   = hasHid(curH, HID_ESC) || hasChar(curC, 0x1B) || hasChar(curC, '`') || (ks.fn && hasHid(curH, HID_GRAVE));
    prevShiftDown = ks.shift;
}

// ============================================================
// SETUP & LOOP
// ============================================================
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    prefs.begin("stackpad", false);

    SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    sdAvailable = SD.begin(SD_CS_PIN, SPI, 4000000);

    loadAll();
    applyVolume();

    M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[settings.brightIdx]);
    isVertical = false;
    applyOrientation(true);
    initFontWidthCache();

    // Frequenza operativa bilanciata (APB resta a 80 MHz)
    setCpuFrequencyMhz(CPU_FREQ_ACTIVE);

    batLevel = M5Cardputer.Power.getBatteryLevel();
    lastBatMs = millis();
    lastFrameMs = millis();
    lastActivityMs = millis();
    cursorBlinkEpoch = millis();
    uiDirty = true;
}

void loop() {
    M5Cardputer.update();

    uint32_t now = millis();
    float dt = (now - lastFrameMs) / 1000.0f;
    lastFrameMs = now;
    if (dt > 0.1f) dt = 0.1f;

    updateInput();
    updatePowerTimeout(now);

    if (screenAsleep) {
        delay(60);
        return;
    }

    // Aggiorna batteria ogni 15s e ridisegna solo se la % è cambiata su schermata verticale
    if (now - lastBatMs >= BAT_POLL_MS) {
        lastBatMs = now;
        int nb = M5Cardputer.Power.getBatteryLevel();
        if (nb != batLevel) {
            batLevel = nb;
            if (screen == SCR_STACK || screen == SCR_TRAY) uiDirty = true;
        }
    }

    // Animazioni card / vassoio (solo quando attive)
    bool animating = false;
    if (fabsf(animSlideX) > 0.5f) {
        animSlideX *= powf(0.0005f, dt);
        animating = true;
    } else if (animSlideX != 0.0f) {
        animSlideX = 0.0f;
        animating = true;
    }

    if (fabsf(animArchY) > 0.5f) {
        animArchY *= powf(0.0005f, dt);
        animating = true;
    } else if (animArchY != 0.0f) {
        animArchY = 0.0f;
        animating = true;
    }

    if (screen == SCR_STACK || screen == SCR_TRAY) {
        float target = (screen == SCR_TRAY) ? 1.0f : 0.0f;
        if (fabsf(target - trayProgress) >= 0.01f) {
            float k = 1.0f - powf(0.000005f, dt);
            trayProgress += (target - trayProgress) * k;
            animating = true;
        } else if (trayProgress != target) {
            trayProgress = target;
            animating = true;
        }
    } else {
        trayProgress = 0.0f;
    }

    if (animating) uiDirty = true;

    // Negli editor ridisegna solo al cambio fase del cursore o durante la barra di salvataggio
    bool holdProgressActive = false;
    if (screen == SCR_CARD_EDIT || screen == SCR_NOTE_EDIT) {
        bool blinkNow = (((now - cursorBlinkEpoch) / 480) % 2) == 0;
        if (blinkNow != prevCursorBlink) {
            prevCursorBlink = blinkNow;
            uiDirty = true;
        }
        if (enterDown && !enterSaveFired && (now - enterStartMs) > 110) {
            holdProgressActive = true;
            uiDirty = true;
        }
    }

    if (uiDirty) {
        uiDirty = false;
        renderCurrent();
    }

    if (animating || holdProgressActive || holdActive || heldArrowKey != 0) delay(12);
    else                                                                     delay(20);
}
