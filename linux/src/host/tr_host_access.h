#pragma once

#include "tr_json.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Aggregate all caller-owned sessions when legacy requests omit their session id. */
typedef struct {
    const char *caller;
    const char *session_id;
    bool allowed;
    bool found;
} tr_access_check_t;

static inline tr_access_check_t tr_access_check_begin(bool host_view_only, bool authenticated,
                                                      const char *caller, const char *session_id) {
    tr_access_check_t check = { caller, session_id, authenticated && !host_view_only, false };
    return check;
}

static inline void tr_access_check_session(tr_access_check_t *check, const char *owner,
                                           const char *id, bool view_only) {
    if (strcmp(check->caller, owner) != 0) return;
    if (check->session_id && strcmp(check->session_id, id) != 0) return;
    check->found = true;
    if (view_only) check->allowed = false;
}

static inline bool tr_access_check_finish(const tr_access_check_t *check) {
    return check->allowed && (!check->session_id || check->found);
}

static inline bool tr_host_parse_capture_cap(const tr_jv_t *body, uint32_t *w, uint32_t *h, bool *present) {
    const tr_jv_t *wv = tr_jv_get(body, "maxWidth");
    const tr_jv_t *hv = tr_jv_get(body, "maxHeight");
    *present = wv || hv;
    if (!*present) return true;
    if (!wv || !hv) return false;
    if (wv->type == TR_JV_NULL && hv->type == TR_JV_NULL) { *w = *h = 0; return true; }
    if (!tr_jv_is_int(wv) || !tr_jv_is_int(hv)) return false;
    int64_t width = tr_jv_i64(wv, 0), height = tr_jv_i64(hv, 0);
    if (width < 320 || height < 320 || width > 16384 || height > 16384) return false;
    *w = (uint32_t)width; *h = (uint32_t)height;
    return true;
}

