#include "PerimeterDecoder.h"
#include <math.h>
#include <string.h>

// Tidskonstant (L/R) for strømmen i kablet, fra kort til langt kabel
static const float TEMPLATE_TAU_US[PerimeterDecoder::TEMPLATE_COUNT] = {20, 60, 150, 400};

PerimeterDecoder::PerimeterDecoder() : _count(0), _foldedEnergy(0) {
    memset(_folded, 0, sizeof(_folded));

    int8_t levels[PERIMETER_CODE_TICKS];
    perimeterBuildLevels(levels);

    const int STEPS = 20; // Små skridt pr. punkt, så korte pulser regnes rigtigt
    const float stepUs = (float)PERIMETER_PERIOD_US / (BINS * STEPS);

    for (int t = 0; t < TEMPLATE_COUNT; t++) {
        float alpha = 1.0f - expf(-stepUs / TEMPLATE_TAU_US[t]);
        float current = 0;
        float sum = 0;

        // Første gennemløb får strømmen ind i sit faste forløb
        for (int pass = 0; pass < 2; pass++) {
            sum = 0;
            for (int bin = 0; bin < BINS; bin++) {
                float before = current;
                float level = levels[bin * PERIMETER_CODE_TICKS / BINS];
                for (int s = 0; s < STEPS; s++) {
                    current += alpha * (level - current);
                }
                _templates[t][bin] = current - before; // Spolens spænding
                sum += _templates[t][bin];
            }
        }

        float energy = 0;
        for (int bin = 0; bin < BINS; bin++) {
            _templates[t][bin] -= sum / BINS;
            energy += _templates[t][bin] * _templates[t][bin];
        }
        for (int bin = 0; bin < BINS; bin++) {
            _templates[t][bin] /= sqrtf(energy);
        }
    }
}

void PerimeterDecoder::clear() {
    _count = 0;
}

bool PerimeterDecoder::push(int16_t sample, float sampleRate) {
    float samplesPerPeriod = sampleRate * PERIMETER_PERIOD_US * 1e-6f;
    int needed = (int)ceilf(samplesPerPeriod * FOLD_PERIODS) + 1;
    if (samplesPerPeriod < PERIMETER_CODE_TICKS * 2 || needed > BUFFER_SIZE) {
        _count = 0;
        return false; // For langsom eller hurtig til at afkode
    }

    _buffer[_count++] = sample;
    if (_count < needed) {
        return false;
    }

    fold(samplesPerPeriod);

    // Behold de nyeste perioder, så der kommer et resultat pr. periode
    int drop = (int)samplesPerPeriod;
    _count -= drop;
    memmove(_buffer, _buffer + drop, _count * sizeof(_buffer[0]));
    return true;
}

void PerimeterDecoder::fold(float samplesPerPeriod) {
    float sum = 0;
    for (int bin = 0; bin < BINS; bin++) {
        float value = 0;
        for (int period = 0; period < FOLD_PERIODS; period++) {
            float position = (period + (float)bin / BINS) * samplesPerPeriod;
            int index = (int)position;
            float fraction = position - index;
            value += _buffer[index] * (1 - fraction) + _buffer[index + 1] * fraction;
        }
        _folded[bin] = value / FOLD_PERIODS;
        sum += _folded[bin];
    }

    _foldedEnergy = 0;
    for (int bin = 0; bin < BINS; bin++) {
        _folded[bin] -= sum / BINS;
        _foldedEnergy += _folded[bin] * _folded[bin];
    }
}

PerimeterDecoder::Result PerimeterDecoder::decode(int templateIndex) {
    const float* pattern = _templates[templateIndex];
    float highest = 0;
    float lowest = 0;

    for (int shift = 0; shift < BINS; shift++) {
        float match = 0;
        int split = BINS - shift;
        for (int i = 0; i < split; i++) {
            match += _folded[i + shift] * pattern[i];
        }
        for (int i = split; i < BINS; i++) {
            match += _folded[i - split] * pattern[i];
        }
        if (match > highest) highest = match;
        if (match < lowest) lowest = match;
    }

    float best = (highest >= -lowest) ? highest : lowest;
    float other = (highest >= -lowest) ? -lowest : highest;

    Result result = {0, 0, false};
    if (_foldedEnergy > 0) {
        result.correlation = best / sqrtf(_foldedEnergy);
        result.amplitude = fabsf(best) / sqrtf(BINS);
        result.clear = fabsf(best) > other * 1.2f;
    }
    return result;
}
