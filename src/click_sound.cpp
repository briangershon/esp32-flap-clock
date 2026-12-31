#include "click_sound.h"

#include <M5Unified.h>
#include <math.h>

namespace {
constexpr uint32_t sampleRate = 22050;
constexpr size_t sampleCount = sampleRate * 25 / 1000;
constexpr size_t variantCount = 4;
constexpr int firstChannel = 1;  // Channel 0 plays the startup and power-down tones.
constexpr int channelCount = 4;
int16_t samples[variantCount][sampleCount];
}

void beginClickSound() {
    for (size_t variant = 0; variant < variantCount; ++variant) {
        const float pitch = 0.92f + 0.055f * variant;
        for (size_t index = 0; index < sampleCount; ++index) {
            const float t = float(index) / sampleRate;
            const float noise = random(-1000, 1001) / 1000.0f;
            // The snap of the leaf, the ring of the plastic, and the thud of the case.
            const float snap = noise * expf(-t / 0.0015f);
            const float ring = sinf(2 * float(M_PI) * 2100 * pitch * t) * expf(-t / 0.003f);
            const float thud = sinf(2 * float(M_PI) * 480 * pitch * t) * expf(-t / 0.006f);
            const float fade = 1.0f - float(index) / sampleCount;
            samples[variant][index] = 32767 * fade * (0.45f * snap + 0.25f * ring + 0.3f * thud);
        }
    }
}

void playClick() {
    static size_t count = 0;
    M5.Speaker.playRaw(samples[random(variantCount)], sampleCount, sampleRate, false, 1,
                       firstChannel + count++ % channelCount, true);
}
