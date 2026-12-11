/* SPDX-License-Identifier: MIT */
#include "manifest.h"

#include <math.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(char *err, size_t errsz, const char *fmt, const char *a, const char *b)
{
    if (err && errsz) snprintf(err, errsz, fmt, a, b);
    return -1;
}

static int copy_str(char *dst, size_t cap, const cJSON *item)
{
    if (!cJSON_IsString(item) || strlen(item->valuestring) >= cap) return -1;
    strcpy(dst, item->valuestring);
    return 0;
}

static int has_only(const cJSON *obj, const char *const *allowed)
{
    for (const cJSON *k = obj->child; k; k = k->next) {
        int ok = 0;
        for (int i = 0; allowed[i]; i++)
            if (k->string && strcmp(k->string, allowed[i]) == 0) ok = 1;
        if (!ok) return 0;
    }
    return 1;
}

static int pattern_ok(const char *pat)
{
    regex_t re;
    int rc = regcomp(&re, pat, REG_EXTENDED | REG_NOSUB); /* verify on QNX */
    if (rc == 0) regfree(&re);
    return rc == 0;
}

/* Checks one property schema: keywords must belong to the subset and fit the type. */
static int check_prop_schema(const char *tool, const cJSON *p, char *err, size_t errsz)
{
    static const char *const kw[] = { "type", "minimum", "maximum", "maxLength", "enum", "pattern", NULL };
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(p, "type");
    if (!cJSON_IsObject(p) || !has_only(p, kw) || !cJSON_IsString(type))
        return fail(err, errsz, "tool %s: bad property schema%s", tool, "");
    int num = strcmp(type->valuestring, "number") == 0 || strcmp(type->valuestring, "integer") == 0;
    int str = strcmp(type->valuestring, "string") == 0;
    if (!num && !str) return fail(err, errsz, "tool %s: unsupported type %s", tool, type->valuestring);
    if ((cJSON_GetObjectItemCaseSensitive(p, "minimum") || cJSON_GetObjectItemCaseSensitive(p, "maximum")) && !num)
        return fail(err, errsz, "tool %s: minimum/maximum need a number type%s", tool, "");
    if ((cJSON_GetObjectItemCaseSensitive(p, "maxLength") || cJSON_GetObjectItemCaseSensitive(p, "pattern") ||
         cJSON_GetObjectItemCaseSensitive(p, "enum")) && !str)
        return fail(err, errsz, "tool %s: maxLength/pattern/enum need type string%s", tool, "");
    const cJSON *mn = cJSON_GetObjectItemCaseSensitive(p, "minimum"), *mx = cJSON_GetObjectItemCaseSensitive(p, "maximum");
    const cJSON *ml = cJSON_GetObjectItemCaseSensitive(p, "maxLength"), *pt = cJSON_GetObjectItemCaseSensitive(p, "pattern");
    const cJSON *en = cJSON_GetObjectItemCaseSensitive(p, "enum");
    if ((mn && !cJSON_IsNumber(mn)) || (mx && !cJSON_IsNumber(mx)) || (ml && !cJSON_IsNumber(ml)) ||
        (pt && !cJSON_IsString(pt)))
        return fail(err, errsz, "tool %s: keyword has the wrong JSON type%s", tool, "");
    if (en) {
        if (!cJSON_IsArray(en)) return fail(err, errsz, "tool %s: enum must be an array%s", tool, "");
        for (const cJSON *e = en->child; e; e = e->next)
            if (!cJSON_IsString(e)) return fail(err, errsz, "tool %s: enum holds a non-string%s", tool, "");
    }
    if (pt && !pattern_ok(pt->valuestring))
        return fail(err, errsz, "tool %s: pattern is not a valid ERE%s", tool, "");
    return 0;
}

static int check_params_schema(const char *tool, const cJSON *s, char *err, size_t errsz)
{
    static const char *const kw[] = { "type", "properties", "required", "additionalProperties", NULL };
    if (!s) return 0;
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(s, "type");
    const cJSON *props = cJSON_GetObjectItemCaseSensitive(s, "properties");
    const cJSON *req = cJSON_GetObjectItemCaseSensitive(s, "required");
    const cJSON *ap = cJSON_GetObjectItemCaseSensitive(s, "additionalProperties");
    if (!cJSON_IsObject(s) || !has_only(s, kw) || !cJSON_IsString(type) ||
        strcmp(type->valuestring, "object") != 0)
        return fail(err, errsz, "tool %s: parameters must be a type object schema%s", tool, "");
    if (props && !cJSON_IsObject(props))
        return fail(err, errsz, "tool %s: properties must be an object%s", tool, "");
    if (ap && !cJSON_IsFalse(ap))
        return fail(err, errsz, "tool %s: additionalProperties must be false%s", tool, "");
    if (props)
        for (const cJSON *p = props->child; p; p = p->next)
            if (check_prop_schema(tool, p, err, errsz) != 0) return -1;
    if (req) {
        if (!cJSON_IsArray(req)) return fail(err, errsz, "tool %s: required must be an array%s", tool, "");
        for (const cJSON *r = req->child; r; r = r->next)
            if (!cJSON_IsString(r) || !props || !cJSON_GetObjectItemCaseSensitive(props, r->valuestring))
                return fail(err, errsz, "tool %s: required names an unknown property%s", tool, "");
    }
    return 0;
}

static int parse_action(const cJSON *item, ag_action_t *out)
{
    static const struct { const char *n; ag_action_t a; } tab[] = {
        { "telemetry", AG_ACT_TELEMETRY }, { "drive", AG_ACT_DRIVE },
        { "estop", AG_ACT_ESTOP }, { "deny", AG_ACT_DENY } };
    if (!cJSON_IsString(item)) return -1;
    for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (strcmp(item->valuestring, tab[i].n) == 0) { *out = tab[i].a; return 0; }
    return -1;
}

void manifest_free(ag_manifest_t *m)
{
    cJSON_Delete(m->root);
    memset(m, 0, sizeof *m);
}

int manifest_load_string(ag_manifest_t *m, const char *json, char *err, size_t errsz)
{
    memset(m, 0, sizeof *m);
    m->root = cJSON_ParseWithOpts(json, NULL, 1);   /* 1: nothing may follow the document */
    const cJSON *tools = m->root ? cJSON_GetObjectItemCaseSensitive(m->root, "tools") : NULL;
    if (!cJSON_IsArray(tools)) { manifest_free(m); return fail(err, errsz, "manifest: no tools array%s%s", "", ""); }
    for (const cJSON *t = tools->child; t; t = t->next) {
        if (m->n >= AG_MANIFEST_MAX_TOOLS) { manifest_free(m); return fail(err, errsz, "manifest: too many tools%s%s", "", ""); }
        ag_tool_t *o = &m->tools[m->n];
        if (!cJSON_IsObject(t) || copy_str(o->name, sizeof o->name, cJSON_GetObjectItemCaseSensitive(t, "name")) != 0 ||
            o->name[0] == '\0') {
            manifest_free(m); return fail(err, errsz, "manifest: tool %s has no valid name%s", "#", "");
        }
        if (manifest_find(m, o->name)) {
            char nm[48]; snprintf(nm, sizeof nm, "%s", o->name);
            manifest_free(m); return fail(err, errsz, "manifest: duplicate tool %s%s", nm, "");
        }
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(t, "description"), *p = cJSON_GetObjectItemCaseSensitive(t, "path");
        if ((d && copy_str(o->description, sizeof o->description, d) != 0) ||
            (p && copy_str(o->path, sizeof o->path, p) != 0) || parse_action(cJSON_GetObjectItemCaseSensitive(t, "action"), &o->action) != 0) {
            char nm[48]; snprintf(nm, sizeof nm, "%s", o->name);
            manifest_free(m); return fail(err, errsz, "manifest: tool %s has a bad action, description or path%s", nm, "");
        }
        o->params = cJSON_GetObjectItemCaseSensitive(t, "parameters");
        if (check_params_schema(o->name, o->params, err, errsz) != 0) { manifest_free(m); return -1; }
        m->n++;
    }
    if (m->n == 0) { manifest_free(m); return fail(err, errsz, "manifest: no tools%s%s", "", ""); }
    return 0;
}

int manifest_load_file(ag_manifest_t *m, const char *path, char *err, size_t errsz)
{
    memset(m, 0, sizeof *m);
    char *buf = malloc(AG_MANIFEST_FILE_MAX + 1);
    if (!buf) return fail(err, errsz, "manifest: out of memory%s%s", "", "");
    FILE *f = fopen(path, "rb");
    if (!f) { free(buf); return fail(err, errsz, "manifest: cannot open %s%s", path, ""); }
    size_t n = fread(buf, 1, AG_MANIFEST_FILE_MAX + 1, f);
    int bad = ferror(f) || n > AG_MANIFEST_FILE_MAX;
    fclose(f);
    if (bad) { free(buf); return fail(err, errsz, "manifest: cannot read %s (error or over 64 KiB)%s", path, ""); }
    buf[n] = '\0';
    if (strlen(buf) != n) { free(buf); return fail(err, errsz, "manifest: NUL byte in %s%s", path, ""); }
    int rc = manifest_load_string(m, buf, err, errsz);
    free(buf);
    return rc;
}

const ag_tool_t *manifest_find(const ag_manifest_t *m, const char *name)
{
    if (!name) return NULL;
    for (size_t i = 0; i < m->n; i++)
        if (strcmp(m->tools[i].name, name) == 0) return &m->tools[i];
    return NULL;
}

static int check_value(const char *key, const cJSON *p, const cJSON *v, char *err, size_t errsz)
{
    const char *type = cJSON_GetObjectItemCaseSensitive(p, "type")->valuestring;
    if (strcmp(type, "string") == 0) {
        if (!cJSON_IsString(v)) return fail(err, errsz, "%s must be a string%s", key, "");
        const cJSON *ml = cJSON_GetObjectItemCaseSensitive(p, "maxLength"), *en = cJSON_GetObjectItemCaseSensitive(p, "enum");
        const cJSON *pt = cJSON_GetObjectItemCaseSensitive(p, "pattern");
        if (ml && (double)strlen(v->valuestring) > ml->valuedouble)
            return fail(err, errsz, "%s is longer than maxLength%s", key, "");
        if (en) {
            int hit = 0;
            for (const cJSON *e = en->child; e; e = e->next)
                if (strcmp(e->valuestring, v->valuestring) == 0) hit = 1;
            if (!hit) return fail(err, errsz, "%s is not in the enum%s", key, "");
        }
        if (pt) {
            regex_t re;
            if (regcomp(&re, pt->valuestring, REG_EXTENDED | REG_NOSUB) != 0) /* verify on QNX */
                return fail(err, errsz, "%s: pattern does not compile%s", key, "");
            int rc = regexec(&re, v->valuestring, 0, NULL, 0); /* verify on QNX */
            regfree(&re);
            if (rc != 0) return fail(err, errsz, "%s does not match the pattern%s", key, "");
        }
        return 0;
    }
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble))
        return fail(err, errsz, "%s must be a number%s", key, "");
    if (strcmp(type, "integer") == 0 && v->valuedouble != floor(v->valuedouble))
        return fail(err, errsz, "%s must be an integer%s", key, "");
    const cJSON *mn = cJSON_GetObjectItemCaseSensitive(p, "minimum"), *mx = cJSON_GetObjectItemCaseSensitive(p, "maximum");
    if (mn && v->valuedouble < mn->valuedouble) return fail(err, errsz, "%s is below minimum%s", key, "");
    if (mx && v->valuedouble > mx->valuedouble) return fail(err, errsz, "%s is above maximum%s", key, "");
    return 0;
}

int manifest_validate(const ag_tool_t *t, const cJSON *args, char *err, size_t errsz)
{
    const cJSON *props = t->params ? cJSON_GetObjectItemCaseSensitive(t->params, "properties") : NULL;
    const cJSON *req = t->params ? cJSON_GetObjectItemCaseSensitive(t->params, "required") : NULL;
    if (args && !cJSON_IsObject(args)) return fail(err, errsz, "arguments must be an object%s%s", "", "");
    if (args)
        for (const cJSON *a = args->child; a; a = a->next) {
            const cJSON *p = props ? cJSON_GetObjectItemCaseSensitive(props, a->string) : NULL;
            if (!p) return fail(err, errsz, "unknown argument %s%s", a->string, "");
            if (check_value(a->string, p, a, err, errsz) != 0) return -1;
        }
    if (req)
        for (const cJSON *r = req->child; r; r = r->next)
            if (!args || !cJSON_GetObjectItemCaseSensitive(args, r->valuestring))
                return fail(err, errsz, "missing required argument %s%s", r->valuestring, "");
    return 0;
}
