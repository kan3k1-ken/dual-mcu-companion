#ifndef COMPANION_S3_XIAOZHI_WEBSOCKET_RECEIVE_QUEUE_H
#define COMPANION_S3_XIAOZHI_WEBSOCKET_RECEIVE_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY 8U
#define COMPANION_S3_XIAOZHI_RECEIVE_FRAME_MAX_BYTES 1280U

typedef struct {
    int opcode;
    size_t bytes;
    uint8_t payload[COMPANION_S3_XIAOZHI_RECEIVE_FRAME_MAX_BYTES];
} companion_s3_xiaozhi_receive_frame_t;

typedef struct {
    companion_s3_xiaozhi_receive_frame_t frames[COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY];
    size_t read_index;
    size_t write_index;
    size_t count;
} companion_s3_xiaozhi_receive_queue_t;

void companion_s3_xiaozhi_receive_queue_init(companion_s3_xiaozhi_receive_queue_t *queue);
bool companion_s3_xiaozhi_receive_queue_push(companion_s3_xiaozhi_receive_queue_t *queue,
                                             int opcode, const uint8_t *payload, size_t bytes);
bool companion_s3_xiaozhi_receive_queue_pop(companion_s3_xiaozhi_receive_queue_t *queue,
                                            companion_s3_xiaozhi_receive_frame_t *frame);
size_t companion_s3_xiaozhi_receive_queue_count(const companion_s3_xiaozhi_receive_queue_t *queue);

#endif
