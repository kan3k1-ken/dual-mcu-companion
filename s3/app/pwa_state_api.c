#include "pwa_state_api.h"

#include <stdio.h>

static bool elapsed_is_within(uint32_t now_ms, uint32_t then_ms, uint32_t maximum_ms) {
    return (uint32_t)(now_ms - then_ms) <= maximum_ms;
}

static bool sequence_is_newer(uint32_t candidate, uint32_t previous) {
    const uint32_t delta = candidate - previous;
    return candidate != previous && delta < COMPANION_MAX_MONOTONIC_INTERVAL_MS;
}

static bool session_is_current(const companion_s3_lan_http_runtime_t *runtime, uint32_t session_id,
                               uint32_t now_ms) {
    return runtime != NULL && runtime->policy.authenticated && session_id != 0U &&
           runtime->policy.session_id == session_id &&
           elapsed_is_within(now_ms, runtime->policy.session_started_ms,
                             COMPANION_S3_SESSION_MAX_AGE_MS);
}

static const char *connectivity_name(companion_s3_connectivity_t connectivity) {
    switch (connectivity) {
    case COMPANION_S3_CONNECTIVITY_OFFLINE:
        return "OFFLINE";
    case COMPANION_S3_CONNECTIVITY_DEGRADED:
        return "DEGRADED";
    case COMPANION_S3_CONNECTIVITY_ONLINE:
        return "ONLINE";
    case COMPANION_S3_CONNECTIVITY_UNKNOWN:
    default:
        return "UNKNOWN";
    }
}

static const char *privacy_name(companion_s3_privacy_state_t state) {
    switch (state) {
    case COMPANION_S3_PRIVACY_DISABLED:
        return "PRIVACY_DISABLED";
    case COMPANION_S3_PRIVACY_ENABLED:
        return "AVAILABLE";
    case COMPANION_S3_PRIVACY_UNKNOWN:
    default:
        return "UNKNOWN";
    }
}

static const char *relationship_name(companion_uart_relationship_band_t band) {
    switch (band) {
    case COMPANION_UART_RELATIONSHIP_NEW:
        return "NEW";
    case COMPANION_UART_RELATIONSHIP_KNOWN:
        return "KNOWN";
    case COMPANION_UART_RELATIONSHIP_TRUSTED:
        return "TRUSTED";
    case COMPANION_UART_RELATIONSHIP_COUNT:
    default:
        return "UNKNOWN";
    }
}

static companion_s3_pwa_state_result_t result(companion_s3_pwa_state_reason_t reason, int length,
                                              size_t capacity) {
    if (length < 0 || (size_t)length >= capacity) {
        return (companion_s3_pwa_state_result_t){false, COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL,
                                                 0U};
    }
    return (companion_s3_pwa_state_result_t){reason == COMPANION_S3_PWA_STATE_OK, reason,
                                             (size_t)length};
}

companion_s3_pwa_state_result_t
companion_s3_pwa_state_render(const companion_s3_lan_http_runtime_t *runtime,
                              const companion_s3_pwa_source_facts_t *facts, uint32_t session_id,
                              uint32_t now_ms, companion_s3_pwa_state_endpoint_t endpoint,
                              char *output, size_t output_capacity) {
    int length;

    if (runtime == NULL || facts == NULL || output == NULL || output_capacity == 0U ||
        endpoint >= COMPANION_S3_PWA_STATE_ENDPOINT_COUNT) {
        return (companion_s3_pwa_state_result_t){false, COMPANION_S3_PWA_STATE_INVALID_REQUEST, 0U};
    }
    output[0] = '\0';
    if (!session_is_current(runtime, session_id, now_ms)) {
        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"rejected\","
                          "\"reason\":\"AUTH_REQUIRED\"}");
        return result(COMPANION_S3_PWA_STATE_AUTH_REQUIRED, length, output_capacity);
    }

    if (endpoint == COMPANION_S3_PWA_STATE_STATUS) {
        const char *u5_state = "UNKNOWN";
        const char *esp12f_state = "UNKNOWN";
        const char *battery_per_mille = "null";
        const char *external_power_present = "null";
        const char *tof_distance_mm = "null";
        const char *imu_state = "UNKNOWN";
        const char *pitch_deg100 = "null";
        const char *roll_deg100 = "null";
        const char *safety_state = "null";
        const char *relationship_band = "UNKNOWN";
        const char *emotion_valence = "null";
        const char *emotion_arousal = "null";
        const char *emotion_confidence = "null";
        char battery_buffer[8];
        char external_power_buffer[6];
        char tof_buffer[8];
        char pitch_buffer[8];
        char roll_buffer[8];
        char safety_buffer[4];
        char emotion_valence_buffer[8];
        char emotion_arousal_buffer[8];
        char emotion_confidence_buffer[8];
        const bool telemetry_fresh = facts->u5_telemetry_observed &&
                                     elapsed_is_within(now_ms, facts->u5_telemetry_received_ms,
                                                       COMPANION_S3_PWA_U5_MAX_AGE_MS);
        const bool affect_fresh =
            facts->u5_affect_observed &&
            elapsed_is_within(now_ms, facts->u5_affect_received_ms, facts->u5_affect.ttl_ms);

        if (facts->u5_link_observed) {
            u5_state =
                elapsed_is_within(now_ms, facts->u5_observed_ms, COMPANION_S3_PWA_U5_MAX_AGE_MS)
                    ? (facts->u5_link_available ? "AVAILABLE" : "NOT_AVAILABLE")
                    : "STALE";
        }
        if (facts->esp12f_observed) {
            esp12f_state =
                telemetry_fresh ? connectivity_name(facts->esp12f_connectivity) : "STALE";
        }
        if (telemetry_fresh) {
            const companion_uart_u5_telemetry_frame_t *telemetry = &facts->u5_telemetry;
            u5_state = "AVAILABLE";
            if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_POWER_VALID) != 0U) {
                (void)snprintf(battery_buffer, sizeof(battery_buffer), "%u",
                               (unsigned)telemetry->battery_per_mille);
                battery_per_mille = battery_buffer;
                (void)snprintf(external_power_buffer, sizeof(external_power_buffer), "%s",
                               telemetry->external_power_present ? "true" : "false");
                external_power_present = external_power_buffer;
            }
            if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_TOF_VALID) != 0U) {
                (void)snprintf(tof_buffer, sizeof(tof_buffer), "%u",
                               (unsigned)telemetry->tof_distance_mm);
                tof_distance_mm = tof_buffer;
            }
            if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_IMU_VALID) != 0U) {
                imu_state = (telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_IMU_STABLE) != 0U
                                ? "STABLE"
                                : "UNSTABLE";
                (void)snprintf(pitch_buffer, sizeof(pitch_buffer), "%d",
                               (int)telemetry->pitch_deg100);
                (void)snprintf(roll_buffer, sizeof(roll_buffer), "%d", (int)telemetry->roll_deg100);
                pitch_deg100 = pitch_buffer;
                roll_deg100 = roll_buffer;
            }
            if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_SAFETY_VALID) != 0U) {
                (void)snprintf(safety_buffer, sizeof(safety_buffer), "%u",
                               (unsigned)telemetry->safety_state);
                safety_state = safety_buffer;
            }
        }
        if (affect_fresh) {
            relationship_band = relationship_name(facts->u5_affect.relationship_band);
            (void)snprintf(emotion_valence_buffer, sizeof(emotion_valence_buffer), "%d",
                           (int)facts->u5_affect.valence);
            (void)snprintf(emotion_arousal_buffer, sizeof(emotion_arousal_buffer), "%u",
                           (unsigned)facts->u5_affect.arousal);
            (void)snprintf(emotion_confidence_buffer, sizeof(emotion_confidence_buffer), "%u",
                           (unsigned)facts->u5_affect.confidence);
            emotion_valence = emotion_valence_buffer;
            emotion_arousal = emotion_arousal_buffer;
            emotion_confidence = emotion_confidence_buffer;
        }
        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"accepted\",\"s3Network\":\"%s\","
                          "\"u5Link\":\"%s\",\"esp12fNetwork\":\"%s\",\"camera\":\"%s\","
                          "\"microphone\":\"%s\",\"mobility\":\"MOBILITY_NOT_INSTALLED\","
                          "\"batteryPerMille\":%s,\"externalPowerPresent\":%s,"
                          "\"tofDistanceMm\":%s,\"imuState\":\"%s\",\"pitchDeg100\":%s,"
                          "\"rollDeg100\":%s,\"safetyState\":%s,"
                          "\"relationshipBand\":\"%s\",\"emotionValence\":%s,"
                          "\"emotionArousal\":%s,\"emotionConfidence\":%s}",
                          connectivity_name(runtime->agent.connectivity), u5_state, esp12f_state,
                          privacy_name(runtime->privacy.camera),
                          privacy_name(runtime->privacy.microphone), battery_per_mille,
                          external_power_present, tof_distance_mm, imu_state, pitch_deg100,
                          roll_deg100, safety_state, relationship_band, emotion_valence,
                          emotion_arousal, emotion_confidence);
    } else if (endpoint == COMPANION_S3_PWA_STATE_ENVIRONMENT) {
        if (!facts->environment_valid) {
            length = snprintf(output, output_capacity,
                              "{\"schemaVersion\":1,\"decision\":\"accepted\","
                              "\"state\":\"%s\"}",
                              facts->environment_sample_seen ? "STALE" : "NOT_AVAILABLE");
        } else if (!elapsed_is_within(now_ms, facts->environment_observed_ms,
                                      COMPANION_S3_PWA_ENVIRONMENT_MAX_AGE_MS) ||
                   (facts->u5_telemetry_observed &&
                    !elapsed_is_within(now_ms, facts->u5_telemetry_received_ms,
                                       COMPANION_S3_PWA_U5_MAX_AGE_MS))) {
            length = snprintf(output, output_capacity,
                              "{\"schemaVersion\":1,\"decision\":\"accepted\","
                              "\"state\":\"STALE\"}");
        } else if (facts->temperature_milli_c < -40000 || facts->temperature_milli_c > 85000 ||
                   facts->humidity_milli_percent > 100000U) {
            length = snprintf(output, output_capacity,
                              "{\"schemaVersion\":1,\"decision\":\"accepted\","
                              "\"state\":\"NOT_AVAILABLE\"}");
        } else {
            length = snprintf(output, output_capacity,
                              "{\"schemaVersion\":1,\"decision\":\"accepted\","
                              "\"state\":\"AVAILABLE\",\"temperatureMilliC\":%ld,"
                              "\"humidityMilliPercent\":%lu}",
                              (long)facts->temperature_milli_c,
                              (unsigned long)facts->humidity_milli_percent);
        }
    } else if (endpoint == COMPANION_S3_PWA_STATE_HOME) {
        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"accepted\","
                          "\"state\":\"HOME_NOT_CONFIGURED\"}");
    } else if (!facts->mood_clock_ready) {
        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"rejected\","
                          "\"reason\":\"TIME_NOT_READY\"}");
        return result(COMPANION_S3_PWA_STATE_TIME_NOT_READY, length, output_capacity);
    } else if (!facts->mood_persistence_ready || !facts->mood_history_committed) {
        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"rejected\","
                          "\"reason\":\"PERSISTENCE_UNAVAILABLE\"}");
        return result(COMPANION_S3_PWA_STATE_PERSISTENCE_UNAVAILABLE, length, output_capacity);
    } else {
        size_t offset;
        const uint32_t first_day =
            facts->mood_current_utc_day >= COMPANION_S3_MOOD_HISTORY_DAYS - 1U
                ? facts->mood_current_utc_day - (COMPANION_S3_MOOD_HISTORY_DAYS - 1U)
                : 0U;

        length = snprintf(output, output_capacity,
                          "{\"schemaVersion\":1,\"decision\":\"accepted\",\"days\":[");
        if (length < 0 || (size_t)length >= output_capacity) {
            return (companion_s3_pwa_state_result_t){false, COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL,
                                                     0U};
        }
        offset = (size_t)length;
        for (uint32_t index = 0U; index < COMPANION_S3_MOOD_HISTORY_DAYS; ++index) {
            const uint32_t day = first_day + index;
            const companion_s3_mood_day_bucket_t *bucket =
                &facts->mood_history.days[day % COMPANION_S3_MOOD_HISTORY_DAYS];
            const bool available = bucket->sample_count != 0U && bucket->epoch_day == day;
            char valence_json[12];
            char arousal_json[12];

            if (available) {
                const int32_t count = bucket->sample_count;
                const int32_t valence = bucket->valence_sum >= 0
                                            ? (bucket->valence_sum + count / 2) / count
                                            : -((-bucket->valence_sum + count / 2) / count);
                const uint32_t arousal =
                    (bucket->arousal_sum + (uint32_t)count / 2U) / (uint32_t)count;
                (void)snprintf(valence_json, sizeof(valence_json), "%d", (int)valence);
                (void)snprintf(arousal_json, sizeof(arousal_json), "%lu", (unsigned long)arousal);
            } else {
                (void)snprintf(valence_json, sizeof(valence_json), "null");
                (void)snprintf(arousal_json, sizeof(arousal_json), "null");
            }
            length = snprintf(output + offset, output_capacity - offset,
                              "%s{\"epochDay\":%lu,\"valence\":%s,\"arousal\":%s,"
                              "\"sampleCount\":%u}",
                              index == 0U ? "" : ",", (unsigned long)day, valence_json,
                              arousal_json, (unsigned)(available ? bucket->sample_count : 0U));
            if (length < 0 || (size_t)length >= output_capacity - offset) {
                return (companion_s3_pwa_state_result_t){
                    false, COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL, 0U};
            }
            offset += (size_t)length;
        }
        length = snprintf(output + offset, output_capacity - offset, "]}");
        if (length < 0 || (size_t)length >= output_capacity - offset) {
            return (companion_s3_pwa_state_result_t){false, COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL,
                                                     0U};
        }
        offset += (size_t)length;
        return (companion_s3_pwa_state_result_t){true, COMPANION_S3_PWA_STATE_OK, offset};
    }
    return result(COMPANION_S3_PWA_STATE_OK, length, output_capacity);
}

bool companion_s3_pwa_source_facts_update_u5_telemetry(
    companion_s3_pwa_source_facts_t *facts, const companion_uart_u5_telemetry_frame_t *telemetry,
    uint32_t received_at_ms) {
    uint8_t encoded[COMPANION_UART_U5_TELEMETRY_FRAME_SIZE];

    if (facts == NULL || telemetry == NULL ||
        companion_uart_encode_u5_telemetry(telemetry, encoded, sizeof(encoded)) !=
            sizeof(encoded)) {
        return false;
    }
    if (facts->u5_telemetry_observed) {
        const uint32_t previous = facts->u5_telemetry.sequence;
        const bool stream_fresh = elapsed_is_within(received_at_ms, facts->u5_telemetry_received_ms,
                                                    COMPANION_S3_PWA_U5_MAX_AGE_MS);
        /* U5 can reboot without S3. Rebase only after the old stream expires. */
        if (telemetry->sequence == previous ||
            (stream_fresh && !sequence_is_newer(telemetry->sequence, previous))) {
            return false;
        }
    }

    facts->u5_telemetry_observed = true;
    facts->u5_telemetry_received_ms = received_at_ms;
    facts->u5_telemetry = *telemetry;
    facts->u5_link_observed = true;
    facts->u5_link_available = true;
    facts->u5_observed_ms = received_at_ms;
    facts->esp12f_observed =
        (telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_ESP12F_OBSERVED) != 0U;
    facts->esp12f_connectivity =
        !facts->esp12f_observed ? COMPANION_S3_CONNECTIVITY_UNKNOWN
                                : (telemetry->esp12f_online ? COMPANION_S3_CONNECTIVITY_ONLINE
                                                            : COMPANION_S3_CONNECTIVITY_OFFLINE);
    facts->environment_valid =
        (telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_ENVIRONMENT_VALID) != 0U;
    if (facts->environment_valid) {
        facts->environment_sample_seen = true;
        facts->environment_observed_ms = received_at_ms;
        facts->temperature_milli_c = (int32_t)telemetry->temperature_centi_c * 10;
        facts->humidity_milli_percent = (uint32_t)telemetry->humidity_centipercent * 10U;
    } else {
        facts->temperature_milli_c = 0;
        facts->humidity_milli_percent = 0U;
    }
    return true;
}

bool companion_s3_pwa_source_facts_update_u5_affect(
    companion_s3_pwa_source_facts_t *facts, const companion_uart_affect_context_frame_t *affect,
    uint32_t received_at_ms) {
    uint8_t encoded[COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE];

    if (facts == NULL || affect == NULL ||
        companion_uart_encode_affect_context(affect, encoded, sizeof(encoded)) != sizeof(encoded) ||
        affect->flags !=
            (COMPANION_UART_AFFECT_CONTEXT_VALID | COMPANION_UART_AFFECT_CONTEXT_FRESH) ||
        (facts->u5_affect_observed &&
         !sequence_is_newer(affect->sequence, facts->u5_affect.sequence))) {
        return false;
    }

    facts->u5_affect_observed = true;
    facts->u5_affect_received_ms = received_at_ms;
    facts->u5_affect = *affect;
    return true;
}

const char *companion_s3_pwa_state_reason_name(companion_s3_pwa_state_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_PWA_STATE_OK:
        return "OK";
    case COMPANION_S3_PWA_STATE_AUTH_REQUIRED:
        return "AUTH_REQUIRED";
    case COMPANION_S3_PWA_STATE_TIME_NOT_READY:
        return "TIME_NOT_READY";
    case COMPANION_S3_PWA_STATE_PERSISTENCE_UNAVAILABLE:
        return "PERSISTENCE_UNAVAILABLE";
    case COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL:
        return "OUTPUT_TOO_SMALL";
    case COMPANION_S3_PWA_STATE_INVALID_REQUEST:
    default:
        return "INVALID_REQUEST";
    }
}

const char *companion_s3_pwa_state_http_status(companion_s3_pwa_state_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_PWA_STATE_OK:
        return "200 OK";
    case COMPANION_S3_PWA_STATE_AUTH_REQUIRED:
        return "401 Unauthorized";
    case COMPANION_S3_PWA_STATE_TIME_NOT_READY:
    case COMPANION_S3_PWA_STATE_PERSISTENCE_UNAVAILABLE:
        return "503 Service Unavailable";
    case COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL:
        return "500 Internal Server Error";
    case COMPANION_S3_PWA_STATE_INVALID_REQUEST:
    default:
        return "400 Bad Request";
    }
}
