#ifndef COMPANION_S3_ONLINE_AI_ENDPOINT_H
#define COMPANION_S3_ONLINE_AI_ENDPOINT_H

#include <stdbool.h>
#include <stddef.h>

/* The configured URL is a base URL. The provider owns the path suffix. */
bool companion_s3_online_ai_endpoint_join(const char *base_url, const char *path, char *output,
                                          size_t output_capacity);

#endif
