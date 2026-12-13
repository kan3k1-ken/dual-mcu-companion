idf_component_register(
    SRCS vendor/cborparser.c vendor/cborparser_dup_string.c vendor/cborvalidation.c
         vendor/cborencoder.c vendor/cborencoder_close_container_checked.c
    INCLUDE_DIRS vendor)
target_compile_definitions(${COMPONENT_LIB} PRIVATE CBOR_PARSER_MAX_RECURSIONS=8)
