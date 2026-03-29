#pragma once

#include <stdint.h>
#include <stddef.h>

uint16_t link_crc16_ccitt(const uint8_t *data, size_t len);