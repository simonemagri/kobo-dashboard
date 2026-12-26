/* Segnaposto di kdash: serve solo all'accelerometro dei Kobo sunxi, che il Glo HD non ha. */
#pragma once
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
static inline int32_t i2c_smbus_read_i2c_block_data(int f, uint8_t c, uint8_t l, uint8_t *v) { (void) f; (void) c; (void) l; (void) v; return -1; }
static inline int32_t i2c_smbus_read_byte_data(int f, uint8_t c) { (void) f; (void) c; return -1; }
