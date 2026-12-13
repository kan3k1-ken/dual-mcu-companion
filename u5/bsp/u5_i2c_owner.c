#include "u5_i2c_owner.h"

static bool valid_address(uint8_t address) { return address >= 0x03U && address <= 0x77U; }

bool companion_u5_i2c_owner_init(companion_u5_i2c_owner_t *owner, companion_u5_i2c_write_fn write,
                                 companion_u5_i2c_read_fn read, void *context) {
    if (owner == NULL || write == NULL)
        return false;
    *owner = (companion_u5_i2c_owner_t){.write = write, .read = read, .context = context};
    return true;
}

bool companion_u5_i2c_owner_write(companion_u5_i2c_owner_t *owner, uint8_t address,
                                  const uint8_t *bytes, size_t length) {
    if (owner == NULL || owner->write == NULL || owner->faulted || owner->busy ||
        !valid_address(address) || bytes == NULL || length == 0U ||
        length > COMPANION_U5_I2C_OWNER_MAX_WRITE) {
        if (owner != NULL)
            owner->rejected++;
        return false;
    }
    owner->busy = true;
    if (!owner->write(owner->context, address, bytes, length)) {
        owner->busy = false;
        owner->faulted = true;
        owner->failures++;
        return false;
    }
    owner->busy = false;
    owner->writes++;
    return true;
}

bool companion_u5_i2c_owner_read_register(companion_u5_i2c_owner_t *owner, uint8_t address,
                                          uint8_t reg, uint8_t *value) {
    if (owner == NULL || owner->read == NULL || owner->faulted || owner->busy ||
        !valid_address(address) || value == NULL) {
        if (owner != NULL)
            owner->rejected++;
        return false;
    }
    owner->busy = true;
    if (!owner->read(owner->context, address, reg, value)) {
        owner->busy = false;
        owner->faulted = true;
        owner->failures++;
        return false;
    }
    owner->busy = false;
    owner->reads++;
    return true;
}

void companion_u5_i2c_owner_release(companion_u5_i2c_owner_t *owner) {
    if (owner != NULL)
        owner->busy = false;
}
