#include "offline_voice_target_backend.h"

#include <stddef.h>
#include <string.h>

#include "offline_intent_grammar.h"

static bool valid_config(const companion_s3_offline_voice_target_config_t *config) {
    return config != NULL && config->read_semantic != NULL && config->query_context != NULL &&
           config->submit_tts != NULL;
}

static const char *transcript_for(companion_intent_t intent) {
    switch (intent) {
    case COMPANION_INTENT_STATUS_REQUEST:
        return "报告状态";
    case COMPANION_INTENT_STOP:
        return "停止";
    case COMPANION_INTENT_DANCE:
        return "跳舞";
    case COMPANION_INTENT_LOOK_AT:
        return "看这里";
    case COMPANION_INTENT_MOVE_LINEAR:
        return "往前走";
    case COMPANION_INTENT_TURN:
        return "转身";
    case COMPANION_INTENT_POSE:
        return "摆个姿势";
    case COMPANION_INTENT_SPEAK:
        return "说话";
    case COMPANION_INTENT_PHOTO_REQUEST:
        return "拍张照片";
    case COMPANION_INTENT_HOME_REQUEST:
        return "控制家居";
    default:
        return NULL;
    }
}

bool companion_s3_offline_voice_target_backend_init(
    companion_s3_offline_voice_target_backend_t *backend,
    const companion_s3_offline_voice_target_config_t *config) {
    if (backend == NULL) {
        return false;
    }
    (void)memset(backend, 0, sizeof(*backend));
    if (config == NULL) {
        backend->state = COMPANION_S3_OFFLINE_VOICE_TARGET_UNAVAILABLE;
        return true;
    }
    if (!valid_config(config)) {
        backend->state = COMPANION_S3_OFFLINE_VOICE_TARGET_FAULT;
        return false;
    }
    backend->config = *config;
    backend->state = COMPANION_S3_OFFLINE_VOICE_TARGET_READY;
    return true;
}

bool companion_s3_offline_voice_target_backend_available(
    const companion_s3_offline_voice_target_backend_t *backend) {
    return backend != NULL && backend->state == COMPANION_S3_OFFLINE_VOICE_TARGET_READY &&
           valid_config(&backend->config);
}

bool companion_s3_offline_voice_target_backend_accept_event(
    companion_s3_offline_voice_target_backend_t *backend,
    const companion_s3_esp_sr_voice_event_t *event, uint32_t request_id, uint32_t now_ms,
    uint32_t audio_duration_ms) {
    companion_s3_offline_intent_t intent;
    const char *transcript;
    size_t transcript_bytes;

    if (!companion_s3_offline_voice_target_backend_available(backend) || event == NULL ||
        event->kind != COMPANION_S3_ESP_SR_VOICE_EVENT_COMMAND || request_id == 0U ||
        backend->pending_semantic || event->confidence_milli > 1000U ||
        now_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS || audio_duration_ms == 0U ||
        audio_duration_ms > COMPANION_LOCAL_VOICE_MAX_AUDIO_MS) {
        return false;
    }
    if (!companion_s3_offline_intent_from_model_event(event, &intent)) {
        return false;
    }
    transcript = transcript_for(intent.requested_intent);
    if (transcript == NULL) {
        return false;
    }
    transcript_bytes = strlen(transcript);
    if (transcript_bytes == 0U || transcript_bytes > COMPANION_S3_DIALOGUE_MAX_TRANSCRIPT_BYTES) {
        return false;
    }
    backend->semantic = (companion_s3_offline_dialogue_semantic_t){
        .request_id = request_id,
        .act = intent.act,
        .requested_intent = intent.requested_intent,
        .asr_confidence = event->confidence_milli,
        .physical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .logical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .timestamp_ms = now_ms,
        .audio_duration_ms = audio_duration_ms,
        .transcript_bytes = (uint16_t)transcript_bytes,
    };
    (void)memcpy(backend->semantic.transcript, transcript, transcript_bytes + 1U);
    backend->pending_semantic = true;
    return true;
}

bool companion_s3_offline_voice_target_backend_take_semantic(
    companion_s3_offline_voice_target_backend_t *backend,
    companion_s3_offline_dialogue_semantic_t *semantic) {
    if (!companion_s3_offline_voice_target_backend_available(backend) || semantic == NULL ||
        !backend->pending_semantic) {
        return false;
    }
    *semantic = backend->semantic;
    backend->semantic = (companion_s3_offline_dialogue_semantic_t){0};
    backend->pending_semantic = false;
    return true;
}

bool companion_s3_offline_voice_target_backend_publish_u5_decision(
    companion_s3_offline_voice_target_backend_t *backend, uint32_t request_id, bool accepted) {
    if (!companion_s3_offline_voice_target_backend_available(backend) || request_id == 0U ||
        backend->pending_u5_decision) {
        return false;
    }
    backend->u5_decision = (companion_s3_offline_voice_u5_decision_t){
        .request_id = request_id,
        .accepted = accepted,
    };
    backend->pending_u5_decision = true;
    return true;
}

bool companion_s3_offline_voice_target_backend_take_u5_decision(
    const companion_s3_offline_voice_target_backend_t *backend,
    companion_s3_offline_voice_u5_decision_t *decision) {
    if (!companion_s3_offline_voice_target_backend_available(backend) || decision == NULL ||
        !backend->pending_u5_decision) {
        return false;
    }
    *decision = backend->u5_decision;
    return true;
}

bool companion_s3_offline_voice_target_backend_complete_u5_decision(
    companion_s3_offline_voice_target_backend_t *backend, uint32_t request_id) {
    if (!companion_s3_offline_voice_target_backend_available(backend) || request_id == 0U ||
        !backend->pending_u5_decision || backend->u5_decision.request_id != request_id) {
        return false;
    }
    backend->u5_decision = (companion_s3_offline_voice_u5_decision_t){0};
    backend->pending_u5_decision = false;
    return true;
}
