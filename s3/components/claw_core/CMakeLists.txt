idf_component_register(
    SRCS
        "src/claw_core.c"
        "src/claw_version.c"
        "src/claw_paths.c"
        "src/claw_core_agent_loop.c"
        "src/claw_core_context.c"
        "src/claw_core_control.c"
        "src/claw_core_events.c"
        "src/claw_core_messages.c"
        "src/claw_core_context_persist.c"
        "src/claw_core_utils.c"
        "src/claw_task.c"
        "src/claw_core_llm.c"
        "src/llm/claw_llm_runtime.c"
        "src/llm/claw_llm_http_transport.c"
        "src/llm/backends/claw_llm_backend_anthropic.c"
        "src/llm/backends/claw_llm_backend_openai_compatible.c"
        "src/llm/backends/claw_llm_backend_custom.c"
        "src/llm/media/claw_media_pipeline.c"
    INCLUDE_DIRS
        "include"
        "src"
    REQUIRES
        esp_http_client
        http_reuse
        esp-tls
        freertos
        mbedtls
        claw_utils
    PRIV_REQUIRES
        claw_event_router
)

set(CLAW_GIT_VERSION "unknown")
set(CLAW_S3_REPOSITORY "${CMAKE_CURRENT_LIST_DIR}/../..")
execute_process(
    # Version identity must reflect the independent S3 repository, not
    # unrelated integration-workspace evidence files.
    COMMAND git -C "${CLAW_S3_REPOSITORY}" describe --always --tags
    OUTPUT_VARIABLE CLAW_GIT_VERSION
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT CLAW_GIT_VERSION)
    set(CLAW_GIT_VERSION "unknown")
endif()
execute_process(
    # Windows tooling can normalize checked-in managed component files from
    # LF to CRLF. That is not a source revision and must not invalidate the
    # application identity; all semantic worktree or index changes still do.
    COMMAND git -C "${CLAW_S3_REPOSITORY}" diff --ignore-cr-at-eol --quiet
    RESULT_VARIABLE CLAW_WORKTREE_SEMANTIC_DIFF
    ERROR_QUIET
)
execute_process(
    COMMAND git -C "${CLAW_S3_REPOSITORY}" diff --cached --ignore-cr-at-eol --quiet
    RESULT_VARIABLE CLAW_INDEX_SEMANTIC_DIFF
    ERROR_QUIET
)
if(NOT CLAW_WORKTREE_SEMANTIC_DIFF EQUAL 0 OR NOT CLAW_INDEX_SEMANTIC_DIFF EQUAL 0)
    string(APPEND CLAW_GIT_VERSION "-dirty")
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE CLAW_GIT_VERSION="${CLAW_GIT_VERSION}")
