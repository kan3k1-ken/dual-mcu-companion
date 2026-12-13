#include "xiaozhi_websocket_receive_queue.h"

#include <string.h>

void companion_s3_xiaozhi_receive_queue_init(companion_s3_xiaozhi_receive_queue_t *queue) {
    if (queue != NULL) {
        *queue = (companion_s3_xiaozhi_receive_queue_t){0};
    }
}

bool companion_s3_xiaozhi_receive_queue_push(companion_s3_xiaozhi_receive_queue_t *queue,
                                             int opcode, const uint8_t *payload, size_t bytes) {
    companion_s3_xiaozhi_receive_frame_t *slot;

    if (queue == NULL || payload == NULL || bytes == 0U ||
        bytes > COMPANION_S3_XIAOZHI_RECEIVE_FRAME_MAX_BYTES ||
        queue->count >= COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY) {
        return false;
    }
    slot = &queue->frames[queue->write_index];
    slot->opcode = opcode;
    slot->bytes = bytes;
    (void)memcpy(slot->payload, payload, bytes);
    queue->write_index = (queue->write_index + 1U) % COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY;
    queue->count++;
    return true;
}

bool companion_s3_xiaozhi_receive_queue_pop(companion_s3_xiaozhi_receive_queue_t *queue,
                                            companion_s3_xiaozhi_receive_frame_t *frame) {
    if (queue == NULL || frame == NULL || queue->count == 0U) {
        return false;
    }
    *frame = queue->frames[queue->read_index];
    queue->read_index = (queue->read_index + 1U) % COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY;
    queue->count--;
    return true;
}

size_t companion_s3_xiaozhi_receive_queue_count(const companion_s3_xiaozhi_receive_queue_t *queue) {
    return queue == NULL ? 0U : queue->count;
}
