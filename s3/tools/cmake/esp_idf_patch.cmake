# This file mirrors the pinned ESP-Claw edge_agent compatibility patch for
# ESP-IDF releases that expose event_handler only through the init config.
# Keep the operation idempotent so repeated PlatformIO configure runs do not
# duplicate the declaration or implementation.

set(COMPANION_S3_IDF_PATCH_PREFIX "[companion_s3]")

function(companion_s3_patch_file_replace FILE_PATH OLD_TEXT NEW_TEXT PATCH_NAME)
    if(NOT EXISTS "${FILE_PATH}")
        message(FATAL_ERROR "${COMPANION_S3_IDF_PATCH_PREFIX} patch '${PATCH_NAME}' source file not found: ${FILE_PATH}")
    endif()

    file(READ "${FILE_PATH}" FILE_CONTENT)
    string(FIND "${FILE_CONTENT}" "${NEW_TEXT}" NEW_TEXT_OFFSET)
    if(NOT NEW_TEXT_OFFSET EQUAL -1)
        message(STATUS "${COMPANION_S3_IDF_PATCH_PREFIX} patch '${PATCH_NAME}' already applied")
        return()
    endif()

    string(FIND "${FILE_CONTENT}" "${OLD_TEXT}" OLD_TEXT_OFFSET)
    if(OLD_TEXT_OFFSET EQUAL -1)
        message(FATAL_ERROR "${COMPANION_S3_IDF_PATCH_PREFIX} patch '${PATCH_NAME}' could not be verified in ${FILE_PATH}")
    endif()

    string(REPLACE "${OLD_TEXT}" "${NEW_TEXT}" FILE_CONTENT "${FILE_CONTENT}")
    file(WRITE "${FILE_PATH}" "${FILE_CONTENT}")
    message(STATUS "${COMPANION_S3_IDF_PATCH_PREFIX} applied patch '${PATCH_NAME}'")
endfunction()

set(COMPANION_S3_IDF_HTTP_CLIENT_C
    "$ENV{IDF_PATH}/components/esp_http_client/esp_http_client.c")
set(COMPANION_S3_IDF_HTTP_CLIENT_H
    "$ENV{IDF_PATH}/components/esp_http_client/include/esp_http_client.h")

# This is the exact upstream edge_agent patch: the setter updates the private
# client callback so a pooled handle can receive the current lease callback.
companion_s3_patch_file_replace(
    "${COMPANION_S3_IDF_HTTP_CLIENT_C}"
    [=[    client->user_data = data;
    return ESP_OK;
}

static esp_err_t _set_config(esp_http_client_handle_t client, const esp_http_client_config_t *config)]=]
    [=[    client->user_data = data;
    return ESP_OK;
}

esp_err_t esp_http_client_set_event_handler(esp_http_client_handle_t client, http_event_handle_cb event_handler)
{
    if (client == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    client->event_handler = event_handler;
    return ESP_OK;
}

static esp_err_t _set_config(esp_http_client_handle_t client, const esp_http_client_config_t *config)]=]
    "http_client_set_event_handler_impl")

companion_s3_patch_file_replace(
    "${COMPANION_S3_IDF_HTTP_CLIENT_H}"
    [=[esp_err_t esp_http_client_set_user_data(esp_http_client_handle_t client, void *data);

/**
 * @brief      Get HTTP client session errno]=]
    [=[esp_err_t esp_http_client_set_user_data(esp_http_client_handle_t client, void *data);

/**
 * @brief      Set the event handler for the client
 *
 * @param[in]  client  The esp_http_client handle
 * @param[in]  event_handler     The event handler
 *
 * @return
 *     - ESP_OK
 *     - ESP_ERR_INVALID_ARG
 */
esp_err_t esp_http_client_set_event_handler(esp_http_client_handle_t client, http_event_handle_cb event_handler);

/**
 * @brief      Get HTTP client session errno]=]
    "http_client_set_event_handler_decl")
