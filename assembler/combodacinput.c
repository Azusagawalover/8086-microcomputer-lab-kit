#include "combodacinput.h"

#include <string.h>

static int sample_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static int sample_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

static ComboDacInputStatus sample_error(ComboDacInputStatus status,
                                        ComboDacInputLocation *where, unsigned sample,
                                        const char *text, const char *at) {
    if (where) {
        where->sample = sample;
        where->offset = (size_t)(at - text);
    }
    return status;
}

static ComboDacInputStatus read_sample(const char *begin, const char *end,
                                       unsigned char *sample, const char **bad) {
    const char *at, *overflow = NULL;
    unsigned base = 10, value = 0;
    int digit;
    if (end - begin >= 2 && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
        begin += 2;
        base = 16;
    } else if (end > begin && (end[-1] == 'h' || end[-1] == 'H')) {
        --end;
        base = 16;
    }
    if (begin == end) {
        *bad = begin;
        return COMBO_DAC_INPUT_SYNTAX;
    }
    for (at = begin; at < end; ++at) {
        digit = sample_digit(*at);
        if (digit < 0 || (unsigned)digit >= base) {
            *bad = at;
            return COMBO_DAC_INPUT_SYNTAX;
        }
        if (!overflow) {
            value = value * base + (unsigned)digit;
            if (value > 255u) overflow = at;
        }
    }
    if (overflow) {
        *bad = overflow;
        return COMBO_DAC_INPUT_RANGE;
    }
    *sample = (unsigned char)value;
    return COMBO_DAC_INPUT_OK;
}

ComboDacInputStatus combo_dac_input_parse(const char *text, unsigned char *samples,
                                         unsigned *count, ComboDacInputLocation *where) {
    unsigned char parsed[COMBO_DAC_PLAY_MAX_SAMPLES];
    unsigned length = 0;
    const char *at = text, *begin, *bad;
    ComboDacInputStatus status;
    if (where) {
        where->sample = 0;
        where->offset = 0;
    }
    if (!text || !samples || !count) return COMBO_DAC_INPUT_ARGUMENT;

    while (sample_space(*at)) ++at;
    if (!*at) return sample_error(COMBO_DAC_INPUT_EMPTY, where, 1, text, at);
    for (;;) {
        if (*at == ',') return sample_error(COMBO_DAC_INPUT_SYNTAX, where, length + 1, text, at);
        if (length == COMBO_DAC_PLAY_MAX_SAMPLES)
            return sample_error(COMBO_DAC_INPUT_TOO_MANY, where, length + 1, text, at);
        begin = at;
        while (*at && *at != ',' && !sample_space(*at)) ++at;
        status = read_sample(begin, at, &parsed[length], &bad);
        if (status != COMBO_DAC_INPUT_OK)
            return sample_error(status, where, length + 1, text, bad);
        ++length;
        while (sample_space(*at)) ++at;
        if (!*at) break;
        if (*at == ',') {
            ++at;
            while (sample_space(*at)) ++at;
            if (!*at) return sample_error(COMBO_DAC_INPUT_SYNTAX, where, length + 1, text, at);
        }
    }
    memcpy(samples, parsed, length);
    *count = length;
    return COMBO_DAC_INPUT_OK;
}

int combo_dac_input_format(char *text, size_t capacity, const unsigned char *samples,
                           unsigned count) {
    static const char hex[] = "0123456789ABCDEF";
    char formatted[COMBO_DAC_INPUT_TEXT_CAPACITY];
    char *out = formatted;
    size_t length;
    unsigned i, high;
    if (!text || !samples || !count || count > COMBO_DAC_PLAY_MAX_SAMPLES) return 0;
    for (i = 0; i < count; ++i) {
        if (i > 0) {
            if (i % 8u == 0) {
                *out++ = '\r';
                *out++ = '\n';
            } else {
                *out++ = ' ';
            }
        }
        high = samples[i] >> 4;
        if (high >= 10u) *out++ = '0';
        *out++ = hex[high];
        *out++ = hex[samples[i] & 15u];
        *out++ = 'H';
    }
    *out++ = '\0';
    length = (size_t)(out - formatted);
    if (length > capacity) return 0;
    memcpy(text, formatted, length);
    return 1;
}
