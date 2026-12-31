/*
 * PROJECT:     LiberNT EXT4 formatter
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native formatter geometry and block-device interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#include <ext4_mkfs.h>

#define E4_FORMAT_MIN_BYTES (64ULL * 1024 * 1024)
#define E4_FORMAT_MAX_BYTES (2ULL * 1024 * 1024 * 1024 * 1024)

bool E4FormatGeometry(uint64_t Bytes, uint32_t SectorSize);
int E4FormatVolume(struct ext4_blockdev *Device, const uint8_t Uuid[16], const char *Label);
