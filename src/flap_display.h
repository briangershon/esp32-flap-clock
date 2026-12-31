#pragma once

#include <M5Unified.h>

constexpr size_t rowLength = 10;  // Small flaps below the time.

struct ClockFace {
    char time[4];  // Hour tens (or a space), hour ones, minute tens, minute ones.
    char row[rowLength];  // The date, such as "WED DEC 30", a message or the weather.
    bool pm;
};

class FlapDisplay {
public:
    static constexpr int top = 0;
    static constexpr int bottom = 216;

    // Renders every flap image into PSRAM. Returns false if memory runs out.
    bool begin();
    // The small flaps turn silently unless audibleRow is set.
    void show(const ClockFace& face, bool audibleRow = false);
    // Turns every flap to blank, then spins each one forward until it first reaches its
    // character on the face, whose row must be a date. With sweepFirst, the flaps first spin from blank to the last
    // character on their reels.
    void playShow(const ClockFace& face, bool sweepFirst = false);
    bool showing() const;
    // Draws flaps that are moving. Returns how many audible flaps landed: the large ones,
    // plus the small ones during a show or when the row is audible.
    int update();

private:
    // A flap is drawn as a cell: a card with the edge of the well that it sits in.
    struct Deck {
        int width;  // Size of the card.
        int height;
        int side;  // Width of the well around the card.
        int above;
        int below;
        int notchWidth;  // Cutouts at the hinge that show the axle.
        int notchReach;  // How far a cutout extends above and below the hinge.
        const char* glyphs;
        uint16_t* pixels;  // Card faces, without the corners and notches cut out.
        uint16_t* well;  // The cell without a card.
        uint8_t* cover;  // How much of each pixel the card covers.

        int cellWidth() const { return width + 2 * side; }
        int cellHeight() const { return above + height + below; }
        int radius() const { return width / 11; }
    };
    struct Flap {
        const Deck* deck;
        const char* reel;  // Characters in turning order, or null to change in one step.
        const char* showReel;  // Characters to spin through during a show.
        int x;
        int y;
        char previous;
        char current;
        char next;
        char target;
        bool moving;
        unsigned long startsAt;
        bool clearing;  // Turning to blank at the start of a show.
        int stepsLeft;  // Flips left in a show, including the current one.
        bool trailing;  // An earlier leaf is still falling over the bottom half.
        char trailingFrom;  // What that leaf turned from. It turns to the current character.
        unsigned long trailingStartsAt;
        bool settling;  // Rebounding after a landing.
        unsigned long landedAt;
    };

    struct Turn {
        char from;
        char to;
        float progress;  // 0 when the leaf is released, 0.5 when it is level and 1 when it lands.
    };

    static constexpr size_t largeCount = 4;
    static constexpr size_t smallCount = rowLength;

    bool renderDeck(Deck& deck, const lgfx::IFont& font, float scaleX, float scaleY, float capHeight);
    static void renderWell(Deck& deck);
    static const uint16_t* glyphPixels(const Deck& deck, char glyph);
    static char nextOnReel(const Flap& flap);
    static char nextInShow(const Flap& flap);
    void startNextTurn(Flap& flap, unsigned long now);
    void spinFromBlank();
    bool sweepFinished() const;
    // The halves differ only while two leaves are falling.
    void drawFlap(const Flap& flap, const Turn& upper, const Turn& lower);
    void drawFlap(const Flap& flap, const Turn& turn) { drawFlap(flap, turn, turn); }
    void drawFaceplate(int x, int y, int width, int height);
    void drawStud(int centerX, int centerY);
    void drawSeparator(const char* period);

    Deck large_{68, 138, 2, 2, 4, 3, 6, " 0123456789", nullptr, nullptr, nullptr};
    Deck small_{28, 46, 1, 1, 3, 2, 3, " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-",
                nullptr, nullptr, nullptr};
    Flap flaps_[largeCount + smallCount]{};
    uint16_t* scratch_ = nullptr;
    const char* period_ = nullptr;
    unsigned long spinStartsAt_ = 0;
    ClockFace face_{};  // What the show ends on.
    bool rowAudible_ = false;
    bool sweeping_ = false;  // Spinning to the ends of the reels, before the face.
};
