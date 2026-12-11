/* SPDX-License-Identifier: MIT */
/* Capability manifest: the tools the agent may call, and the argument schema check
 * (docs/SPEC.md, "Capability manifest"). Portable C11, no QNX headers. */
#ifndef AG_MANIFEST_H
#define AG_MANIFEST_H

#include <stddef.h>
#include "cJSON.h"

#define AG_MANIFEST_MAX_TOOLS 16
#define AG_MANIFEST_FILE_MAX  (64 * 1024)

typedef enum { AG_ACT_TELEMETRY, AG_ACT_DRIVE, AG_ACT_ESTOP, AG_ACT_DENY } ag_action_t;

typedef struct {
    char        name[48];
    char        description[256];
    ag_action_t action;
    char        path[96];       /* backend path, may be empty */
    cJSON      *params;         /* schema object, owned by the manifest */
} ag_tool_t;

typedef struct {
    ag_tool_t tools[AG_MANIFEST_MAX_TOOLS];
    size_t    n;
    cJSON    *root;             /* owns every cJSON in tools[] */
} ag_manifest_t;

/* Both loaders return 0 on success, -1 on failure with a message in err (may be NULL).
 * On failure the manifest is empty and needs no free. A duplicate tool name, an unknown
 * action, an unsupported schema keyword or a bad pattern rejects the whole manifest. */
int  manifest_load_string(ag_manifest_t *m, const char *json, char *err, size_t errsz);
int  manifest_load_file(ag_manifest_t *m, const char *path, char *err, size_t errsz);
void manifest_free(ag_manifest_t *m);

/* Returns the tool called name, or NULL when the manifest does not list it. */
const ag_tool_t *manifest_find(const ag_manifest_t *m, const char *name);

/* Checks args (NULL counts as an empty object) against the tool schema.
 * Returns 0 when valid, -1 with the reason in err (may be NULL). */
int  manifest_validate(const ag_tool_t *t, const cJSON *args, char *err, size_t errsz);

#endif
