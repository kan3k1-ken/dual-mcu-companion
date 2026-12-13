#ifndef COMPANION_S3_COTA_DEPLOYMENT_RECORD_H
#define COMPANION_S3_COTA_DEPLOYMENT_RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_COTA_DEPLOYMENT_BYTES 288U
#define COMPANION_COTA_DEPLOYMENT_BODY_BYTES 224U
#define COMPANION_COTA_DEPLOYMENT_BUS_PROFILE                                                      \
    "COTA-BUS-V1;U5=STM32U575,USART3,PC10,PC11;S3=ESP32-S3,UART1,GPIO17,GPIO18;115200,460800;"     \
    "physical-trusted-fixed-assembly"

extern const uint8_t companion_cota_deployment_s3_native_root[32];

/* The target supplies its factory MAC and independently compiled release key.
 * No package, client or peer selects these arguments. */
bool companion_cota_deployment_record_validate(const uint8_t *record, size_t bytes,
                                               const uint8_t factory_mac[6],
                                               const uint8_t public_key[65]);

#endif
