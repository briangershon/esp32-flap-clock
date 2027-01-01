#include "flap_display.h"

#include <math.h>

namespace {
constexpr int supersample = 3;
constexpr unsigned long flipDuration = 160;
constexpr unsigned long flapStagger = 45;
constexpr unsigned long showFlipDuration = 140;
// While a flap spins, the next leaf drops before the last one lands. By then the last one must be
// past level, so that each half shows only one leaf.
constexpr unsigned long showReleaseInterval = 90;
constexpr unsigned long showStagger = 25;
constexpr unsigned long showPause = 500;
constexpr int showSlowSteps = 3;  // The last flips of a show run at normal speed.
constexpr unsigned long settleDuration = 70;
constexpr float rebound = 0.09f;  // Part of a full turn of the leaf.
constexpr float perspective = 0.06f;  // Leaf length over viewing distance. Widens it into the well.
constexpr int largeTop = 6;  // Positions are those of the cells.
constexpr int smallTop = 161;
constexpr int largeX[] = {4, 77, 171, 244};
constexpr int separatorX = 160;

// Ordered dithering hides the steps between RGB565's few dark grays.
constexpr uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

uint16_t dither565(int red, int green, int blue, int x, int y) {
    const int threshold = bayer[y & 3][x & 3];
    const int r = constrain(red + threshold / 2, 0, 255) >> 3;
    const int g = constrain(green + threshold / 4, 0, 255) >> 2;
    const int b = constrain(blue + threshold / 2, 0, 255) >> 3;
    return (r << 11) | (g << 5) | b;
}

uint16_t gray565(int level, int x, int y) {
    return dither565(level, level, level, x, y);
}

// Scales by amount, from 0 (black) to 256 (unchanged). Rounding is dithered too: always rounding
// down would tint shadows green, the channel with the finest steps.
uint16_t shade(uint16_t color, int amount, int x, int y) {
    const int rounding = 16 * bayer[y & 3][x & 3] + 8;
    const int r = ((color >> 11) * amount + rounding) >> 8;
    const int g = (((color >> 5) & 0x3f) * amount + rounding) >> 8;
    const int b = ((color & 0x1f) * amount + rounding) >> 8;
    return (r << 11) | (g << 5) | b;
}

uint16_t blend(uint16_t under, uint16_t over, int alpha) {  // alpha is 0 (under) to 255 (over).
    const auto mix = [alpha](int from, int to) { return (from * (255 - alpha) + to * alpha + 127) / 255; };
    return (mix(under >> 11, over >> 11) << 11) |
           (mix((under >> 5) & 0x3f, (over >> 5) & 0x3f) << 5) | mix(under & 0x1f, over & 0x1f);
}

int grain(uint32_t x, uint32_t y, uint32_t seed) {  // Repeatable noise from -2 to 2.
    uint32_t hash = x * 374761393u + y * 668265263u + seed * 2246822519u;
    hash = (hash ^ (hash >> 13)) * 1274126177u;
    return int((hash ^ (hash >> 16)) % 5) - 2;
}

uint16_t faceplate(int x, int y) {
    int level = 40 - 18 * y / FlapDisplay::bottom + grain(x, y, 99) / 2;
    if (y == FlapDisplay::top) {
        level += 26;
    } else if (y >= FlapDisplay::bottom - 2) {
        level /= 2;
    }
    return gray565(level, x, y);
}

int cardCoverage(int x, int y, int width, int height, int radius) {  // 0 to 255.
    constexpr int samples = 4;
    int inside = 0;
    for (int row = 0; row < samples; ++row) {
        for (int column = 0; column < samples; ++column) {
            const float px = x + (column + 0.5f) / samples;
            const float py = y + (row + 0.5f) / samples;
            const float dx = max(max(radius - px, px - (width - radius)), 0.0f);
            const float dy = max(max(radius - py, py - (height - radius)), 0.0f);
            inside += px > 0 && px < width && py > 0 && py < height && dx * dx + dy * dy <= radius * radius;
        }
    }
    return inside * 255 / (samples * samples);
}

float fallProgress(unsigned long elapsed, unsigned long duration) {
    const float t = min(1.0f, float(elapsed) / duration);
    return 0.5f * t * (1 + t);  // Speeds up as the leaf falls.
}

// Draws one row of a card, stretched to the target width.
void drawCardRow(uint16_t* to, int targetWidth, const uint16_t* from, const uint8_t* cover,
                 int width, int light, int y) {
    const uint32_t step = (uint32_t(width) << 16) / targetWidth;
    uint32_t position = step / 2;
    for (int x = 0; x < targetWidth; ++x, position += step) {
        const int source = position >> 16;
        const int alpha = cover[source];
        if (!alpha) {
            continue;
        }
        const uint16_t color = light < 256 ? shade(from[source], light, x, y) : from[source];
        to[x] = alpha == 255 ? color : blend(to[x], color, alpha);
    }
}
}

void FlapDisplay::renderWell(Deck& deck) {
    const int cellWidth = deck.cellWidth();
    const int cellHeight = deck.cellHeight();
    const int hinge = deck.above + deck.height / 2;
    const int pinReach = deck.notchReach - 1;
    const int stacked = deck.below - 1;  // The last row is the lip of the well.
    for (int y = 0; y < cellHeight; ++y) {
        for (int x = 0; x < cellWidth; ++x) {
            uint16_t color = gray565(y == cellHeight - 1 ? 62 : 6, x, y);
            // The edges of the cards behind, each lower and darker than the last.
            for (int behind = stacked; behind > 0 && y > hinge && y < cellHeight - 1; --behind) {
                const int alpha = cardCoverage(x - deck.side, y - deck.above - behind,
                                               deck.width, deck.height, deck.radius());
                color = blend(color, gray565(76 - 20 * behind, x, y), alpha);
            }
            const int fromSide = min(x, cellWidth - 1 - x);
            const float fromAxis = (y + 0.5f - hinge) / pinReach;
            if (fromSide < deck.side + deck.notchWidth) {
                if (fabsf(fromAxis) < 1) {  // The axle is a metal cylinder lit from above.
                    const float lit = max(0.0f, 1 - fabsf(fromAxis + 0.35f));
                    color = gray565(34 + lroundf(150 * lit * lit), x, y);
                } else if (abs(y - hinge) <= deck.notchReach) {
                    color = gray565(4, x, y);
                }
            }
            deck.well[y * cellWidth + x] = color;
        }
    }
}

bool FlapDisplay::renderDeck(Deck& deck, const lgfx::IFont& font, float scaleX, float scaleY,
                             float capHeight) {
    const size_t area = deck.width * deck.height;
    const size_t count = strlen(deck.glyphs);
    deck.pixels = static_cast<uint16_t*>(ps_malloc(count * area * sizeof(uint16_t)));
    deck.well = static_cast<uint16_t*>(
        ps_malloc(deck.cellWidth() * deck.cellHeight() * sizeof(uint16_t)));
    deck.cover = static_cast<uint8_t*>(malloc(area));
    M5Canvas mask;
    mask.setPsram(true);
    mask.setColorDepth(lgfx::grayscale_8bit);
    if (!deck.pixels || !deck.well || !deck.cover ||
        !mask.createSprite(deck.width * supersample, deck.height * supersample)) {
        return false;
    }
    mask.setFont(&font);
    mask.setTextSize(scaleX * supersample, scaleY * supersample);
    mask.setTextColor(TFT_WHITE);
    mask.setTextDatum(textdatum_t::baseline_center);

    renderWell(deck);
    const int half = deck.height / 2;
    for (int y = 0; y < deck.height; ++y) {
        const bool besideAxle = y >= half - deck.notchReach && y < half + deck.notchReach;
        for (int x = 0; x < deck.width; ++x) {
            const bool notch = besideAxle && min(x, deck.width - 1 - x) < deck.notchWidth;
            deck.cover[y * deck.width + x] =
                notch ? 0 : cardCoverage(x, y, deck.width, deck.height, deck.radius());
        }
    }

    const auto* coverage = static_cast<const uint8_t*>(mask.getBuffer());
    const int stride = mask.width();
    const int baseline = lroundf((deck.height + capHeight * scaleY) * supersample / 2);
    uint16_t* out = deck.pixels;
    for (size_t index = 0; index < count; ++index) {
        const char text[2] = {deck.glyphs[index], '\0'};
        mask.fillScreen(TFT_BLACK);
        if (text[0] != ' ') {
            mask.drawString(text, mask.width() / 2, baseline);
        }
        for (int y = 0; y < deck.height; ++y) {
            // Each half is a separate card, lit from above.
            const bool upper = y < half;
            const int row = upper ? y : y - half;
            int card = (upper ? 60 : 54) - 20 * row / half;
            int light = (upper ? 256 : 246) - 34 * row / half;  // For the ink, out of 256.
            if (y == half - 1 || y == half) {  // The gap between the cards.
                card = 3;
                light = 8;
            } else if (y == half - 2 || y == deck.height - 1) {  // Lower edges turn away from the light.
                card = card * 5 / 8;
                light = light * 3 / 4;
            } else if (y == 0 || y == half + 1) {  // Upper edges catch it.
                card += 12;
            }
            for (int x = 0; x < deck.width; ++x) {
                int sum = 0;
                for (int sampleRow = 0; sampleRow < supersample; ++sampleRow) {
                    const uint8_t* source =
                        coverage + (y * supersample + sampleRow) * stride + x * supersample;
                    for (int column = 0; column < supersample; ++column) {
                        sum += source[column];
                    }
                }
                const int alpha = sum / (supersample * supersample);
                const int speckle = grain(x, y, index);
                const auto mix = [&](int ink) {
                    return speckle + (card * (255 - alpha) + (ink * light >> 8) * alpha) / 255;
                };
                *out++ = dither565(mix(242), mix(236), mix(220), x, y);
            }
        }
    }
    return true;
}

bool FlapDisplay::begin() {
    scratch_ = static_cast<uint16_t*>(malloc(large_.cellWidth() * large_.cellHeight() * sizeof(uint16_t)));
    if (!scratch_ || !renderDeck(large_, fonts::DejaVu72, 1.42f, 1.85f, 52) ||
        !renderDeck(small_, fonts::FreeSansBold18pt7b, 0.72f, 1.1f, 25)) {
        return false;
    }

    // The hour drum also carries a blank, and the minute-tens drum stops at five.
    static constexpr const char* reels[] = {" 1", "0123456789", "012345", "0123456789"};
    for (size_t index = 0; index < largeCount; ++index) {
        flaps_[index] = {&large_, reels[index], reels[index], largeX[index], largeTop,
                         ' ', ' ', ' ', ' ', false, 0, false, 0, false, ' ', 0, false, 0};
    }
    static constexpr const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    // Weekday, blank, month, blank and day. The blanks stay still during a show.
    static constexpr const char* rowReels[] = {letters, letters, letters, " ", letters,
                                               letters, letters, " ", " 123", "0123456789"};
    static_assert(sizeof(rowReels) / sizeof(rowReels[0]) == smallCount, "One reel for each small flap");
    int x = (M5.Display.width() - int(smallCount) * small_.cellWidth()) / 2;
    for (size_t index = 0; index < smallCount; ++index) {
        flaps_[largeCount + index] = {&small_, nullptr, rowReels[index], x, smallTop,
                                      ' ', ' ', ' ', ' ', false, 0, false, 0, false, ' ', 0, false, 0};
        x += small_.cellWidth();
    }

    for (int y = top; y < bottom; ++y) {
        drawFaceplate(0, y, M5.Display.width(), 1);
    }
    drawStud(separatorX, largeTop + large_.above + large_.height / 2 - 22);
    drawStud(separatorX, largeTop + large_.above + large_.height / 2 + 22);
    for (const auto& flap : flaps_) {
        drawFlap(flap, {flap.current, flap.current, 0});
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

void FlapDisplay::drawFlap(const Flap& flap, const Turn& upper, const Turn& lower) {
    const Deck& deck = *flap.deck;
    const int width = deck.width;
    const int half = deck.height / 2;
    const int cellWidth = deck.cellWidth();
    memcpy(scratch_, deck.well, cellWidth * deck.cellHeight() * sizeof(uint16_t));

    float upperShadow = 0;  // How far the upper leaf's shadow reaches below the hinge.
    for (const bool top : {true, false}) {
        const Turn& turn = top ? upper : lower;
        const float extent = cosf(turn.progress * float(M_PI));  // Positive above the hinge.
        const float lift = sinf(turn.progress * float(M_PI));  // How far the leaf stands out.
        const float shadow = 0.5f * half * lift;
        const float blur = 1 + 0.35f * half * lift;
        const bool hasLeaf = top == (extent >= 0);
        const int leaf = hasLeaf
            ? min(half, int(lroundf(fabsf(extent) * half / (1 - perspective * lift)))) : 0;
        const auto drawRow = [&](const uint16_t* face, int source, int target, int widen, int light) {
            const int sourceRow = top ? half - 1 - source : half + source;  // From distances to the hinge.
            const int targetRow = top ? half - 1 - target : half + target;
            drawCardRow(scratch_ + (deck.above + targetRow) * cellWidth + deck.side - widen,
                        width + 2 * widen, face + sourceRow * width, deck.cover + sourceRow * width,
                        width, light, targetRow);
        };
        const auto shadowed = [&](float reach, float softness, int distance) {
            return 256 - lroundf(70 * constrain((reach - distance) / softness, 0.0f, 1.0f));
        };
        const auto widenAt = [&](float along) {  // along is 0 at the hinge and 1 at the free edge.
            const float near = perspective * lift * along;
            return min(deck.side, int(lroundf(width * near / (1 - near) / 2)));
        };

        // Behind the leaf: the top half of the new card, or the bottom half of the old one.
        const uint16_t* behind = glyphPixels(deck, top ? turn.to : turn.from);
        const float upperBlur = 1 + 0.7f * upperShadow;
        for (int distance = leaf; distance < half; ++distance) {
            const int light = top ? 256 - lroundf(65 * max(extent, 0.0f))
                                  : min(shadowed(leaf + shadow, blur, distance),
                                        shadowed(upperShadow, upperBlur, distance));
            drawRow(behind, distance, distance, 0, light);
        }

        // The leaf: the front is the top of the old card and the back is the bottom of the new one.
        const uint16_t* face = glyphPixels(deck, top ? turn.from : turn.to);
        const int leafLight = 256 - lroundf((top ? 75 : 45) * (1 - fabsf(extent)));
        for (int distance = 0; distance < leaf; ++distance) {
            // Undo the perspective to find the distance from the hinge on the leaf itself.
            const float along = distance / (fabsf(extent) * half + distance * perspective * lift);
            const int light = top ? leafLight
                                  : (leafLight * shadowed(upperShadow, upperBlur, distance)) >> 8;
            drawRow(face, min(half - 1, int(along * half)), distance, widenAt(along), light);
        }

        // The thickness of the free edge, which is all that shows when the leaf is edge-on. It is no
        // brighter than a card, because a light edge flickers as a white line when the flaps spin.
        const int thickness = hasLeaf ? lroundf(lift * (width > 40 ? 2 : 1)) : 0;
        const int inset = deck.side - widenAt(1) + deck.radius() / 2;
        for (int distance = leaf; distance < min(half, leaf + thickness); ++distance) {
            const int row = deck.above + (top ? half - 1 - distance : half + distance);
            for (int x = inset; x < cellWidth - inset; ++x) {
                scratch_[row * cellWidth + x] = gray565(30, x, row);
            }
        }
        if (top && hasLeaf) {
            upperShadow = shadow;
        }
    }
    M5.Display.setSwapBytes(true);
    M5.Display.pushImage(flap.x, flap.y, cellWidth, deck.cellHeight(), scratch_);
}

void FlapDisplay::drawFaceplate(int x, int y, int width, int height) {
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            scratch_[row * width + column] = faceplate(x + column, y + row);
        }
    }
    M5.Display.setSwapBytes(true);
    M5.Display.pushImage(x, y, width, height, scratch_);
}

void FlapDisplay::drawStud(int centerX, int centerY) {
    constexpr int reach = 7;
    constexpr int size = 2 * reach;
    constexpr float radius = 4.5f;
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            const float dx = column + 0.5f - reach;
            const float dy = row + 0.5f - reach;
            const float distance = sqrtf(dx * dx + dy * dy);
            const auto inside = [&](float edge) {
                return int(255 * constrain(edge - distance + 0.5f, 0.0f, 1.0f));
            };
            const int x = centerX - reach + column;
            const int y = centerY - reach + row;
            // A dark seat around a domed, off-white stud lit from above.
            const int level = 205 - lroundf(9 * dy + 2 * dx);
            const uint16_t seat = blend(faceplate(x, y), gray565(8, x, y), inside(radius + 1.2f));
            scratch_[row * size + column] =
                blend(seat, dither565(level, level - 5, level - 18, x, y), inside(radius));
        }
    }
    M5.Display.setSwapBytes(true);
    M5.Display.pushImage(centerX - reach, centerY - reach, size, size, scratch_);
}

void FlapDisplay::drawSeparator(const char* period) {
    if (period_ && strcmp(period_, period) == 0) {
        return;
    }
    period_ = period;
    auto& display = M5.Display;
    const int cardBottom = largeTop + large_.above + large_.height;
    drawFaceplate(separatorX - 11, cardBottom - 18, 22, 18);
    display.setFont(&fonts::Font2);
    display.setTextSize(1);
    display.setTextColor(TFT_LIGHTGREY);
    display.setTextDatum(textdatum_t::middle_center);
    display.drawString(period, separatorX, cardBottom - 9);
}

void FlapDisplay::show(const ClockFace& face, bool audibleRow) {
    rowAudible_ = audibleRow;
    if (sweeping_) {  // The show ends on the new face instead.
        face_ = face;
        return;
    }
    const unsigned long now = millis();
    unsigned long delayBeforeStart = 0;
    // Start from the right, where a clock's fastest wheel is.
    for (size_t step = 0; step < largeCount + smallCount; ++step) {
        const bool isLarge = step < largeCount;
        const size_t position = isLarge ? largeCount - 1 - step : step - largeCount;
        auto& flap = flaps_[isLarge ? position : step];
        flap.target = isLarge ? face.time[position] : face.row[position];
        if (!flap.moving && flap.current != flap.target) {
            flap.next = nextOnReel(flap);
            flap.startsAt = now + delayBeforeStart;
            flap.moving = true;
            delayBeforeStart += flapStagger;
        }
    }
    drawSeparator(face.pm ? "PM" : "AM");
}

void FlapDisplay::playShow(const ClockFace& face, bool sweepFirst) {
    face_ = face;
    sweeping_ = sweepFirst;
    spinFromBlank();
}

void FlapDisplay::spinFromBlank() {
    constexpr size_t count = largeCount + smallCount;
    const unsigned long now = millis();
    spinStartsAt_ = now + count * showStagger + flipDuration + showPause;
    for (size_t index = 0; index < count; ++index) {
        auto& flap = flaps_[index];
        const bool isLarge = index < largeCount;
        if (sweeping_) {
            flap.target = flap.showReel[strlen(flap.showReel) - 1];
        } else {
            flap.target = isLarge ? face_.time[index] : face_.row[index - largeCount];
        }
        // Spin from blank to the target and stop the first time it comes up. A reel that starts
        // with a blank needs one step fewer, because the flap already shows it.
        const char* found = strchr(flap.showReel, flap.target);
        flap.stepsLeft = found ? found - flap.showReel + (flap.showReel[0] == ' ' ? 0 : 1) : 0;
        flap.clearing = true;
        if (!flap.moving) {  // A moving flap lands before it clears.
            startNextTurn(flap, now + index * showStagger);
        }
    }
    if (!sweeping_) {
        drawSeparator(face_.pm ? "PM" : "AM");
    }
}

bool FlapDisplay::sweepFinished() const {
    const unsigned long now = millis();
    for (const auto& flap : flaps_) {
        if (flap.moving || now - flap.landedAt < showPause) {
            return false;
        }
    }
    return true;
}

bool FlapDisplay::showing() const {
    if (sweeping_) {
        return true;
    }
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
            if (flap.settling) {
                const float t = float(now - flap.landedAt) / settleDuration;
                flap.settling = t < 1;
                drawFlap(flap, {flap.previous, flap.current,
                                flap.settling ? 1 - rebound * 4 * t * (1 - t) : 1});
            }
            continue;
        }
        flap.settling = false;
        if (flap.trailing && now - flap.trailingStartsAt >= showFlipDuration) {
            flap.trailing = false;
            ++landed;
        }
        const bool fast = !flap.clearing && flap.stepsLeft > showSlowSteps;
        const unsigned long duration = fast ? showFlipDuration : flipDuration;
        // The slow flips wait for the last leaf to land, which brings the halves together.
        const bool overlaps = fast && flap.stepsLeft - 1 > showSlowSteps;
        if (overlaps && now - flap.startsAt >= showReleaseInterval) {
            // The trailing leaf has landed by now, because it fell for one interval longer.
            flap.trailing = now - flap.startsAt < showFlipDuration;
            landed += !flap.trailing;
            flap.trailingFrom = flap.current;
            flap.trailingStartsAt = flap.startsAt;
            flap.current = flap.next;
            --flap.stepsLeft;
            startNextTurn(flap, now);
        }
        const unsigned long elapsed = now - flap.startsAt;
        if (elapsed < duration) {
            const Turn turn{flap.current, flap.next, fallProgress(elapsed, duration)};
            if (flap.trailing) {
                drawFlap(flap, turn, {flap.trailingFrom, flap.current,
                                      fallProgress(now - flap.trailingStartsAt, showFlipDuration)});
            } else {
                drawFlap(flap, turn);
            }
            continue;
        }
        flap.previous = flap.current;
        flap.current = flap.next;
        drawFlap(flap, {flap.previous, flap.current, 1});
        landed += flap.deck == &large_ || rowAudible_ || flap.clearing || flap.stepsLeft > 0;
        if (!flap.clearing && flap.stepsLeft > 0) {
            --flap.stepsLeft;
        }
        startNextTurn(flap, now);
        // A flap that turns again right away has no time to rebound.
        flap.settling = !flap.moving || static_cast<long>(flap.startsAt - now) > 0;
        flap.landedAt = now;
    }
    if (sweeping_ && sweepFinished()) {
        sweeping_ = false;
        spinFromBlank();
    }
    return landed;
}
