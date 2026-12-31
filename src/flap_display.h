#pragma once

#include <M5Unified.h>

struct ClockFace {
    char time[4];  // Hour tens (or a space), hour ones, minute tens, minute ones.
    char date[8];  // Weekday, month and day, such as "WEDDEC30".
    bool pm;
};

class FlapDisplay {
public:
    static constexpr int top = 0;
    static constexpr int bottom = 216;

    // Renders every flap image into PSRAM. Returns false if memory runs out.
    bool begin();
    void show(const ClockFace& face);
    // Turns every flap to blank, then spins them all until they settle on the face.
    void playShow(const ClockFace& face);
    bool showing() const;
    // Draws flaps that are moving. Returns how many audible flaps landed: the large ones,
    // plus the small ones during a show.
    int update();

private:
    struct Deck {
        int width;
        int height;
        const char* glyphs;
        uint16_t* pixels;
    };
    struct Flap {
        const Deck* deck;
        const char* reel;  // Characters in turning order, or null to change in one step.
        const char* showReel;  // Characters to spin through during a show.
        int x;
        int y;
        char current;
        char next;
        char target;
        bool moving;
        unsigned long startsAt;
        bool clearing;  // Turning to blank at the start of a show.
        int stepsLeft;  // Flips left in a show, including the current one.
    };

    static constexpr size_t largeCount = 4;
    static constexpr size_t smallCount = 8;

    bool renderDeck(Deck& deck, const lgfx::IFont& font, float scaleX, float scaleY, float capHeight);
    static const uint16_t* glyphPixels(const Deck& deck, char glyph);
    static char nextOnReel(const Flap& flap);
    static char nextInShow(const Flap& flap);
    void startNextTurn(Flap& flap, unsigned long now);
    void drawFlap(const Flap& flap, float progress);
    void drawSeparator(const char* period);

    Deck large_{70, 138, " 0123456789", nullptr};
    Deck small_{28, 46, " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ", nullptr};
    Flap flaps_[largeCount + smallCount]{};
    uint16_t* scratch_ = nullptr;
    const char* period_ = nullptr;
    unsigned long spinStartsAt_ = 0;
};
