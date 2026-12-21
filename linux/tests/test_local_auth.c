#include "tr_settings.h"
#include "tailhttp/tailhttp.h"

#undef NDEBUG
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *kKeyA =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static const char *kKeyB =
    "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

static void test_local_key_validation(void) {
    assert(tr_settings_is_valid_local_key(kKeyA));
    assert(tr_settings_is_valid_local_key(kKeyB));
    assert(!tr_settings_is_valid_local_key(NULL));
    assert(!tr_settings_is_valid_local_key(""));
    assert(!tr_settings_is_valid_local_key("0123456789abcdef"));
    assert(!tr_settings_is_valid_local_key(
        "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef"));
    assert(!tr_settings_is_valid_local_key(
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdeg"));
}

static void test_local_key_persistence_and_guards(void) {
    char tmpl[] = "/tmp/tr-local-auth-XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);

    char cfg_dir[PATH_MAX];
    snprintf(cfg_dir, sizeof(cfg_dir), "%s/cfg", dir);
    char settings_path[PATH_MAX];
    snprintf(settings_path, sizeof(settings_path), "%s/settings.json", cfg_dir);
    assert(setenv("TAILREMOTE_SETTINGS_PATH", settings_path, 1) == 0);

    char key_path[PATH_MAX];
    assert(tr_settings_local_key_path(key_path, sizeof(key_path)));
    char expected_path[PATH_MAX];
    snprintf(expected_path, sizeof(expected_path), "%s/local.key", cfg_dir);
    assert(strcmp(key_path, expected_path) == 0);

    assert(tr_settings_write_local_key(kKeyA));

    struct stat st;
    assert(lstat(cfg_dir, &st) == 0);
    assert((st.st_mode & 0777) == 0700);
    assert(lstat(key_path, &st) == 0);
    assert(S_ISREG(st.st_mode));
    assert((st.st_mode & 0777) == 0600);

    char got[TR_LOCAL_KEY_HEX_LEN + 1] = {0};
    assert(tr_settings_read_local_key(got, sizeof(got)));
    assert(tailhttp_const_time_eq(got, kKeyA));

    /* Atomic replacement overwrites stale key. */
    assert(tr_settings_write_local_key(kKeyB));
    assert(tr_settings_read_local_key(got, sizeof(got)));
    assert(tailhttp_const_time_eq(got, kKeyB));

    /* Mismatched remove preserves current key. */
    tr_settings_remove_local_key(kKeyA);
    assert(tr_settings_read_local_key(got, sizeof(got)));
    assert(tailhttp_const_time_eq(got, kKeyB));

    /* Group/world-readable key file is rejected. */
    assert(chmod(key_path, 0644) == 0);
    assert(!tr_settings_read_local_key(got, sizeof(got)));
    assert(chmod(key_path, 0600) == 0);
    assert(tr_settings_read_local_key(got, sizeof(got)));

    /* Symlinked key file is rejected. */
    char outside[PATH_MAX];
    snprintf(outside, sizeof(outside), "%s/outside.key", dir);
    int fd = open(outside, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0);
    assert(write(fd, kKeyB, strlen(kKeyB)) == (ssize_t)strlen(kKeyB));
    close(fd);
    assert(unlink(key_path) == 0);
    assert(symlink(outside, key_path) == 0);
    assert(!tr_settings_read_local_key(got, sizeof(got)));

    /* Writing atomically replaces the symlink with a regular 0600 file. */
    assert(tr_settings_write_local_key(kKeyA));
    assert(lstat(key_path, &st) == 0);
    assert(S_ISREG(st.st_mode));
    assert((st.st_mode & 0777) == 0600);
    assert(tr_settings_read_local_key(got, sizeof(got)));
    assert(tailhttp_const_time_eq(got, kKeyA));

    /* Matching remove deletes key file. */
    tr_settings_remove_local_key(kKeyA);
    assert(lstat(key_path, &st) != 0);

    char lock_path[PATH_MAX];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", key_path);
    assert(lstat(lock_path, &st) == 0);
    assert((st.st_mode & 0777) == 0600);
    (void)unlink(lock_path);

    (void)unlink(outside);
    (void)rmdir(cfg_dir);
    (void)rmdir(dir);
    unsetenv("TAILREMOTE_SETTINGS_PATH");
}

static void test_sharing_settings(void) {
    assert(!tr_settings_is_valid_token("1234", false));
    assert(tr_settings_is_valid_token("1234", true));
    assert(tr_settings_is_valid_token("aaaa", true));
    assert(!tr_settings_is_valid_token("123", true));
    assert(tr_settings_is_valid_token("12345678", false));
    assert(!tr_settings_token_policy_valid("1234", true, false));
    assert(tr_settings_token_policy_valid("1234", true, true));
    assert(tr_settings_token_policy_valid("ABC123", false, false));
    assert(tr_settings_is_generated_token("ABC123"));
    assert(!tr_settings_is_generated_token("abcd12"));
    assert(tr_settings_token_matches("123456", "123456", true));
    assert(!tr_settings_token_matches("123-456", "123456", true));
    assert(!tr_settings_token_matches(" 123456", "123456", true));
    assert(!tr_settings_token_matches("abc123", "ABC123", true));
    assert(tr_settings_token_matches("abc-123", "ABC123", false));
    assert(tr_settings_token_matches("1234", "1234", true));
    assert(tr_settings_is_valid_custom_token("Abcd_123-Token"));
    assert(!tr_settings_is_valid_custom_token("1234567"));
    assert(!tr_settings_is_valid_custom_token("12345678 "));
    assert(!tr_settings_is_valid_custom_token("token/123"));
    assert(!tr_settings_is_valid_custom_token("tökén123"));
    char max_token[66];
    memset(max_token, 'a', 64); max_token[64] = '\0';
    assert(tr_settings_is_valid_custom_token(max_token));
    max_token[64] = 'a'; max_token[65] = '\0';
    assert(!tr_settings_is_valid_custom_token(max_token));

    char directory[] = "/tmp/tr-sharing-XXXXXX";
    assert(mkdtemp(directory));
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/settings.json", directory);
    assert(setenv("TAILREMOTE_SETTINGS_PATH", path, 1) == 0);
    tr_direct_settings_t direct;
    tr_settings_load_direct(&direct);
    assert(direct.enabled && direct.port == TR_DIRECT_DEFAULT_PORT);
    assert(!direct.allow_weak_token);
    assert(tr_settings_load_share_tab_is_direct());
    assert(!tr_settings_load_view_only());
    assert(tr_settings_save_view_only(true));
    assert(tr_settings_load_view_only());
    assert(tr_settings_save_share_tab_is_direct(false));
    assert(tr_settings_load_view_only());
    snprintf(direct.token, sizeof(direct.token), "%s", "Abcd_123-Token");
    direct.allow_weak_token = true;
    direct.token_is_custom = true;
    direct.enabled = false;
    assert(tr_settings_save_direct(&direct));
    assert(!tr_settings_load_share_tab_is_direct());
    assert(tr_settings_load_view_only());
    assert(tr_settings_save_view_only(false));
    tr_settings_load_direct(&direct);
    assert(!direct.enabled && strcmp(direct.token, "Abcd_123-Token") == 0);
    assert(direct.allow_weak_token && direct.token_is_custom);
    assert(!tr_settings_load_share_tab_is_direct());
    assert(!tr_settings_load_view_only());
    unlink(path);
    char lock_path[PATH_MAX];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    unlink(lock_path);
    rmdir(directory);
    unsetenv("TAILREMOTE_SETTINGS_PATH");
}

int main(void) {
    test_sharing_settings();
    test_local_key_validation();
    test_local_key_persistence_and_guards();
    printf("test_local_auth: PASS\n");
    return 0;
}
