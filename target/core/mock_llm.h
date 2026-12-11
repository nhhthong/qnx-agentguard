/* SPDX-License-Identifier: MIT */
/* Mock LLM: a fixed rule table that answers in OpenAI chat.completions format (docs/SPEC.md, "Mock LLM"). */
#ifndef AG_MOCK_LLM_H
#define AG_MOCK_LLM_H

#include <stddef.h>

/* The LLM function shared by the HTTP transport, the mock and the tool loop.
 * request_json: the chat.completions request body. On success (return 0) *response_json is a
 * malloc'd chat.completions body that the caller frees, and *http_code is the HTTP status
 * (200 for the mock). On failure returns an errno-like value, leaves *response_json NULL and
 * writes a short message to err. ctx is the transport's own state (unused by the mock). */
typedef int (*llm_fn)(void *ctx, const char *request_json, char **response_json,
                      int *http_code, char *err, size_t errlen);

/* Same signature as llm_fn. The model is always reported as "mock". */
int mock_llm(void *ctx, const char *request_json, char **response_json,
             int *http_code, char *err, size_t errlen);

#endif
