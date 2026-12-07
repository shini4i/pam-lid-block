/**
 * @brief PAM-stack tests for the test build of pam_lid_block.so (PAM_LID_BLOCK_TEST_STATE).
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <limits.h>
#include <security/pam_appl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TEST_PASS 0
#define TEST_FAIL 1

#define MODULE_REL_PATH "./build/pam_lid_block-test.so"
#define SERVICE_NAME "lid-test"

static int tests_run = 0;
static int tests_passed = 0;
static int tests_failed = 0;

static char module_path[PATH_MAX];
static char confdir[256];
static char service_path[PATH_MAX];

#define RUN_TEST(test_func)                                                                        \
    do {                                                                                           \
        printf("  Running %s... ", #test_func);                                                    \
        fflush(stdout);                                                                            \
        tests_run++;                                                                               \
        if (test_func() == TEST_PASS) {                                                            \
            printf("PASS\n");                                                                      \
            tests_passed++;                                                                        \
        } else {                                                                                   \
            printf("FAIL\n");                                                                      \
            tests_failed++;                                                                        \
        }                                                                                          \
    } while (0)

#define ASSERT_PAM_EQ(expected, actual)                                                            \
    do {                                                                                           \
        int expected_ = (expected);                                                                \
        int actual_ = (actual);                                                                    \
        if (expected_ != actual_) {                                                                \
            fprintf(stderr, "\n    Assertion failed: expected %s (%d), got %s (%d)\n",             \
                    pam_strerror(NULL, expected_), expected_, pam_strerror(NULL, actual_),         \
                    actual_);                                                                      \
            return TEST_FAIL;                                                                      \
        }                                                                                          \
    } while (0)

/** @brief PAM conversation that refuses every prompt; no module under test should prompt. */
static int refuse_conversation(int num_msg, const struct pam_message **msg,
                               struct pam_response **resp, void *appdata_ptr) {
    (void)num_msg;
    (void)msg;
    (void)resp;
    (void)appdata_ptr;
    return PAM_CONV_ERR;
}

/**
 * @brief Write the auth stack: pam_permit.so, then the module under test, then @p after.
 *
 * @param control Control field for the pam_lid_block.so line
 * @param after Lines that follow the module line
 * @return 0 on success, -1 on I/O failure
 */
static int write_stack(const char *control, const char *after) {
    FILE *f = fopen(service_path, "w");
    if (f == NULL) {
        return -1;
    }
    fprintf(f, "auth required pam_permit.so\n");
    fprintf(f, "auth %s %s\n", control, module_path);
    fprintf(f, "%s", after);
    return fclose(f) == 0 ? 0 : -1;
}

/**
 * @brief Run one PAM operation against the written stack.
 *
 * @param lid_state Value for PAM_LID_BLOCK_TEST_STATE, or NULL to unset it
 * @param setcred Run pam_setcred() instead of pam_authenticate()
 * @return The PAM result code, or -1 if the transaction could not start
 */
static int run_stack(const char *lid_state, int setcred) {
    if (lid_state != NULL) {
        setenv("PAM_LID_BLOCK_TEST_STATE", lid_state, 1);
    } else {
        unsetenv("PAM_LID_BLOCK_TEST_STATE");
    }

    struct pam_conv conv = {refuse_conversation, NULL};
    pam_handle_t *pamh = NULL;
    int ret = pam_start_confdir(SERVICE_NAME, "testuser", &conv, confdir, &pamh);
    if (ret != PAM_SUCCESS) {
        return -1;
    }

    ret = setcred ? pam_setcred(pamh, PAM_ESTABLISH_CRED) : pam_authenticate(pamh, 0);
    pam_end(pamh, ret);
    return ret;
}

/* Fingerprint-only stack, as in GDM's gdm-fingerprint service */
#define FINGERPRINT_ONLY_AFTER "auth required pam_permit.so\n"

/* Skip-style stack, as in sudo: pam_deny.so stands in for pam_fprintd.so */
#define SKIP_AFTER "auth required pam_deny.so\nauth required pam_permit.so\n"

/** @brief Lid closed: requisite ends the stack with PAM_AUTHINFO_UNAVAIL ("unavailable" in GDM). */
static int test_requisite_lid_closed(void) {
    if (write_stack("requisite", FINGERPRINT_ONLY_AFTER) != 0) {
        return TEST_FAIL;
    }
    ASSERT_PAM_EQ(PAM_AUTHINFO_UNAVAIL, run_stack("closed", 0));
    return TEST_PASS;
}

/** @brief Lid open: the module is ignored and the rest of the stack decides. */
static int test_requisite_lid_open(void) {
    if (write_stack("requisite", FINGERPRINT_ONLY_AFTER) != 0) {
        return TEST_FAIL;
    }
    ASSERT_PAM_EQ(PAM_SUCCESS, run_stack("open", 0));
    return TEST_PASS;
}

/** @brief Lid state unknown: fail safe, behave as if the lid were open. */
static int test_requisite_lid_error(void) {
    if (write_stack("requisite", FINGERPRINT_ONLY_AFTER) != 0) {
        return TEST_FAIL;
    }
    ASSERT_PAM_EQ(PAM_SUCCESS, run_stack("error", 0));
    return TEST_PASS;
}

/** @brief Lid closed: an authinfo_unavail jump skips the fingerprint line. */
static int test_skip_lid_closed(void) {
    if (write_stack("[authinfo_unavail=1 default=ignore]", SKIP_AFTER) != 0) {
        return TEST_FAIL;
    }
    ASSERT_PAM_EQ(PAM_SUCCESS, run_stack("closed", 0));
    return TEST_PASS;
}

/** @brief Lid open: the fingerprint line runs (pam_deny.so fails the stack). */
static int test_skip_lid_open(void) {
    if (write_stack("[authinfo_unavail=1 default=ignore]", SKIP_AFTER) != 0) {
        return TEST_FAIL;
    }
    ASSERT_PAM_EQ(PAM_AUTH_ERR, run_stack("open", 0));
    return TEST_PASS;
}

static const char *const LID_STATES[] = {"open", "closed", "error"};

/** @brief Never grants auth: in a sufficient slot the stack still reaches pam_deny.so. */
static int test_sufficient_never_grants(void) {
    if (write_stack("sufficient", "auth required pam_deny.so\n") != 0) {
        return TEST_FAIL;
    }
    for (size_t i = 0; i < sizeof(LID_STATES) / sizeof(LID_STATES[0]); i++) {
        ASSERT_PAM_EQ(PAM_AUTH_ERR, run_stack(LID_STATES[i], 0));
    }
    return TEST_PASS;
}

/** @brief pam_setcred() returns PAM_IGNORE, never PAM_SUCCESS, whatever the lid state. */
static int test_setcred_ignored(void) {
    if (write_stack("[success=done default=ignore]", "auth required pam_deny.so\n") != 0) {
        return TEST_FAIL;
    }
    for (size_t i = 0; i < sizeof(LID_STATES) / sizeof(LID_STATES[0]); i++) {
        ASSERT_PAM_EQ(PAM_CRED_ERR, run_stack(LID_STATES[i], 1));
    }
    return TEST_PASS;
}

/** @brief Smoke test against the real logind (or its absence): only documented results occur. */
static int test_real_lid_query(void) {
    if (write_stack("requisite", FINGERPRINT_ONLY_AFTER) != 0) {
        return TEST_FAIL;
    }
    int ret = run_stack(NULL, 0);
    if (ret != PAM_SUCCESS && ret != PAM_AUTHINFO_UNAVAIL) {
        fprintf(stderr, "\n    Unexpected result: %s (%d)\n", pam_strerror(NULL, ret), ret);
        return TEST_FAIL;
    }
    return TEST_PASS;
}

/**
 * @brief Run the suite against the module at argv[1], or ./build/pam_lid_block-test.so.
 *
 * @return 0 when every test passes, 1 otherwise
 */
int main(int argc, char *argv[]) {
    printf("\n=== pam_lid_block.so Test Suite ===\n\n");

    const char *module_arg = argc > 1 ? argv[1] : MODULE_REL_PATH;
    if (realpath(module_arg, module_path) == NULL) {
        fprintf(stderr, "Error: %s not found. Run 'task build:test' first.\n", module_arg);
        return 1;
    }

    const char *tmpdir = getenv("TMPDIR");
    int len = snprintf(confdir, sizeof(confdir), "%s/pam-lid-block-XXXXXX",
                       tmpdir != NULL ? tmpdir : "/tmp");
    if (len < 0 || (size_t)len >= sizeof(confdir)) {
        fprintf(stderr, "Error: TMPDIR path too long.\n");
        return 1;
    }
    if (mkdtemp(confdir) == NULL) {
        perror("mkdtemp");
        return 1;
    }
    snprintf(service_path, sizeof(service_path), "%s/%s", confdir, SERVICE_NAME);

    printf("Requisite (fingerprint-only service, e.g. gdm-fingerprint):\n");
    RUN_TEST(test_requisite_lid_closed);
    RUN_TEST(test_requisite_lid_open);
    RUN_TEST(test_requisite_lid_error);

    printf("\nSkip (fingerprint before password, e.g. sudo):\n");
    RUN_TEST(test_skip_lid_closed);
    RUN_TEST(test_skip_lid_open);

    printf("\nNever grants authentication:\n");
    RUN_TEST(test_sufficient_never_grants);

    printf("\nCredentials:\n");
    RUN_TEST(test_setcred_ignored);

    printf("\nIntegration:\n");
    RUN_TEST(test_real_lid_query);

    unlink(service_path);
    rmdir(confdir);

    printf("\n=== Test Summary ===\n");
    printf("Total:   %d\n", tests_run);
    printf("Passed:  %d\n", tests_passed);
    printf("Failed:  %d\n", tests_failed);
    printf("\n");

    return tests_failed > 0 ? 1 : 0;
}
