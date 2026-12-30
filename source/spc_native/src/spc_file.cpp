// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "spc_file.hpp"
#include <cstring>

namespace spc_file {
namespace {

bool is_utf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i++]);
        int extra = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
        if (extra < 0) return false;
        for (; extra; extra--, i++)
            if (i >= s.size() || (uint8_t(s[i]) & 0xC0) != 0x80) return false;
    }
    return true;
}

// Tags carry no encoding marker. Accept UTF-8 and otherwise assume Latin-1.
std::string text(const uint8_t* p, size_t max) {
    size_t n = 0;
    while (n < max && p[n]) n++;
    while (n && p[n - 1] == ' ') n--;
    std::string s(reinterpret_cast<const char*>(p), n);
    if (is_utf8(s)) return s;
    std::string out;
    for (char ch : s) {
        const uint8_t c = uint8_t(ch);
        if (c < 0x80) out += ch;
        else { out += char(0xC0 | c >> 6); out += char(0x80 | (c & 0x3F)); }
    }
    return out;
}

bool all_digits(const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (p[i] && p[i] != ' ' && (p[i] < '0' || p[i] > '9')) return false;
    return true;
}
double decimal(const uint8_t* p, size_t n) {
    double v = 0;
    for (size_t i = 0; i < n && p[i] >= '0' && p[i] <= '9'; i++) v = v * 10 + (p[i] - '0');
    return v;
}
uint32_t little_endian(const uint8_t* p, size_t n) {
    uint32_t v = 0;
    while (n--) v = v << 8 | p[n];
    return v;
}

void read_extended(const uint8_t* file, size_t size, Tags& tags) {
    if (size < kExtendedTags + 8 || std::memcmp(file + kExtendedTags, "xid6", 4) != 0) return;
    size_t pos = kExtendedTags + 8;
    const size_t declared = little_endian(file + kExtendedTags + 4, 4);
    const size_t end = declared < size - pos ? pos + declared : size;
    double intro = 0, loop = 0, tail = 0, fade = 0, loops = 1;

    while (end - pos >= 4) { // id, type, 16-bit length-or-value, then padded data
        const uint8_t id = file[pos], type = file[pos + 1];
        const size_t value = little_endian(file + pos + 2, 2);
        pos += 4;
        const uint8_t* const data = file + pos;
        const size_t length = type == 0 ? 0 : value;
        if (length > end - pos) break;
        const double ticks = type == 4 && length >= 4 ? little_endian(data, 4) / 64000.0 : 0;
        switch (id) {
        case 0x01: tags.title = text(data, length); break;
        case 0x02: tags.game = text(data, length); break;
        case 0x03: tags.artist = text(data, length); break;
        case 0x04: tags.dumper = text(data, length); break;
        case 0x07: tags.comment = text(data, length); break;
        case 0x30: intro = ticks; break;
        case 0x31: loop = ticks; break;
        case 0x32: tail = ticks; break; // may be negative in theory; never seen
        case 0x33: fade = ticks; break;
        case 0x35: loops = double(value & 0xFF); break;
        default: break;
        }
        const size_t padded = (length + 3) & ~size_t(3);
        if (padded > end - pos) break;
        pos += padded;
    }
    const double total = intro + loop * loops + tail;
    if (total > 0) { tags.seconds = total; tags.fade_seconds = fade; }
}

} // namespace

bool is_valid(const uint8_t* file, size_t size) {
    static const char signature[] = "SNES-SPC700 Sound File Data";
    return file && size >= kMinimumSize && std::memcmp(file, signature, sizeof signature - 1) == 0;
}

Tags read_tags(const uint8_t* file, size_t size) {
    Tags t;
    if (!is_valid(file, size)) return t;
    if (file[0x23] != 27) { // 27 means "no ID666 tag"
        t.title = text(file + 0x2E, 32);
        t.game = text(file + 0x4E, 32);
        t.dumper = text(file + 0x6E, 16);
        t.comment = text(file + 0x7E, 32);
        // Two incompatible layouts exist with nothing to tell them apart but
        // their contents: numbers as decimal text, or as binary.
        const uint8_t artist0 = file[0xB0];
        const bool is_text = all_digits(file + 0xA9, 8) && !(artist0 > '9' || (artist0 && artist0 < '0'));
        if (is_text) {
            t.seconds = decimal(file + 0xA9, 3);
            t.fade_seconds = decimal(file + 0xAC, 5) / 1000;
            t.artist = text(file + 0xB1, 32);
        } else {
            t.seconds = little_endian(file + 0xA9, 3);
            t.fade_seconds = little_endian(file + 0xAC, 4) / 1000.0;
            t.artist = text(file + 0xB0, 32);
        }
    }
    read_extended(file, size, t);
    return t;
}

} // namespace spc_file
