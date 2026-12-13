#ifndef COMPANION_U5_TOUCH_PORT_H
#define COMPANION_U5_TOUCH_PORT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    COMPANION_U5_TOUCH_ROTATION_0 = 0,
    COMPANION_U5_TOUCH_ROTATION_90
} companion_u5_touch_rotation_t;

typedef enum {
    COMPANION_U5_TOUCH_READ_CURRENT = 0,
    COMPANION_U5_TOUCH_READ_STALE,
    COMPANION_U5_TOUCH_READ_FAILED
} companion_u5_touch_read_status_t;

typedef struct {
    bool pressed;
    uint16_t x;
    uint16_t y;
} companion_u5_touch_sample_t;
typedef struct {
    bool pressed;
    uint16_t x;
    uint16_t y;
} companion_u5_touch_state_t;
#define COMPANION_U5_TOUCH_MAX_TRANSIENT_READ_FAILURES 3U
#define COMPANION_U5_TOUCH_DEBOUNCE_SAMPLES 2U

typedef struct {
    companion_u5_touch_rotation_t rotation;
    companion_u5_touch_state_t last;
    bool candidate_pressed;
    uint8_t candidate_samples;
    uint8_t transient_read_failures;
} companion_u5_touch_port_t;

void companion_u5_touch_port_init(companion_u5_touch_port_t *port,
                                  companion_u5_touch_rotation_t rotation);
bool companion_u5_touch_port_accept(companion_u5_touch_port_t *port,
                                    companion_u5_touch_read_status_t status,
                                    const companion_u5_touch_sample_t *sample);
bool companion_u5_touch_port_read(const companion_u5_touch_port_t *port,
                                  companion_u5_touch_state_t *state);

#ifdef __cplusplus
}
#endif

#endif
