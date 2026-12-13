#ifndef COMPANION_U5_LOCAL_PIN_AUTH_H
#define COMPANION_U5_LOCAL_PIN_AUTH_H

#include "profile_emotion_service.h"
#include "uart_protocol.h"

#define COMPANION_U5_LOCAL_PIN_TIMEOUT_MS 5000U

/* Runtime-task owned. UART carries transient PIN bytes on the trusted board
 * link. Only a matching reply for the current enabled U5 administrator grants
 * account identity. Physical management confirmation remains separate. */
typedef struct {
    companion_uart_pin_verify_frame_t request;
    uint8_t identity_key[COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE];
    uint32_t authorization_epoch;
    uint32_t started_at_ms;
    uint32_t generation;
    companion_uart_pin_status_t status;
    uint8_t challenge_words;
    bool pending;
    bool sent;
    bool authenticated;
} companion_u5_local_pin_auth_t;

void companion_u5_local_pin_auth_cancel(companion_u5_local_pin_auth_t *auth);
void companion_u5_local_pin_auth_begin(companion_u5_local_pin_auth_t *auth, uint32_t sequence,
                                       const char pin[COMPANION_UART_PIN_DIGITS],
                                       const companion_u5_profile_emotion_service_t *profiles,
                                       uint32_t now_ms, uint32_t generation);
void companion_u5_local_pin_auth_poll(companion_u5_local_pin_auth_t *auth,
                                      const companion_u5_profile_emotion_service_t *profiles,
                                      uint32_t now_ms, uint32_t generation,
                                      bool transport_available);
void companion_u5_local_pin_auth_add_entropy(companion_u5_local_pin_auth_t *auth, uint32_t word);
bool companion_u5_local_pin_auth_request_ready(const companion_u5_local_pin_auth_t *auth);
void companion_u5_local_pin_auth_mark_sent(companion_u5_local_pin_auth_t *auth);
bool companion_u5_local_pin_auth_receive(companion_u5_local_pin_auth_t *auth,
                                         const companion_uart_pin_result_frame_t *result,
                                         uint32_t now_ms);

#endif
