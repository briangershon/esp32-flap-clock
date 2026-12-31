#include "flap_display.h"

#include <math.h>

namespace {
constexpr int supersample = 3;
constexpr unsigned long flipDuration = 160;
constexpr unsigned long flapStagger = 45;
constexpr unsigned long showFlipDuration = 90;
constexpr unsigned long showStagger = 25;
constexpr unsigned long showPause = 500;
constexpr int showSlowSteps = 3;  // The last flips of a show run at normal speed.
constexpr int largeTop = 8;
constexpr int smallTop = 162;
constexpr int largeX[] = {5, 78, 172, 245};
constexpr int separatorX = 160;

uint16_t gray565(int level) {
    return ((level >> 3) << 11) | ((level >> 2) << 5) | (level >> 3);
}

uint16_t shade(uint16_t color, int amount) {  // amount is 0 (black) to 256 (unchanged).
    const int r = ((color >> 11) * amount) >> 8;
    const int g = (((color >> 5) & 0x3f) * amount) >> 8;
    const int b = ((color & 0x1f) * amount) >> 8;
    return (r << 11) | (g << 5) | b;
}

bool outsideCorner(int x, int y, int width, int height, int radius) {
    const int dx = max(max(radius - x, x - (width - 1 - radius)), 0);
    const int dy = max(max(radius - y, y - (height - 1 - radius)), 0);
    return dx * dx + dy * dy > radius * radius;
}
}

bool FlapDisplay::renderDeck(Deck& deck, const lgfx::IFont& font, float scaleX, float scaleY,
                             float capHeight) {
    const size_t area = deck.width * deck.height;
    const size_t count = strlen(deck.glyphs);
    deck.pixels = static_cast<uint16_t*>(ps_malloc(count * area * sizeof(uint16_t)));
    M5Canvas mask;
    mask.setPsram(true);
    mask.setColorDepth(lgfx::grayscale_8bit);
    if (!deck.pixels || !mask.createSprite(deck.width * supersample, deck.height * supersample)) {
        return false;
    }
    mask.setFont(&font);
    mask.setTextSize(scaleX * supersample, scaleY * supersample);
    mask.setTextColor(TFT_WHITE);
    mask.setTextDatum(textdatum_t::baseline_center);

    const auto* coverage = static_cast<const uint8_t*>(mask.getBuffer());
    const int stride = mask.width();
    const int baseline = lroundf((deck.height + capHeight * scaleY) * supersample / 2);
    const int half = deck.height / 2;
    const int radius = deck.width / 11;
    uint16_t* out = deck.pixels;
    for (size_t index = 0; index < count; ++index) {
        const char text[2] = {deck.glyphs[index], '\0'};
        mask.fillScreen(TFT_BLACK);
        if (text[0] != ' ') {
            mask.drawString(text, mask.width() / 2, baseline);
        }
        for (int y = 0; y < deck.height; ++y) {
            // Each half is lit from above, with a dark gap at the hinge.
            const int card = y < half ? 50 - 14 * y / half : 44 - 16 * (y - half) / half;
            const bool hinge = y == half - 1 || y == half;
            for (int x = 0; x < deck.width; ++x) {
                if (hinge || outsideCorner(x, y, deck.width, deck.height, radius)) {
                    *out++ = 0;
                    continue;
                }
                int sum = 0;
                for (int row = 0; row < supersample; ++row) {
                    const uint8_t* source = coverage + (y * supersample + row) * stride + x * supersample;
                    for (int column = 0; column < supersample; ++column) {
                        sum += source[column];
                    }
                }
                const int alpha = sum / (supersample * supersample);
                *out++ = gray565(card + (240 - card) * alpha / 255);
            }
        }
    }
    return true;
}

bool FlapDisplay::begin() {
    scratch_ = static_cast<uint16_t*>(malloc(large_.width * large_.height * sizeof(uint16_t)));
    if (!scratch_ || !renderDeck(large_, fonts::DejaVu72, 1.5f, 1.85f, 52) ||
        !renderDeck(small_, fonts::FreeSansBold18pt7b, 0.72f, 1.1f, 25)) {
        return false;
    }

    // The hour drum also carries a blank, and the minute-tens drum stops at five.
    static constexpr const char* reels[] = {" 1", "0123456789", "012345", "0123456789"};
    for (size_t index = 0; index < largeCount; ++index) {
        flaps_[index] = {&large_, reels[index], reels[index], largeX[index], largeTop,
                         ' ', ' ', ' ', false, 0, false, 0};
    }
    static constexpr const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    int x = 29;
    for (size_t index = 0; index < smallCount; ++index) {
        const char* showReel = index < 6 ? letters : index == 6 ? " 123" : "0123456789";
        flaps_[largeCount + index] = {&small_, nullptr, showReel, x, smallTop,
                                      ' ', ' ', ' ', false, 0, false, 0};
        x += small_.width + ((index == 2 || index == 5) ? 14 : 2);
    }

    M5.Display.fillRect(0, top, M5.Display.width(), bottom - top, TFT_BLACK);
    for (const auto& flap : flaps_) {
        drawFlap(flap, 0);
    }
    drawSeparator("");
    return true;
}

const uint16_t* FlapDisplay::glyphPixels(const Deck& deck, char glyph) {
    const char* found = strchr(deck.glyphs, glyph);
    const size_t index = found && glyph ? found - deck.glyphs : 0;
    return deck.pixels + index * deck.width * deck.height;
}

char FlapDisplay::nextOnReel(const Flap& flap) {
    if (!flap.reel || !strchr(flap.reel, flap.target)) {
        return flap.target;
    }
    const char* position = strchr(flap.reel, flap.current);
    return position && position[1] ? position[1] : flap.reel[0];
}

char FlapDisplay::nextInShow(const Flap& flap) {
    const char* target = strchr(flap.showReel, flap.target);
    if (!target) {
        return flap.target;
    }
    // Count back from the target so that the last flip lands on it.
    const int length = strlen(flap.showReel);
    const int index = (target - flap.showReel - (flap.stepsLeft - 1)) % length;
    return flap.showReel[index < 0 ? index + length : index];
}

void FlapDisplay::startNextTurn(Flap& flap, unsigned long now) {
    flap.startsAt = now;
    flap.moving = true;
    if (flap.clearing) {
        if (flap.current != ' ') {
            flap.next = ' ';
            return;
        }
        flap.clearing = false;
        if (static_cast<long>(spinStartsAt_ - now) > 0) {
            flap.startsAt = spinStartsAt_;
        }
    }
    if (flap.stepsLeft > 0) {
        flap.next = nextInShow(flap);
    } else if (flap.current != flap.target) {
        flap.next = nextOnReel(flap);
    } else {
        flap.moving = false;
    }
}

void FlapDisplay::drawFlap(const Flap& flap, float progress) {
    const int width = flap.deck->width;
    const int height = flap.deck->height;
    const int half = height / 2;
    const size_t rowBytes = width * sizeof(uint16_t);
    const uint16_t* before = glyphPixels(*flap.deck, flap.current);
    const uint16_t* after = glyphPixels(*flap.deck, flap.next);

    // Behind the moving leaf: the new top half and the old bottom half.
    memcpy(scratch_, after, half * rowBytes);
    memcpy(scratch_ + half * width, before + half * width, (height - half) * rowBytes);

    const float extent = cosf(progress * float(M_PI));
    const bool falling = extent >= 0;
    const int leaf = lroundf(fabsf(extent) * half);
    const int light = falling ? 110 + lroundf(146 * extent) : 256 - lroundf(90 * (1 + extent));
    const uint16_t* source = falling ? before : after;
    for (int distance = 0; distance < leaf; ++distance) {
        const int offset = distance * half / leaf;  // Distance from the hinge on the full-size leaf.
        const int sourceRow = falling ? half - 1 - offset : half + offset;
        const int targetRow = falling ? half - 1 - distance : half + distance;
        const uint16_t* from = source + sourceRow * width;
        uint16_t* to = scratch_ + targetRow * width;
        for (int x = 0; x < width; ++x) {
            to[x] = shade(from[x], light);
        }
    }
    M5.Display.setSwapBytes(true);
    M5.Display.pushImage(flap.x, flap.y, width, height, scratch_);
}

void FlapDisplay::drawSeparator(const char* period) {
    if (period_ && strcmp(period_, period) == 0) {
        return;
    }
    period_ = period;
    auto& display = M5.Display;
    const int middle = largeTop + large_.height / 2;
    display.fillCircle(separatorX, middle - 22, 4, TFT_LIGHTGREY);
    display.fillCircle(separatorX, middle + 22, 4, TFT_LIGHTGREY);
    display.fillRect(separatorX - 11, largeTop + large_.height - 18, 22, 18, TFT_BLACK);
    display.setFont(&fonts::Font2);
    display.setTextSize(1);
    display.setTextColor(TFT_LIGHTGREY);
    display.setTextDatum(textdatum_t::middle_center);
    display.drawString(period, separatorX, largeTop + large_.height - 9);
}

void FlapDisplay::show(const ClockFace& face) {
    const unsigned long now = millis();
    unsigned long delayBeforeStart = 0;
    // Start from the right, where a clock's fastest wheel is.
    for (size_t step = 0; step < largeCount + smallCount; ++step) {
        const bool isLarge = step < largeCount;
        const size_t position = isLarge ? largeCount - 1 - step : step - largeCount;
        auto& flap = flaps_[isLarge ? position : step];
        flap.target = isLarge ? face.time[position] : face.date[position];
        if (!flap.moving && flap.current != flap.target) {
            flap.next = nextOnReel(flap);
            flap.startsAt = now + delayBeforeStart;
            flap.moving = true;
            delayBeforeStart += flapStagger;
        }
    }
    drawSeparator(face.pm ? "PM" : "AM");
}

void FlapDisplay::playShow(const ClockFace& face) {
    constexpr size_t count = largeCount + smallCount;
    const unsigned long now = millis();
    spinStartsAt_ = now + count * showStagger + flipDuration + showPause;
    for (size_t index = 0; index < count; ++index) {
        auto& flap = flaps_[index];
        const bool isLarge = index < largeCount;
        const size_t position = isLarge ? index : index - largeCount;
        flap.target = isLarge ? face.time[position] : face.date[position];
        flap.stepsLeft = isLarge ? 14 + 3 * position : 16 + 2 * position;
        flap.clearing = true;
        if (!flap.moving) {  // A moving flap lands before it clears.
            startNextTurn(flap, now + index * showStagger);
        }
    }
    drawSeparator(face.pm ? "PM" : "AM");
}

bool FlapDisplay::showing() const {
    for (const auto& flap : flaps_) {
        if (flap.clearing || flap.stepsLeft > 0) {
            return true;
        }
    }
    return false;
}

int FlapDisplay::update() {
    int landed = 0;
    for (auto& flap : flaps_) {
        const unsigned long now = millis();
        if (!flap.moving || static_cast<long>(now - flap.startsAt) < 0) {
            continue;
        }
        const unsigned long elapsed = now - flap.startsAt;
        const bool fast = !flap.clearing && flap.stepsLeft > showSlowSteps;
        const unsigned long duration = fast ? showFlipDuration : flipDuration;
        if (elapsed < duration) {
            const float t = float(elapsed) / duration;
            drawFlap(flap, 0.5f * t * (1 + t));  // Speeds up as the leaf falls.
            continue;
        }
        flap.current = flap.next;
        drawFlap(flap, 0);
        landed += flap.deck == &large_ || flap.clearing || flap.stepsLeft > 0;
        if (!flap.clearing && flap.stepsLeft > 0) {
            --flap.stepsLeft;
        }
        startNextTurn(flap, now);
    }
    return landed;
}
