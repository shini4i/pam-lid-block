/**
 * @brief PAM module: PAM_AUTHINFO_UNAVAIL while the lid is closed, PAM_IGNORE otherwise.
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <security/pam_ext.h>
#include <security/pam_modules.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <systemd/sd-bus.h>

#define DBUS_TIMEOUT_USEC (5 * 1000000) /* 5 seconds in microseconds */

#define PAM_EXPORT __attribute__((visibility("default")))

/**
 * @brief Read a forced lid state from PAM_LID_BLOCK_TEST_STATE (test builds only).
 *
 * Compiled out unless ENABLE_TEST_MODE is defined, so release builds never trust the environment.
 *
 * @param[out] forced_state 1 (closed), 0 (open) or -1 (error) when forced
 * @return 1 if a state was forced, 0 otherwise
 */
#ifdef ENABLE_TEST_MODE
static int check_test_mode(int *forced_state) {
    const char *state = getenv("PAM_LID_BLOCK_TEST_STATE");
    if (state == NULL) {
        return 0;
    }
    if (strcmp(state, "closed") == 0) {
        *forced_state = 1;
    } else if (strcmp(state, "open") == 0) {
        *forced_state = 0;
    } else {
        *forced_state = -1;
    }
    return 1;
}
#else
static inline int check_test_mode(int *forced_state) {
    (void)forced_state;
    return 0;
}
#endif

/**
 * @brief Query LidClosed from systemd-logind over the system D-Bus.
 *
 * @param pamh PAM handle, used for logging
 * @return 1 if the lid is closed, 0 if it is open, -1 on error
 */
static int query_lid_state(pam_handle_t *pamh) {
    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus *bus = NULL;
    int lid_closed = 0;
    int ret;

    int forced_state;
    /* cppcheck-suppress knownConditionTrueFalse */
    if (check_test_mode(&forced_state)) {
        return forced_state;
    }

    ret = sd_bus_open_system(&bus);
    if (ret < 0) {
        pam_syslog(pamh, LOG_ERR, "Failed to connect to system bus: %s", strerror(-ret));
        return -1;
    }

    ret = sd_bus_set_method_call_timeout(bus, DBUS_TIMEOUT_USEC);
    if (ret < 0) {
        pam_syslog(pamh, LOG_WARNING, "Failed to set D-Bus timeout: %s", strerror(-ret));
    }

    ret = sd_bus_get_property_trivial(bus, "org.freedesktop.login1", "/org/freedesktop/login1",
                                      "org.freedesktop.login1.Manager", "LidClosed", &error, 'b',
                                      &lid_closed);
    if (ret < 0) {
        pam_syslog(pamh, LOG_ERR, "Failed to query LidClosed property: %s",
                   error.message ? error.message : strerror(-ret));
        lid_closed = -1;
    }

    sd_bus_error_free(&error);
    sd_bus_flush_close_unref(bus);
    return lid_closed;
}

/**
 * @brief Report fingerprint auth as unavailable while the lid is closed.
 *
 * @param pamh PAM handle
 * @param flags PAM flags (unused)
 * @param argc Number of module arguments (none are defined)
 * @param argv Module arguments (unused)
 * @return PAM_AUTHINFO_UNAVAIL if the lid is closed, PAM_IGNORE if open or unknown (fail-safe)
 */
/* cppcheck-suppress unusedFunction ; called by libpam via dlsym */
PAM_EXPORT int pam_sm_authenticate(pam_handle_t *pamh, int flags, int argc, const char **argv) {
    (void)flags;
    (void)argc;
    (void)argv;

    if (query_lid_state(pamh) == 1) {
        pam_syslog(pamh, LOG_INFO, "Lid is closed, fingerprint authentication unavailable");
        return PAM_AUTHINFO_UNAVAIL;
    }
    return PAM_IGNORE;
}

/**
 * @brief No credentials to set; the module never affects pam_setcred().
 *
 * @param pamh PAM handle (unused)
 * @param flags PAM flags (unused)
 * @param argc Number of module arguments (unused)
 * @param argv Module arguments (unused)
 * @return PAM_IGNORE
 */
/* cppcheck-suppress unusedFunction ; called by libpam via dlsym */
PAM_EXPORT int pam_sm_setcred(pam_handle_t *pamh, int flags, int argc, const char **argv) {
    (void)pamh;
    (void)flags;
    (void)argc;
    (void)argv;
    return PAM_IGNORE;
}
