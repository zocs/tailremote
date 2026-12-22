#include "tr_host_internal.h"
#include "tr_settings.h"
#include "tr_wayland_dnd.h"
#include "tr_tailscale_proxy_peer.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TR_AUTH_MAX_FAILS            5
#define TR_AUTH_WINDOW_MS            60000ULL

static bool is_loopback_ip(const char *ip) {
    return ip && (strcmp(ip, "127.0.0.1") == 0 || strcmp(ip, "::1") == 0);
}

static bool extract_xff_last_ip(const tailhttp_req_t *req, char *out, size_t cap) {
    if (!req || !out || cap == 0) return false;
    const char *xff = tailhttp_header(req, "X-Forwarded-For");
    if (!xff || !xff[0]) return false;
    const char *last = strrchr(xff, ',');
    const char *p = last ? last + 1 : xff;
    while (*p == ' ' || *p == '\t') p++;
    snprintf(out, cap, "%s", p);
    size_t l = strlen(out);
    while (l > 0 && (out[l - 1] == ' ' || out[l - 1] == '\t')) out[--l] = '\0';
    return out[0] != '\0';
}

void tr_host_get_caller_ip(const tr_host_t *host, const tailhttp_req_t *req, bool is_direct_req,
                           char *out, size_t cap) {
    if (!is_direct_req && !host->cfg.direct_mode) {
        if (extract_xff_last_ip(req, out, cap)) {
            return;
        }
    }
    snprintf(out, cap, "%s", req->peer_ip);
}

bool tr_host_is_local_request(const tr_host_t *host, const tailhttp_req_t *req, bool is_direct_req) {
    if (!host || !req || is_direct_req || host->cfg.direct_mode) return false;
    if (!is_loopback_ip(req->peer_ip)) return false;
    if (tailhttp_header(req, "X-Forwarded-For") != NULL) return false;
    const char *host_hdr = tailhttp_header(req, "Host");
    if (!host_hdr || !host_hdr[0]) return false;
    uint16_t bound_port = host->http ? tailhttp_port(host->http) : host->cfg.port;
    char expected_host[64];
    snprintf(expected_host, sizeof(expected_host), "127.0.0.1:%u", (unsigned)bound_port);
    if (strcmp(host_hdr, expected_host) != 0) return false;
    const char *local_hdr = tailhttp_header(req, TR_LOCAL_KEY_HEADER);
    if (!local_hdr || !local_hdr[0] || !host->local_key[0]) return false;
    return tailhttp_const_time_eq(local_hdr, host->local_key);
}

void tr_host_get_caller_owner(const tr_host_t *host, const tailhttp_req_t *req, bool direct,
                               char *out, size_t cap) {
    if (direct) {
        out[0] = '\0';
        (void)tailhttp_cookie(req, "tr_auth", out, cap);
    } else {
        tr_host_get_caller_ip(host, req, direct, out, cap);
    }
}

bool tr_host_request_can_control(tr_host_t *host, const tailhttp_req_t *req, bool direct, bool local) {
    if (local) return true;
    char owner[65];
    tr_host_get_caller_owner(host, req, direct, owner, sizeof(owner));
    const char *sid = tailhttp_header(req, "X-TailRemote-Session");
    pthread_mutex_lock(&host->mu);
    bool authenticated = !direct;
    if (direct) {
        for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i)
            if (host->auth_cookies[i][0] && host->auth_cookie_expires_ms[i] > tr_host_now_ms() &&
                tailhttp_const_time_eq(owner, host->auth_cookies[i])) authenticated = true;
    }
    tr_access_check_t check = tr_access_check_begin(host->view_only, authenticated, owner, sid);
    for (int i = 0; i < TR_MAX_SESSIONS; ++i) {
        tr_session_t *s = host->sessions[i];
        if (s) tr_access_check_session(&check, s->owner, s->id, atomic_load(&s->view_only));
    }
    bool allowed = tr_access_check_finish(&check);
    pthread_mutex_unlock(&host->mu);
    return allowed;
}

static bool mint_auth_cookie(tr_host_t *host, const tailhttp_req_t *req,
                             const char *expected_token, bool custom_mode, char cookie[65]) {
    if (!tr_host_generate_random_hex(cookie, 32)) return false;
    char existing[65] = {0};
    (void)tailhttp_cookie(req, "tr_auth", existing, sizeof(existing));
    bool stored = false;
    uint64_t now = tr_host_now_ms();
    pthread_mutex_lock(&host->mu);
    if (custom_mode == host->token_is_custom && tailhttp_const_time_eq(expected_token, host->direct_token)) {
        for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
            if (host->auth_cookie_expires_ms[i] > now && host->auth_cookies[i][0] &&
                tailhttp_const_time_eq(existing, host->auth_cookies[i])) {
                memcpy(cookie, existing, 65);
                stored = true;
                break;
            }
        }
        if (!stored) for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
            if (!host->auth_cookies[i][0] || host->auth_cookie_expires_ms[i] <= now) {
                memcpy(host->auth_cookies[i], cookie, 65);
                host->auth_cookie_expires_ms[i] = now + 86400000ULL;
                stored = true;
                break;
            }
        }
    }
    pthread_mutex_unlock(&host->mu);
    return stored;
}

static void handle_sharing(tr_host_t *host, tailhttp_conn_t *conn, const tailhttp_req_t *req) {
    tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
    const tr_jv_t *value = tr_jv_get(body, "viewOnly");
    if (!tr_jv_is_bool(value)) {
        tr_json_free(body);
        tailhttp_send_error(conn, 400, "viewOnly must be a boolean", NULL, false);
        return;
    }
    bool view_only = tr_jv_bool(value, false);
    tr_json_free(body);
    pthread_mutex_lock(&host->access_mu);
    if (!tr_settings_save_view_only(view_only)) {
        pthread_mutex_unlock(&host->access_mu);
        tailhttp_send_error(conn, 500, "Failed to persist sharing policy", NULL, false);
        return;
    }
    pthread_mutex_lock(&host->mu);
    host->view_only = view_only;
    for (int i = 0; i < TR_MAX_SESSIONS; ++i)
        if (host->sessions[i]) tr_host_set_session_access_locked(host->sessions[i], view_only);
    if (view_only) {
        if (host->input) tr_input_release_all(host->input);
        tr_wayland_dnd_cancel_pending();
    }
    pthread_mutex_unlock(&host->mu);
    pthread_mutex_unlock(&host->access_mu);
    const char *response = view_only ? "{\"viewOnly\":true}" : "{\"viewOnly\":false}";
    tailhttp_send_json(conn, 200, response, strlen(response), NULL);
}

static bool is_tailnet_ip(const char *ip) {
    if (!ip || !ip[0]) return false;
    struct in_addr v4;
    if (inet_pton(AF_INET, ip, &v4) == 1) {
        uint32_t addr = ntohl(v4.s_addr);
        return (addr & 0xFFC00000u) == 0x64400000u;
    }
    struct in6_addr v6;
    if (inet_pton(AF_INET6, ip, &v6) == 1) {
        return v6.s6_addr[0] == 0xfd && v6.s6_addr[1] == 0x7a &&
               v6.s6_addr[2] == 0x11 && v6.s6_addr[3] == 0x5c &&
               v6.s6_addr[4] == 0xa1 && v6.s6_addr[5] == 0xe0;
    }
    return false;
}

static int auth_rate_limit_retry_after(tr_host_t *host, const char *ip) {
    uint64_t now = tr_host_now_ms();
    int retry_after = 0;
    pthread_mutex_lock(&host->mu);
    for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
        if (host->auth_fails[i].ip[0] && strcmp(host->auth_fails[i].ip, ip) == 0) {
            if (now - host->auth_fails[i].window_start_ms >= TR_AUTH_WINDOW_MS) {
                host->auth_fails[i].ip[0] = '\0';
                host->auth_fails[i].fails = 0;
            } else if (host->auth_fails[i].fails >= TR_AUTH_MAX_FAILS) {
                uint64_t elapsed = now - host->auth_fails[i].window_start_ms;
                uint64_t rem = (elapsed < TR_AUTH_WINDOW_MS) ? (TR_AUTH_WINDOW_MS - elapsed) : 1000ULL;
                retry_after = (int)((rem + 999ULL) / 1000ULL);
            }
            break;
        }
    }
    pthread_mutex_unlock(&host->mu);
    if (retry_after > 60) retry_after = 60;
    return retry_after;
}

#define TR_CLEAR_AUTH_COOKIE_HDR "Set-Cookie: tr_auth=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0\r\n"

static void auth_send_rate_limited(tailhttp_conn_t *conn, int retry_after, bool clear_cookie) {
    if (retry_after < 1) retry_after = 1;
    char extra[160];
    snprintf(extra, sizeof(extra), "Retry-After: %d\r\n%s",
             retry_after, clear_cookie ? TR_CLEAR_AUTH_COOKIE_HDR : "");
    static const char body[] =
        "{\"error\":\"Too many failed attempts. Try again in a minute.\",\"authRequired\":true}";
    tailhttp_send_json(conn, 429, body, sizeof(body) - 1, extra);
}

static void auth_record_failure(tr_host_t *host, const char *ip) {
    uint64_t now = tr_host_now_ms();
    pthread_mutex_lock(&host->mu);
    int slot = -1;
    int oldest_slot = 0;
    uint64_t oldest_ms = UINT64_MAX;
    for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
        auth_fail_entry_t *cur = &host->auth_fails[i];
        if (cur->ip[0] && strcmp(cur->ip, ip) == 0) {
            slot = i;
            break;
        }
        if (!cur->ip[0] || now - cur->window_start_ms >= TR_AUTH_WINDOW_MS) {
            if (slot < 0) slot = i;
        } else if (cur->window_start_ms < oldest_ms) {
            oldest_ms = cur->window_start_ms;
            oldest_slot = i;
        }
    }
    if (slot < 0) slot = oldest_slot;
    auth_fail_entry_t *e = &host->auth_fails[slot];
    if (strcmp(e->ip, ip) != 0 || now - e->window_start_ms >= TR_AUTH_WINDOW_MS) {
        snprintf(e->ip, sizeof(e->ip), "%s", ip);
        e->fails = 1;
        e->window_start_ms = now;
    } else {
        e->fails++;
    }
    pthread_mutex_unlock(&host->mu);
}

static void auth_clear_failures(tr_host_t *host, const char *ip) {
    pthread_mutex_lock(&host->mu);
    for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
        if (host->auth_fails[i].ip[0] && strcmp(host->auth_fails[i].ip, ip) == 0) {
            host->auth_fails[i].ip[0] = '\0';
            host->auth_fails[i].fails = 0;
            break;
        }
    }
    pthread_mutex_unlock(&host->mu);
}

static void auth_clear_all_failures_locked(tr_host_t *host) {
    memset(host->auth_fails, 0, sizeof(host->auth_fails));
}

static bool host_is_streaming(const tailhttp_req_t *req, void *userdata) {
    (void)userdata;
    return strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/files/upload") == 0;
}

static void host_on_direct_request(tailhttp_conn_t *conn, const tailhttp_req_t *req, void *userdata);

tailhttp_server_t *tr_host_start_direct_listener(tr_host_t *host, uint16_t port) {
    tailhttp_config_t dcfg;
    memset(&dcfg, 0, sizeof(dcfg));
    dcfg.bind_addr = "0.0.0.0";
    dcfg.port = port;
    dcfg.on_request = host_on_direct_request;
    dcfg.is_streaming = host_is_streaming;
    dcfg.userdata = host;
    tailhttp_server_t *srv = tailhttp_create(&dcfg);
    if (srv && tailhttp_start(srv) == 0) {
        return srv;
    }
    if (srv) tailhttp_destroy(srv);
    return NULL;
}

static void handle_direct_control(tr_host_t *host, tailhttp_conn_t *conn, const tailhttp_req_t *req) {
    tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
    const tr_jv_t *en_val = tr_jv_get(body, "enabled");
    const tr_jv_t *port_val = tr_jv_get(body, "port");
    bool want_rotate = tr_jv_bool(tr_jv_get(body, "rotate"), false) ||
                       tr_jv_bool(tr_jv_get(body, "rotateToken"), false);
    bool has_enabled = (en_val != NULL);
    bool want_enabled = has_enabled ? tr_jv_bool(en_val, false) : false;
    bool has_port = (port_val != NULL);
    uint16_t main_port = host->http ? tailhttp_port(host->http) : host->cfg.port;
    uint16_t parsed_port = 0;
    bool port_ok = !has_port || tr_settings_parse_direct_port_jv(port_val, main_port, &parsed_port);
    const tr_jv_t *token_value = tr_jv_get(body, "token");
    const char *custom = tr_jv_str(token_value, NULL);
    bool has_token = token_value != NULL;
    const tr_jv_t *weak_value = tr_jv_get(body, "allowWeakToken");
    bool has_weak = weak_value != NULL;
    bool requested_weak = tr_jv_bool(weak_value, false);
    char custom_token[65] = {0};
    bool token_ok = !has_token || (custom && token_value->u.str.len == strlen(custom) && tr_settings_is_valid_token(custom, true) && !want_rotate);
    if (token_ok && custom) snprintf(custom_token, sizeof(custom_token), "%s", custom);
    bool body_ok = tr_jv_is_obj(body) && (!has_enabled || tr_jv_is_bool(en_val)) && (!has_weak || tr_jv_is_bool(weak_value));
    tr_json_free(body);
    if (!body_ok || !token_ok) {
        tailhttp_send_error(conn, 400, "Supply a boolean allowWeakToken and a valid token; choose token or rotateToken", NULL, false);
        return;
    }

    if (!port_ok) {
        tailhttp_send_error(conn, 400,
                            "Port must be between 1024 and 65535 (excluding 7443 and 17581).",
                            NULL, false);
        return;
    }

    pthread_mutex_lock(&host->direct_ctrl_mu);

    pthread_mutex_lock(&host->mu);
    bool direct_mode = host->cfg.direct_mode;
    bool was_enabled = (host->direct_http != NULL);
    uint16_t prev_port = host->direct_port ? host->direct_port : TR_DIRECT_DEFAULT_PORT;
    char cand_tok[65];
    snprintf(cand_tok, sizeof(cand_tok), "%s", host->direct_token);
    bool allow_weak = has_weak ? requested_weak : host->allow_weak_token;
    bool custom_mode = has_token ? true : want_rotate ? false : host->token_is_custom;
    bool mode_changed = custom_mode != host->token_is_custom;
    pthread_mutex_unlock(&host->mu);

    bool token_changed = has_token && strcmp(cand_tok, custom_token) != 0;
    if (has_token) snprintf(cand_tok, sizeof(cand_tok), "%s", custom_token);
    if (!want_rotate && !tr_settings_token_policy_valid(cand_tok, custom_mode, allow_weak)) {
        pthread_mutex_unlock(&host->direct_ctrl_mu);
        tailhttp_send_error(conn, 400, "Token requires at least 8 characters, or enable Allow weak password for at least 4; replace or rotate a short token before disabling", NULL, false);
        return;
    }
    if (want_rotate) {
        if (tr_host_generate_direct_token(cand_tok, sizeof(cand_tok)) != 0) {
            pthread_mutex_unlock(&host->direct_ctrl_mu);
            tailhttp_send_error(conn, 500, "Failed to generate Direct Network token.", NULL, false);
            return;
        }
    }

    uint16_t target_port = has_port ? parsed_port : prev_port;
    bool port_changed = has_port && (target_port != prev_port);
    bool next_enabled = direct_mode ? true : (has_enabled ? want_enabled : was_enabled);
    bool need_start = !direct_mode && next_enabled && (!was_enabled || port_changed);

    tailhttp_server_t *new_srv = NULL;
    if (need_start) {
        new_srv = tr_host_start_direct_listener(host, target_port);
        if (!new_srv) {
            pthread_mutex_lock(&host->mu);
            snprintf(host->direct_error, sizeof(host->direct_error),
                     "Failed to bind Direct Network port %u.", (unsigned)target_port);
            pthread_mutex_unlock(&host->mu);
            pthread_mutex_unlock(&host->direct_ctrl_mu);
            char emsg[128];
            snprintf(emsg, sizeof(emsg), "Failed to bind Direct Network port %u.", (unsigned)target_port);
            tailhttp_send_error(conn, 500, emsg, NULL, false);
            return;
        }
        target_port = tailhttp_port(new_srv);
    }

    if (!direct_mode) {
        tr_direct_settings_t ds;
        memset(&ds, 0, sizeof(ds));
        ds.enabled = next_enabled;
        ds.port = target_port;
        snprintf(ds.token, sizeof(ds.token), "%s", cand_tok);
        ds.allow_weak_token = allow_weak;
        ds.token_is_custom = custom_mode;
        if (!tr_settings_save_direct(&ds)) {
            if (new_srv) {
                tailhttp_stop(new_srv);
                tailhttp_destroy(new_srv);
            }
            pthread_mutex_unlock(&host->direct_ctrl_mu);
            tailhttp_send_error(conn, 500, "Failed to persist Direct Network settings.", NULL, false);
            return;
        }
    }

    tailhttp_server_t *to_stop = NULL;
    tr_session_t *to_close[TR_MAX_SESSIONS];
    int close_count = 0;
    bool need_wake = false;

    pthread_mutex_lock(&host->mu);
    snprintf(host->direct_token, sizeof(host->direct_token), "%s", cand_tok);
    host->allow_weak_token = allow_weak;
    host->token_is_custom = custom_mode;
    if (!direct_mode) {
        if (new_srv) {
            to_stop = host->direct_http;
            host->direct_http = new_srv;
        } else if (!next_enabled && host->direct_http) {
            to_stop = host->direct_http;
            host->direct_http = NULL;
        }
        host->direct_port = target_port;
        host->direct_want_enabled = next_enabled;
        host->direct_error[0] = '\0';
    }
    if (want_rotate || token_changed || mode_changed || port_changed || (has_enabled && !want_enabled)) {
        auth_clear_all_failures_locked(host);
        host->direct_auth_gen++;
        memset(host->auth_cookies, 0, sizeof(host->auth_cookies));
        memset(host->auth_cookie_expires_ms, 0, sizeof(host->auth_cookie_expires_ms));
        for (int i = 0; i < TR_MAX_SESSIONS; ++i) {
            tr_session_t *s = host->sessions[i];
            if (s && s->direct) {
                tr_host_detach_session_locked(host, s);
                to_close[close_count++] = s;
            }
        }
        if (close_count > 0) {
            tr_host_refresh_idle_inhibit_locked(host);
            need_wake = tr_host_update_idle_state_locked(host);
        }
    }
    bool enabled = direct_mode || (host->direct_http != NULL);
    uint16_t port = direct_mode
                        ? (host->http ? tailhttp_port(host->http) : host->cfg.port)
                        : (host->direct_port ? host->direct_port : TR_DIRECT_DEFAULT_PORT);
    pthread_mutex_unlock(&host->mu);

    pthread_mutex_unlock(&host->direct_ctrl_mu);

    tr_host_sync_direct_mdns(host);

    if (close_count > 0) {
        tr_host_sync_sleep_inhibit(host);
    }
    for (int i = 0; i < close_count; ++i) {
        tr_host_teardown_session_resources(to_close[i]);
    }
    if (need_wake) tr_host_wake_reaper(host);
    if (to_stop) {
        tailhttp_stop(to_stop);
        tailhttp_destroy(to_stop);
    }

    tr_jb_t jb;
    tr_jb_init(&jb, 192);
    tr_jb_obj_begin(&jb);
    tr_jb_kv_bool(&jb, "enabled", enabled);
    tr_jb_kv_uint(&jb, "port", port);
    tr_jb_kv_str(&jb, "token", cand_tok);
    tr_jb_kv_bool(&jb, "allowWeakToken", allow_weak);
    tr_jb_kv_bool(&jb, "tokenIsCustom", custom_mode);
    tr_jb_obj_end(&jb);
    size_t jlen = 0;
    char *json = tr_jb_take(&jb, &jlen);
    tailhttp_send_json(conn, 200, json, jlen, NULL);
    free(json);
}

static void host_handle_request(tr_host_t *host, tailhttp_conn_t *conn,
                                const tailhttp_req_t *req, bool is_direct_req) {
    /* Reject public Tailscale Funnel requests */
    if (tailhttp_header(req, "Tailscale-Funnel-Request") != NULL) {
        tailhttp_send_error(conn, 403, "Private connection required.", NULL, false);
        return;
    }

    const char *host_hdr = tailhttp_header(req, "Host");
    if (!host_hdr || !host_hdr[0]) {
        tailhttp_send_error(conn, 403, "Host header required.", NULL, false);
        return;
    }

    bool local = tr_host_is_local_request(host, req, is_direct_req);
    char expected_origin[320];
    expected_origin[0] = '\0';

    if (is_direct_req) {
        snprintf(expected_origin, sizeof(expected_origin), "http://%s", host_hdr);
    } else if (local) {
        uint16_t bound_port = host->http ? tailhttp_port(host->http) : host->cfg.port;
        snprintf(expected_origin, sizeof(expected_origin), "http://127.0.0.1:%u",
                 (unsigned)bound_port);
    } else {
        char caller_ip[64] = {0};
        uint16_t bound_port = host->http ? tailhttp_port(host->http) : host->cfg.port;
        if (!is_loopback_ip(req->peer_ip) ||
            !tr_tailscale_is_trusted_loopback_proxy(req->peer_ip, req->peer_port, bound_port) ||
            !extract_xff_last_ip(req, caller_ip, sizeof(caller_ip))) {
            tailhttp_send_error(conn, 403, "Private connection required.", NULL, false);
            return;
        }
        bool allowed = false;
        pthread_mutex_lock(&host->mu);
        if (strncmp(host->ts.url, "https://", 8) == 0 && host->ts.url[8] != '\0') {
            const char *ts_authority = host->ts.url + 8;
            if (strcmp(host_hdr, ts_authority) == 0 && is_tailnet_ip(caller_ip)) {
                snprintf(expected_origin, sizeof(expected_origin), "%s", host->ts.url);
                allowed = true;
            }
        }
        pthread_mutex_unlock(&host->mu);
        if (!allowed) {
            tailhttp_send_error(conn, 403, "Unknown host.", NULL, false);
            return;
        }
    }

    /* Enforce Origin match on state-changing API requests */
    if (strcmp(req->method, "POST") == 0 || strcmp(req->method, "DELETE") == 0 ||
        strcmp(req->method, "PUT") == 0 || strcmp(req->method, "PATCH") == 0) {
        const char *origin = tailhttp_header(req, "Origin");
        if (!tailhttp_origin_matches(origin, expected_origin)) {
            tailhttp_send_error(conn, 403, "Open this action from TailRemote.", NULL, false);
            return;
        }
    }

    /* Direct Network authentication */
    uint64_t direct_auth_gen = 0;
    bool direct_cookie_auth = false;
    bool clear_stale_cookie = false;
    if (is_direct_req) {
        if (strcmp(req->method, "GET") == 0 &&
            (strncmp(req->path, "/T/", 3) == 0 || strncmp(req->path, "/t/", 3) == 0)) {
            const char *ptok = req->path + 3;
            if (ptok[0] && strchr(ptok, '/') == NULL) {
                int retry_after = auth_rate_limit_retry_after(host, req->peer_ip);
                if (retry_after > 0) {
                    auth_send_rate_limited(conn, retry_after, false);
                    return;
                }
                char cur_tok[65] = {0};
                pthread_mutex_lock(&host->mu);
                snprintf(cur_tok, sizeof(cur_tok), "%s", host->direct_token);
                bool custom_mode = host->token_is_custom;
                pthread_mutex_unlock(&host->mu);
                if (tr_host_direct_token_matches_mode(ptok, cur_tok, custom_mode)) {
                    char cookie[65];
                    if (!mint_auth_cookie(host, req, cur_tok, custom_mode, cookie)) {
                        tailhttp_send_error(conn, 503, "Authentication session limit reached", NULL, false);
                        return;
                    }
                    auth_clear_failures(host, req->peer_ip);
                    char hdr[320];
                    snprintf(hdr, sizeof(hdr),
                             "Location: /\r\n"
                             "Cache-Control: no-store\r\n"
                             "Referrer-Policy: no-referrer\r\n"
                             "X-Frame-Options: DENY\r\n"
                             "Set-Cookie: tr_auth=%s; HttpOnly; SameSite=Lax; Path=/\r\n",
                             cookie);
                    tailhttp_send_bytes(conn, 302, "text/plain", "", 0, hdr);
                    return;
                }
                auth_record_failure(host, req->peer_ip);
                tailhttp_send_bytes(conn, 302, "text/plain", "", 0,
                                    "Location: /\r\nCache-Control: no-store\r\nX-Frame-Options: DENY\r\n");
                return;
            }
        }

        char qtok[128] = {0};
        if (strcmp(req->method, "GET") == 0 && strncmp(req->path, "/api/", 5) != 0 &&
            tailhttp_query_param(req, "token", qtok, sizeof(qtok)) && qtok[0]) {
            int retry_after = auth_rate_limit_retry_after(host, req->peer_ip);
            if (retry_after > 0) {
                auth_send_rate_limited(conn, retry_after, false);
                return;
            }
            char cur_tok[65] = {0};
            pthread_mutex_lock(&host->mu);
            snprintf(cur_tok, sizeof(cur_tok), "%s", host->direct_token);
            bool custom_mode = host->token_is_custom;
            pthread_mutex_unlock(&host->mu);
            if (tr_host_direct_token_matches_mode(qtok, cur_tok, custom_mode)) {
                char cookie[65];
                if (!mint_auth_cookie(host, req, cur_tok, custom_mode, cookie)) {
                    tailhttp_send_error(conn, 503, "Authentication session limit reached", NULL, false);
                    return;
                }
                auth_clear_failures(host, req->peer_ip);
                char cookie_hdr[256];
                snprintf(cookie_hdr, sizeof(cookie_hdr),
                         "Cache-Control: no-store\r\n"
                         "Referrer-Policy: no-referrer\r\n"
                         "Set-Cookie: tr_auth=%s; HttpOnly; SameSite=Strict; Path=/\r\n",
                         cookie);
                tr_host_handle_index_html(host, conn, req, is_direct_req, true, cookie_hdr);
                return;
            }
            auth_record_failure(host, req->peer_ip);
        }

        if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/auth") == 0) {
            int retry_after = auth_rate_limit_retry_after(host, req->peer_ip);
            if (retry_after > 0) {
                auth_send_rate_limited(conn, retry_after, false);
                return;
            }
            tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
            const char *tok = tr_jv_str(tr_jv_get(body, "token"), "");
            char cur_tok[65] = {0};
            pthread_mutex_lock(&host->mu);
            snprintf(cur_tok, sizeof(cur_tok), "%s", host->direct_token);
            bool custom_mode = host->token_is_custom;
            pthread_mutex_unlock(&host->mu);
            bool valid = tr_host_direct_token_matches_mode(tok, cur_tok, custom_mode);
            tr_json_free(body);
            if (!valid) {
                auth_record_failure(host, req->peer_ip);
                tailhttp_send_error(conn, 401, "Invalid access token.", NULL, true);
                return;
            }
            char cookie[65];
            if (!mint_auth_cookie(host, req, cur_tok, custom_mode, cookie)) {
                tailhttp_send_error(conn, 503, "Authentication session limit reached", NULL, false);
                return;
            }
            auth_clear_failures(host, req->peer_ip);
            char cookie_hdr[256];
            snprintf(cookie_hdr, sizeof(cookie_hdr),
                     "Set-Cookie: tr_auth=%s; HttpOnly; SameSite=Strict; Path=/\r\n",
                     cookie);
            tailhttp_send_json(conn, 200, "{}", 2, cookie_hdr);
            return;
        }

        char cookie_val[128] = {0};
        if (tailhttp_cookie(req, "tr_auth", cookie_val, sizeof(cookie_val))) {
            int retry_after = auth_rate_limit_retry_after(host, req->peer_ip);
            if (retry_after > 0) {
                auth_send_rate_limited(conn, retry_after, false);
                return;
            }
            pthread_mutex_lock(&host->mu);
            for (int i = 0; i < TR_MAX_AUTH_TRACK; ++i) {
                if (host->auth_cookies[i][0] && host->auth_cookie_expires_ms[i] > tr_host_now_ms() &&
                    tailhttp_const_time_eq(cookie_val, host->auth_cookies[i])) {
                    direct_cookie_auth = true;
                    direct_auth_gen = host->direct_auth_gen;
                    break;
                }
            }
            pthread_mutex_unlock(&host->mu);
            if (direct_cookie_auth) {
                auth_clear_failures(host, req->peer_ip);
            } else {
                auth_record_failure(host, req->peer_ip);
                retry_after = auth_rate_limit_retry_after(host, req->peer_ip);
                if (retry_after > 0) {
                    auth_send_rate_limited(conn, retry_after, true);
                    return;
                }
                clear_stale_cookie = true;
            }
        }

        if (strncmp(req->path, "/api/", 5) == 0 && !direct_cookie_auth) {
            if (clear_stale_cookie) {
                static const char unauth[] = "{\"error\":\"Authentication required.\",\"authRequired\":true}";
                tailhttp_send_json(conn, 401, unauth, sizeof(unauth) - 1, TR_CLEAR_AUTH_COOKIE_HDR);
            } else {
                tailhttp_send_error(conn, 401, "Authentication required.", NULL, true);
            }
            return;
        }
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/sharing") == 0) {
        if (!local || is_direct_req) {
            tailhttp_send_error(conn, 403, "Local access required", NULL, false);
            return;
        }
        handle_sharing(host, conn, req);
        return;
    }
    bool sensitive = (strcmp(req->path, "/api/control-state") == 0 && strcmp(req->method, "POST") == 0) ||
        strcmp(req->path, "/api/clipboard") == 0 ||
        strcmp(req->path, "/api/drop-target") == 0 || strncmp(req->path, "/api/files/", 11) == 0 ||
        strcmp(req->path, "/api/wake") == 0 || strncmp(req->path, "/api/update", 11) == 0 ||
        strcmp(req->path, "/api/unlock") == 0 || strcmp(req->path, "/api/sas") == 0 ||
        ((strcmp(req->path, "/api/displays") == 0 || strncmp(req->path, "/api/displays/", 14) == 0) &&
         strcmp(req->method, "GET") != 0);
    if (sensitive) {
        pthread_mutex_lock(&host->access_mu);
        if (!tr_host_request_can_control(host, req, is_direct_req, local)) {
            pthread_mutex_unlock(&host->access_mu);
            tailhttp_send_error(conn, 403, "Session is view-only", "view-only", false);
            return;
        }
        if (strcmp(req->path, "/api/control-state") == 0) tr_host_handle_control_state(host, conn, req, is_direct_req);
        else if (strcmp(req->path, "/api/files/download") == 0 && strcmp(req->method, "GET") == 0)
            tailhttp_send_error(conn, 404, "File is no longer available.", NULL, false);
        else if (strcmp(req->path, "/api/clipboard") == 0) tr_host_handle_clipboard(host, conn, req);
        else if (strcmp(req->path, "/api/drop-target") == 0) tr_host_handle_drop_target(host, conn, req);
        else if (strcmp(req->path, "/api/update/install") == 0 && strcmp(req->method, "POST") == 0)
            tr_host_handle_update_install(host, conn);
        else if (strcmp(req->path, "/api/wake") == 0) tr_host_handle_wake(host, conn, req, is_direct_req, local);
        else if (strncmp(req->path, "/api/displays", 13) == 0) tr_host_handle_displays(host, conn, req);
        else if (strcmp(req->path, "/api/files/upload") == 0 && strcmp(req->method, "POST") == 0) {
            /* Upload chunks recheck access so a slow upload cannot delay downgrade. */
            pthread_mutex_unlock(&host->access_mu);
            tr_host_handle_upload(host, conn, req, is_direct_req, local);
            return;
        } else tailhttp_send_error(conn, 404, "Endpoint not implemented", NULL, false);
        pthread_mutex_unlock(&host->access_mu);
        return;
    }

    /* API Routes */
    if (strcmp(req->method, "GET") == 0 && strcmp(req->path, "/api/device") == 0) {
        tr_host_handle_device(host, conn, req, is_direct_req);
        return;
    }

    if (strcmp(req->method, "GET") == 0 && strcmp(req->path, "/api/status") == 0) {
        tr_host_handle_status(host, conn, req, is_direct_req);
        return;
    }

    if (strcmp(req->method, "GET") == 0 && strcmp(req->path, "/api/peers") == 0) {
        if (is_direct_req) {
            tailhttp_send_error(conn, 403, "Tailnet access required.", NULL, false);
            return;
        }
        tr_host_handle_peers(host, conn, req);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/update/install") == 0) {
        tr_host_handle_update_install(host, conn);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/wake") == 0) {
        tr_host_handle_wake(host, conn, req, is_direct_req, local);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/direct") == 0) {
        if (!local || is_direct_req) {
            tailhttp_send_error(conn, 403, "Local access required.", NULL, false);
            return;
        }
        handle_direct_control(host, conn, req);
        return;
    }

    if ((strcmp(req->method, "GET") == 0 || strcmp(req->method, "POST") == 0) &&
        strcmp(req->path, "/api/control-state") == 0) {
        tr_host_handle_control_state(host, conn, req, is_direct_req);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/offer") == 0) {
        tr_host_handle_offer(host, conn, req, is_direct_req, direct_auth_gen);
        return;
    }

    if (strncmp(req->path, "/api/sessions/", 14) == 0) {
        tr_host_handle_session_routes(host, conn, req, is_direct_req);
        return;
    }

    if (strcmp(req->path, "/api/displays") == 0 || strncmp(req->path, "/api/displays/", 14) == 0) {
        tr_host_handle_displays(host, conn, req);
        return;
    }

    if (strcmp(req->path, "/api/drop-target") == 0) {
        tr_host_handle_drop_target(host, conn, req);
        return;
    }

    if (strcmp(req->path, "/api/clipboard") == 0) {
        tr_host_handle_clipboard(host, conn, req);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/files/upload") == 0) {
        tr_host_handle_upload(host, conn, req, is_direct_req, local);
        return;
    }

    if (strcmp(req->method, "GET") == 0 && strcmp(req->path, "/api/files/download") == 0) {
        tailhttp_send_error(conn, 404, "File is no longer available.", NULL, false);
        return;
    }

    if (strncmp(req->path, "/api/", 5) == 0) {
        tailhttp_send_error(conn, 404, "Endpoint not implemented", NULL, false);
        return;
    }

    /* SPA entry points & static web/ assets */
    if (strcmp(req->path, "/") == 0 || strcmp(req->path, "/index.html") == 0 ||
        strncmp(req->path, "/display/", 9) == 0) {
        bool allow_inline = !is_direct_req || direct_cookie_auth;
        const char *extra = clear_stale_cookie
            ? "Cache-Control: no-store\r\n" TR_CLEAR_AUTH_COOKIE_HDR
            : NULL;
        tr_host_handle_index_html(host, conn, req, is_direct_req, allow_inline, extra);
        return;
    }

    tailhttp_serve_static(conn, host->web_dir, req->path);
}

static void host_on_request(tailhttp_conn_t *conn, const tailhttp_req_t *req, void *userdata) {
    tr_host_t *host = (tr_host_t *)userdata;
    host_handle_request(host, conn, req, host->cfg.direct_mode);
}

static void host_on_direct_request(tailhttp_conn_t *conn, const tailhttp_req_t *req, void *userdata) {
    tr_host_t *host = (tr_host_t *)userdata;
    host_handle_request(host, conn, req, true);
}

int tr_host_start_http(tr_host_t *host) {
    tailhttp_config_t hcfg;
    memset(&hcfg, 0, sizeof(hcfg));
    hcfg.bind_addr = host->cfg.direct_mode ? "0.0.0.0" : "127.0.0.1";
    hcfg.port = host->cfg.port;
    hcfg.on_request = host_on_request;
    hcfg.is_streaming = host_is_streaming;
    hcfg.userdata = host;

    host->http = tailhttp_create(&hcfg);
    if (!host->http || tailhttp_start(host->http) != 0) {
        return -1;
    }
    return 0;
}
