#include "host/tr_host_access.h"
#include "panel/tr_panel_text.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>

static void test_permissions(void) {
    tr_access_check_t check = tr_access_check_begin(false, true, "browser-a", NULL);
    tr_access_check_session(&check, "browser-a", "control", false);
    tr_access_check_session(&check, "browser-b", "other", true);
    assert(tr_access_check_finish(&check));
    tr_access_check_session(&check, "browser-a", "restricted", true);
    assert(!tr_access_check_finish(&check)); /* Omitting the header cannot bypass restriction. */

    check = tr_access_check_begin(false, true, "browser-a", "control");
    tr_access_check_session(&check, "browser-a", "restricted", true);
    tr_access_check_session(&check, "browser-a", "control", false);
    assert(tr_access_check_finish(&check));
    check = tr_access_check_begin(false, true, "browser-a", "other");
    tr_access_check_session(&check, "browser-b", "other", false);
    assert(!tr_access_check_finish(&check)); /* Other browser on the same IP does not own it. */
    check = tr_access_check_begin(true, true, "browser-a", "control");
    tr_access_check_session(&check, "browser-a", "control", false);
    assert(!tr_access_check_finish(&check));
    check = tr_access_check_begin(false, false, "revoked-cookie", NULL);
    assert(!tr_access_check_finish(&check));
    check = tr_access_check_begin(false, true, "browser-a", "missing");
    assert(!tr_access_check_finish(&check));
}

static void check_cap(const char *json, bool expected_ok, bool expected_present,
                      uint32_t expected_w, uint32_t expected_h) {
    tr_jv_t *body = tr_json_parse(json, strlen(json));
    uint32_t w = 1234, h = 5678;
    bool present = false;
    assert(tr_host_parse_capture_cap(body, &w, &h, &present) == expected_ok);
    assert(present == expected_present);
    if (expected_ok) { assert(w == expected_w); assert(h == expected_h); }
    tr_json_free(body);
}

static void test_clipboard_paste(void) {
    char token[65] = "Ab";
    assert(tr_panel_append_paste(token, sizeof(token), " Cd_123- \r\n", 11, true) == TR_PANEL_PASTE_OK);
    assert(strcmp(token, "AbCd_123-") == 0);
    assert(tr_panel_append_paste(token, sizeof(token), "invalid/token", 13, true) == TR_PANEL_PASTE_INVALID);
    assert(strcmp(token, "AbCd_123-") == 0);
    assert(tr_panel_append_paste(token, sizeof(token), "x\0y", 3, true) == TR_PANEL_PASTE_INVALID);
    assert(tr_panel_append_paste(token, sizeof(token), "é", 2, true) == TR_PANEL_PASTE_INVALID);
    assert(tr_panel_append_paste(token, sizeof(token), " \t\n", 3, true) == TR_PANEL_PASTE_EMPTY);
    memset(token, 'a', 63); token[63] = '\0';
    assert(tr_panel_append_paste(token, sizeof(token), "Z", 1, true) == TR_PANEL_PASTE_OK);
    assert(strlen(token) == 64 && token[63] == 'Z');
    assert(tr_panel_append_paste(token, sizeof(token), "x", 1, true) == TR_PANEL_PASTE_TOO_LONG);
    assert(strlen(token) == 64 && token[63] == 'Z');

    char url[300] = "";
    const char *link = " https://host.example/t/Abcd_123-\r\n";
    assert(tr_panel_append_paste(url, sizeof(url), link, strlen(link), false) == TR_PANEL_PASTE_OK);
    assert(strcmp(url, "https://host.example/t/Abcd_123-") == 0);
    assert(tr_panel_append_paste(url, sizeof(url), "bad\nline", 8, false) == TR_PANEL_PASTE_INVALID);
    assert(strcmp(url, "https://host.example/t/Abcd_123-") == 0);
    memset(url, 'a', 298); url[298] = '\0';
    assert(tr_panel_append_paste(url, sizeof(url), "z", 1, false) == TR_PANEL_PASTE_OK);
    assert(tr_panel_append_paste(url, sizeof(url), "z", 1, false) == TR_PANEL_PASTE_TOO_LONG);
    assert(strlen(url) == 299);
}

int main(void) {
    test_permissions();
    test_clipboard_paste();
    check_cap("{}", true, false, 1234, 5678);
    check_cap("{\"maxWidth\":1920,\"maxHeight\":1080}", true, true, 1920, 1080);
    check_cap("{\"maxWidth\":null,\"maxHeight\":null}", true, true, 0, 0);
    check_cap("{\"maxWidth\":320,\"maxHeight\":16384}", true, true, 320, 16384);
    check_cap("{\"maxWidth\":1920}", false, true, 0, 0);
    check_cap("{\"maxWidth\":null,\"maxHeight\":1080}", false, true, 0, 0);
    check_cap("{\"maxWidth\":319,\"maxHeight\":1080}", false, true, 0, 0);
    check_cap("{\"maxWidth\":16385,\"maxHeight\":1080}", false, true, 0, 0);
    check_cap("{\"maxWidth\":1920.5,\"maxHeight\":1080}", false, true, 0, 0);
    check_cap("{\"maxWidth\":\"1920\",\"maxHeight\":1080}", false, true, 0, 0);
    printf("test_remote_controls: PASS\n");
    return 0;
}
