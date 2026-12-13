# Bind isolated release descriptors to the clean source commit and image counter.
# Snapshot-only dependency/config relocation must never override that identity.
# Reject private snapshot Git metadata instead of concealing generated differences.
if(DEFINED ENV{COMPANION_S3_RELEASE_VERSION})
    get_filename_component(cota_pio "${COMPANION_S3_REPOSITORY}" DIRECTORY)
    get_filename_component(cota_repo "${cota_pio}" DIRECTORY)
    get_filename_component(cota_parent_name "${cota_pio}" NAME)
    get_filename_component(cota_snapshot_name "${COMPANION_S3_REPOSITORY}" NAME)
    if(NOT cota_parent_name STREQUAL ".pio" OR
       NOT cota_snapshot_name MATCHES "^cota-release-source-[A-Za-z0-9._-]+$" OR
       EXISTS "${COMPANION_S3_REPOSITORY}/.git")
        message(FATAL_ERROR "Release identity requires an archive snapshot without Git overrides")
    endif()
    execute_process(COMMAND git -C "${cota_repo}" rev-parse HEAD
        OUTPUT_VARIABLE cota_commit OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE cota_git_rc)
    execute_process(COMMAND git -C "${cota_repo}" status --porcelain=v1 --untracked-files=all
        OUTPUT_VARIABLE cota_status OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE cota_status_rc)
    if(NOT cota_git_rc EQUAL 0 OR NOT cota_status_rc EQUAL 0 OR cota_status OR
       NOT cota_commit STREQUAL "$ENV{COMPANION_S3_RELEASE_COMMIT}" OR
       NOT "$ENV{COMPANION_S3_RELEASE_COUNTER}" MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "Release identity requires exact clean source and counter")
    endif()
    string(SUBSTRING "${cota_commit}" 0 12 cota_short_commit)
    set(cota_expected_version "s3-cota-c$ENV{COMPANION_S3_RELEASE_COUNTER}-g${cota_short_commit}")
    string(LENGTH "${cota_expected_version}" cota_version_length)
    if(NOT cota_expected_version STREQUAL "$ENV{COMPANION_S3_RELEASE_VERSION}" OR cota_version_length GREATER 31)
        message(FATAL_ERROR "Release descriptor does not match clean commit and counter")
    endif()
    set(PROJECT_VER "${cota_expected_version}")
else()
    execute_process(COMMAND git -C "${COMPANION_S3_REPOSITORY}" describe --always --tags
        OUTPUT_VARIABLE PROJECT_VER ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT PROJECT_VER)
        set(PROJECT_VER "unknown")
    endif()
    execute_process(COMMAND git -C "${COMPANION_S3_REPOSITORY}" diff --ignore-cr-at-eol --quiet
        RESULT_VARIABLE cota_worktree_diff ERROR_QUIET)
    execute_process(COMMAND git -C "${COMPANION_S3_REPOSITORY}" diff --cached --ignore-cr-at-eol --quiet
        RESULT_VARIABLE cota_index_diff ERROR_QUIET)
    if(NOT cota_worktree_diff EQUAL 0 OR NOT cota_index_diff EQUAL 0)
        string(APPEND PROJECT_VER "-dirty")
    endif()
endif()
