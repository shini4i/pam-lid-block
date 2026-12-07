# Understanding PAM Control Flags

This document explains how PAM control flags work and why `pam_lid_block.so` and `check-lid` use the patterns they do.

## PAM Basics

PAM (Pluggable Authentication Modules) processes authentication in a stack of modules. Each module returns a result, and the control flag determines what happens next.

## Control Flag Syntax

Modern PAM uses bracket notation for fine-grained control:

```
[value1=action1 value2=action2 ...]
```

### Common Values (Module Results)

| Value | Meaning |
|-------|---------|
| `success` | Module succeeded (returned PAM_SUCCESS) |
| `default` | Any result not explicitly listed |
| `ignore` | Module returned PAM_IGNORE |
| `new_authtok_reqd` | Password needs to be changed |
| `user_unknown` | User not found |
| `auth_err` | Authentication error |
| `authinfo_unavail` | Authentication info unavailable (`pam_lid_block.so` with the lid closed) |

### Common Actions

| Action | Meaning |
|--------|---------|
| `ok` | Continue to next module, this result is acceptable |
| `done` | Stop processing, return current result |
| `die` | Stop processing, return failure (a `PAM_SUCCESS` result becomes a failure code) |
| `ignore` | Ignore this module's result |
| `bad` | Mark this as a failure but continue |
| `N` (number) | Skip the next N modules |

## How pam_lid_block.so Uses PAM

### Fingerprint-only service

```pam
auth    requisite    /path/to/pam_lid_block.so
auth    required     pam_fprintd.so
```

- **Lid closed:** the module returns `PAM_AUTHINFO_UNAVAIL`. `requisite` stops the stack, and `pam_authenticate()` returns that code. GDM reports it as "service unavailable", so GNOME Shell does not retry the fingerprint service.
- **Lid open or error:** the module returns `PAM_IGNORE`. `requisite` ignores it and `pam_fprintd.so` runs.

### Fingerprint before password

```pam
auth    [authinfo_unavail=1 default=ignore]    /path/to/pam_lid_block.so
auth    sufficient                             pam_fprintd.so
auth    required                               pam_unix.so
```

- **Lid closed:** `[authinfo_unavail=1]` skips `pam_fprintd.so`, and `pam_unix.so` asks for the password.
- **Lid open or error:** `[default=ignore]` continues to `pam_fprintd.so`.

## How check-lid Uses PAM

### The Rule

```pam
auth    [success=1 default=ignore]    pam_exec.so quiet /path/to/check-lid
auth    sufficient                     pam_fprintd.so
auth    required                       pam_unix.so
```

### Flow Analysis

**Case 1: Lid is CLOSED (check-lid returns 0 = PAM_SUCCESS)**

1. `pam_exec.so` runs `check-lid`, which returns 0
2. `[success=1]` → Skip 1 module (skip fingerprint)
3. Control jumps to `pam_unix.so` (password auth)
4. Result: Fingerprint is skipped, password is requested

**Case 2: Lid is OPEN (check-lid exits 1, pam_exec.so returns PAM_SYSTEM_ERR)**

1. `pam_exec.so` runs `check-lid`, which returns 1
2. `[default=ignore]` → Ignore this result, continue
3. `pam_fprintd.so` is executed (fingerprint auth)
4. Result: Fingerprint authentication proceeds normally

### Why This Works

`pam_exec.so` maps the helper's exit status to a PAM result:
- Exit 0 → `PAM_SUCCESS`
- Any other exit → `PAM_SYSTEM_ERR`

`check-lid` exits:
- 0 when the lid is closed → `PAM_SUCCESS` triggers `[success=1]` to skip fingerprint
- 1 when the lid is open → `PAM_SYSTEM_ERR` triggers `[default=ignore]` to continue

`pam_exec.so` cannot return `PAM_AUTHINFO_UNAVAIL`, so for fingerprint-only services use `pam_lid_block.so`.

## Alternative Patterns

### Using `[success=die]`

```pam
auth    [success=die default=ignore]    pam_exec.so quiet /path/to/check-lid
auth    sufficient                       pam_fprintd.so
```

With `[success=die]`:
- Lid closed → the stack stops and fails (`die` turns `PAM_SUCCESS` into a failure code)
- Lid open → Continue to fingerprint

**Drawback:** the caller sees an ordinary authentication failure. GNOME Shell 51 retries the fingerprint service after each one and clears the password field. Use `pam_lid_block.so` with `requisite` instead.

### Using `sufficient`

```pam
auth    sufficient    pam_exec.so quiet /path/to/check-lid
auth    sufficient    pam_fprintd.so
auth    required      pam_unix.so
```

This is simpler but less flexible:
- Lid closed → `check-lid` succeeds, auth complete
- Lid open → `check-lid` fails, try fingerprint, then password

**Drawback:** If lid is closed, no password is required at all (security concern).

## Debugging PAM

### Test with pamtester

```bash
# Install pamtester (if available)
sudo pamtester sudo $USER authenticate
```

### Check logs

```bash
# View PAM authentication logs
journalctl -t sudo --since "5 minutes ago"
journalctl -t check-lid --since "5 minutes ago"
```

### Add debug output

Temporarily modify PAM rule to see what's happening:

```pam
auth    [success=1 default=ignore]    pam_exec.so /path/to/check-lid --verbose
```

Note: Removing `quiet` will show output to the user during authentication.

## Further Reading

- [Linux-PAM documentation](http://www.linux-pam.org/Linux-PAM-html/)
- [pam.conf(5) man page](https://man7.org/linux/man-pages/man5/pam.conf.5.html)
- [pam_exec(8) man page](https://man7.org/linux/man-pages/man8/pam_exec.8.html)
- `pam_lid_block(8)` man page (`docs/pam_lid_block.8`)
