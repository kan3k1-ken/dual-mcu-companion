#ifndef COMPANION_U5_I2C_OWNER_H
#define COMPANION_U5_I2C_OWNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_I2C_OWNER_MAX_WRITE 33U

typedef bool (*companion_u5_i2c_write_fn)(void *context, uint8_t address, const uint8_t *bytes,
                                          size_t length);
typedef bool (*companion_u5_i2c_read_fn)(void *context, uint8_t address, uint8_t reg,
                                         uint8_t *value);

typedef struct {
    companion_u5_i2c_write_fn write;
    companion_u5_i2c_read_fn read;
    void *context;
    bool busy;
    bool faulted;
    uint32_t writes;
    uint32_t reads;
    uint32_t rejected;
    uint32_t failures;
} companion_u5_i2c_owner_t;

bool companion_u5_i2c_owner_init(companion_u5_i2c_owner_t *owner, companion_u5_i2c_write_fn write,
                                 companion_u5_i2c_read_fn read, void *context);
bool companion_u5_i2c_owner_write(companion_u5_i2c_owner_t *owner, uint8_t address,
                                  const uint8_t *bytes, size_t length);
bool companion_u5_i2c_owner_read_register(companion_u5_i2c_owner_t *owner, uint8_t address,
                                          uint8_t reg, uint8_t *value);
void companion_u5_i2c_owner_release(companion_u5_i2c_owner_t *owner);

#endif
