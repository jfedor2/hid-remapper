#ifndef _CRC_H_
#define _CRC_H_

#include <stdint.h>

uint32_t crc32(const uint8_t* buf, int len);
uint32_t crc32_update(uint32_t crc, const uint8_t* buf, int len);

#endif
