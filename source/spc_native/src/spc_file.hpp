// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// The .spc container: layout constants and song tags (ID666 and xid6).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace spc_file {

constexpr size_t kCpuRegisters = 0x25;
constexpr size_t kRam = 0x100;
constexpr size_t kDspRegisters = 0x10100;
constexpr size_t kHiddenRam = 0x101C0;
constexpr size_t kMinimumSize = 0x10180;
constexpr size_t kExtendedTags = 0x10200;

bool is_valid(const uint8_t* file, size_t size);

struct Tags {
    std::string title, game, artist, dumper, comment; // UTF-8
    double seconds = 0;      // time before the fade; 0 if the file does not say
    double fade_seconds = 0;
};
Tags read_tags(const uint8_t* file, size_t size);

} // namespace spc_file
