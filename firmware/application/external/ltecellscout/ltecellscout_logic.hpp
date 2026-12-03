/*
 * Copyright (C) 2026 xterm111
 *
 * This file is part of PortaPack.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

#ifndef __LTECELLSCOUT_LOGIC_H__
#define __LTECELLSCOUT_LOGIC_H__

/* Bands, preset files, the cell list and the walk of a blind search. Everything
 * stays in the namespace of the app, which keeps it out of the firmware image. */

#include <stdint.h>
#include "ltecellscout_link.hpp"

namespace ui::external_app::ltecellscout {

constexpr int max_operators = 8;
constexpr int max_carriers = 64;
constexpr int max_blocks = 16;
constexpr int max_channels = 2000;  // 100 kHz steps in the widest band (B42, B43)
constexpr int max_faint = 12;

/* LTE downlink bands (3GPP TS 36.101, table 5.7.3-1). Frequencies are in units
 * of 100 kHz, the EARFCN step. Some bands overlap in frequency. */
struct Band {
    uint8_t number;
    uint16_t low;  // downlink frequency of the first EARFCN
    uint32_t first, last;
};
constexpr int band_count = 32;  // one bit each in a uint32_t
static constexpr Band bands[band_count] = {
    {1, 21100, 0, 599},
    {2, 19300, 600, 1199},
    {3, 18050, 1200, 1949},
    {4, 21100, 1950, 2399},
    {5, 8690, 2400, 2649},
    {7, 26200, 2750, 3449},
    {8, 9250, 3450, 3799},
    {11, 14759, 4750, 4949},
    {12, 7290, 5010, 5179},
    {13, 7460, 5180, 5279},
    {14, 7580, 5280, 5379},
    {17, 7340, 5730, 5849},
    {18, 8600, 5850, 5999},
    {19, 8750, 6000, 6149},
    {20, 7910, 6150, 6449},
    {21, 14959, 6450, 6599},
    {25, 19300, 8040, 8689},
    {26, 8590, 8690, 9039},
    {28, 7580, 9210, 9659},
    {29, 7170, 9660, 9769},
    {30, 23500, 9770, 9869},
    {32, 14520, 9920, 10359},
    {34, 20100, 36200, 36349},
    {38, 25700, 37750, 38249},
    {39, 18800, 38250, 38649},
    {40, 23000, 38650, 39649},
    {41, 24960, 39650, 41589},
    {42, 34000, 41590, 43589},
    {43, 36000, 43590, 45589},
    {48, 35500, 55240, 56739},
    {66, 21100, 66436, 67335},
    {71, 6170, 68586, 68935}};
constexpr uint32_t last_earfcn = 68935;

inline int band_index(uint32_t number) {
    for (int i = 0; i < band_count; i++)
        if (bands[i].number == number) return i;
    return -1;
}

inline int band_of(uint32_t earfcn) {
    for (int i = 0; i < band_count; i++)
        if (earfcn >= bands[i].first && earfcn <= bands[i].last) return i;
    return -1;
}

inline uint32_t channel_of(int band, uint32_t earfcn) {
    return bands[band].low + earfcn - bands[band].first;
}

/* Decimal number; with scale 10, one decimal is read and the result is tenths. */
inline uint32_t parse_number(const char* s, int scale) {
    uint32_t value = 0;
    while (*s >= '0' && *s <= '9') value = value * 10 + (*s++ - '0');
    value *= scale;
    if (scale == 10 && *s == '.' && s[1] >= '0' && s[1] <= '9') value += s[1] - '0';
    return value;
}

inline void copy_text(char* to, const char* from, int size) {
    int i = 0;
    for (; i < size - 1 && from[i]; i++) to[i] = from[i];
    to[i] = 0;
}

/* What a preset file says. */
struct Preset {
    struct Operator {
        char plmn[8];
        char name[10];
    } operators[max_operators];
    struct Carrier {
        uint32_t earfcn;
        uint8_t mask;  // one bit per operator
    } carriers[max_carriers];
    struct Block {
        uint16_t low, high;  // 100 kHz units
        uint8_t mask;
    } blocks[max_blocks];
    uint8_t operator_count, carrier_count, block_count;
    uint32_t sweep_mask;  // one bit per entry of the band table

    /* "234-10+234-20" to a bit per known operator */
    uint8_t mask_of(const char* list) const {
        uint8_t mask = 0;
        while (*list) {
            for (int i = 0; i < operator_count; i++) {
                const char* code = operators[i].plmn;
                int n = 0;
                while (code[n] && code[n] == list[n]) n++;
                if (!code[n] && (!list[n] || list[n] == '+')) mask |= 1 << i;
            }
            while (*list && *list != '+') list++;
            if (*list) list++;
        }
        return mask;
    }

    /* OP,plmn,name   CARRIER,earfcn,width,plmns,...   BLOCK,low,high,plmns
     * SWEEP,band     A line starting with a number is a channel: just its
     * EARFCN will do. Anything else is ignored. The line is modified. */
    void parse_line(char* line) {
        // some editors start a file with a byte order mark
        if (line[0] == '\xEF' && line[1] == '\xBB' && line[2] == '\xBF') line += 3;
        if (line[0] >= '0' && line[0] <= '9') {
            add_carrier(parse_number(line, 1), 0);
            return;
        }
        const char* end = line;
        while (*end) end++;
        const char* fields[4];
        for (auto& field : fields) field = end;  // missing fields are empty
        const char kind = line[0];
        int count = 0;
        for (char* p = line; p < end; p++) {
            if (*p != ',') continue;
            *p = 0;
            if (count < 4) fields[count++] = p + 1;
        }

        if (kind == 'O' && operator_count < max_operators) {
            auto& op = operators[operator_count++];
            copy_text(op.plmn, fields[0], sizeof(op.plmn));
            copy_text(op.name, fields[1], sizeof(op.name));
        } else if (kind == 'C') {
            add_carrier(parse_number(fields[0], 1), mask_of(fields[2]));
        } else if (kind == 'B' && block_count < max_blocks) {
            auto& block = blocks[block_count++];
            block.low = parse_number(fields[0], 10);
            block.high = parse_number(fields[1], 10);
            block.mask = mask_of(fields[2]);
        } else if (kind == 'S') {
            const int band = band_index(parse_number(fields[0], 1));
            if (band >= 0) sweep_mask |= 1u << band;
        }
    }

    void add_carrier(uint32_t earfcn, uint8_t mask) {
        const int band = band_of(earfcn);
        if (band < 0 || carrier_count >= max_carriers) return;
        carriers[carrier_count++] = {earfcn, mask};
        sweep_mask |= 1u << band;
    }

    bool lists_band(int band) const {
        for (int i = 0; i < carrier_count; i++)
            if (band_of(carriers[i].earfcn) == band) return true;
        return false;
    }

    /* Operators using an EARFCN according to the file. */
    uint8_t operators_at(uint32_t earfcn) const {
        for (int i = 0; i < carrier_count; i++)
            if (carriers[i].earfcn == earfcn && carriers[i].mask) return carriers[i].mask;
        const int band = band_of(earfcn);
        if (band < 0) return 0;
        const uint32_t channel = channel_of(band, earfcn);
        for (int i = 0; i < block_count; i++)
            if (channel > blocks[i].low && channel < blocks[i].high) return blocks[i].mask;
        return 0;
    }
};

/* Where the centre of a carrier is likely to be above the lower edge of the
 * occupied spectrum: 20, 10, 15 and 5 MHz wide. */
static constexpr uint8_t guesses[4] = {90, 45, 67, 22};

/* Half the channel of a carrier, in 100 kHz: equals n_rb from 15 up. */
inline int half_width(int n_rb) {
    return n_rb > 7 ? n_rb : 7;
}

/* A cell as shown on screen. */
struct Entry {
    uint32_t earfcn;
    uint16_t pci;
    int16_t rsrp, rsrq, sinr;  // tenths of dB
    uint8_t n_rb, ports, flags;
    uint8_t age, hits;
};

/* One PCI this close in EARFCN is the same cell: carriers cannot be that near. */
inline bool same_cell(uint32_t earfcn, uint16_t pci, uint32_t other_earfcn, uint16_t other_pci) {
    return pci == other_pci && earfcn <= other_earfcn + 5 && other_earfcn <= earfcn + 5;
}

/* How much an entry is to be believed. */
inline int certainty(const Entry& entry) {
    return ((entry.flags & lcs_link::flag_tentative) ? 0 : 2) + ((entry.flags & lcs_link::flag_mib) ? 1 : 0);
}

/* Adds a cell to the results, or improves the entry it already has. */
inline void merge_result(Entry* results, uint8_t& count, int capacity, const Entry& entry) {
    for (int i = 0; i < count; i++) {
        Entry& old = results[i];
        if (!same_cell(old.earfcn, old.pci, entry.earfcn, entry.pci)) continue;
        if (certainty(entry) > certainty(old) || (certainty(entry) == certainty(old) && entry.sinr > old.sinr)) old = entry;
        return;
    }
    if (count < capacity) results[count++] = entry;
}

/* Faint detections while listening to one place: one is easily noise, the same
 * one a second time is worth showing. */
struct Faint {
    struct Heard {
        uint32_t earfcn;
        uint16_t pci;
    } heard[max_faint];
    uint8_t count;

    void reset() { count = 0; }

    bool again(uint32_t earfcn, uint16_t pci) {
        for (int i = 0; i < count; i++)
            if (same_cell(heard[i].earfcn, heard[i].pci, earfcn, pci)) return true;
        if (count < max_faint) heard[count++] = {earfcn, pci};
        return false;
    }
};

/* Without a list: visits the occupied parts of a band. Positions are 100 kHz
 * steps from the bottom of the band. Each visit must cover 200 kHz either side. */
struct Walker {
    int16_t cursor;
    int16_t edge;  // start of the occupied stretch being examined, or -1
    int8_t guess;

    void reset() {
        cursor = 0;
        edge = -1;
        guess = 0;
    }

    /* taken(at) tells whether a position belongs to a carrier already known. */
    template <typename Taken>
    bool next(const uint8_t* levels, int width, int threshold, int& position, Taken&& taken) {
        auto occupied = [&](int at) { return at < width && levels[at] >= threshold && !taken(at); };
        while (true) {
            if (edge < 0) {
                // three samples across 1 MHz, so that a narrow spur does not count
                while (cursor < width && !(occupied(cursor) && occupied(cursor + 5) && occupied(cursor + 10))) cursor++;
                if (cursor >= width) return false;
                edge = cursor;
                guess = 0;
                cursor += 6;
            }
            if (guess < 4) {
                position = edge + guesses[guess++];
                if (occupied(position)) return true;
                continue;
            }
            if (!occupied(cursor)) {
                edge = -1;
                cursor++;
                continue;
            }
            position = cursor;
            cursor += 4;
            return true;
        }
    }

    /* A carrier of n_rb resource blocks (0 if unknown) was found at position. */
    void found(int position, int n_rb) {
        const int half = half_width(n_rb);
        // Skip it only if it starts about where the occupied stretch does.
        // Otherwise something below it has not been found yet.
        if (edge >= 0 && position - half > edge + 12) return;
        if (position + half + 1 > cursor) cursor = position + half + 1;
        edge = -1;
    }
};

}  // namespace ui::external_app::ltecellscout

#endif
