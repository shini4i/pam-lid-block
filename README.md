<h1 align="center">pam-lid-block</h1>

<p align="center">
  <img src="https://github.com/shini4i/pam-lid-block/actions/workflows/qa.yml/badge.svg" alt="QA">
  <img src="https://img.shields.io/github/v/release/shini4i/pam-lid-block" alt="Release">
  <img src="https://img.shields.io/github/license/shini4i/pam-lid-block" alt="GitHub license">
</p>

<p align="center">
  A PAM module and helper utility to skip fingerprint authentication when the laptop lid is closed.
</p>

## The Problem

When using a laptop in clamshell mode (lid closed, external monitor connected):
- Fingerprint scanners are physically inaccessible
- PAM authentication (sudo, polkit, screen lock) waits for fingerprint timeout
- This can block authentication for 10-20+ seconds

## How It Works

Both components query the `LidClosed` property from `systemd-logind` via D-Bus.

**`pam_lid_block.so` (PAM module, recommended):**
- `PAM_AUTHINFO_UNAVAIL` - Lid is **CLOSED** → fingerprint is reported as unavailable
- `PAM_IGNORE` - Lid is **OPEN** or error → proceed with fingerprint

**`check-lid` (helper for `pam_exec.so`):**
- `0` - Lid is **CLOSED** → skip fingerprint
- `1` - Lid is **OPEN** or error → proceed with fingerprint

Fingerprint-only services such as GDM's `gdm-fingerprint` need the module. `pam_exec.so` can only report success or a system error, and GNOME Shell 51 treats each failure as a retry that clears the password field.

## Building

```bash
git clone https://github.com/shini4i/pam-lid-block
cd pam-lid-block

# Option 1: Using Nix
nix develop
task build

# Option 2: Manual
gcc -O2 -Wall -Wextra -fstack-protector-strong -fPIE \
    $(pkg-config --cflags libsystemd) \
    -o check-lid src/check-lid.c \
    -pie $(pkg-config --libs libsystemd)
gcc -O2 -Wall -Wextra -fstack-protector-strong -fPIC -fvisibility=hidden -shared \
    $(pkg-config --cflags libsystemd pam) \
    -o pam_lid_block.so src/pam_lid_block.c \
    $(pkg-config --libs libsystemd pam)
```

**Dependencies:** `libsystemd`, `libpam`, `pkg-config`, `gcc`

`task install` puts `check-lid` in `$PREFIX/bin` and `pam_lid_block.so` in `$PREFIX/lib/security` (default `PREFIX=/usr/local`). PAM does not search that directory, so reference the module by full path.

## PAM Integration

Use the module in your PAM configuration:

```pam
# Fingerprint-only service (e.g. /etc/pam.d/gdm-fingerprint)
auth    requisite                              /path/to/pam_lid_block.so
auth    required                               pam_fprintd.so

# Fingerprint before password (e.g. /etc/pam.d/sudo)
auth    [authinfo_unavail=1 default=ignore]    /path/to/pam_lid_block.so
auth    sufficient                             pam_fprintd.so
auth    required                               pam_unix.so
```

Or `check-lid` through `pam_exec.so`, for services with a password fallback:

```pam
auth    [success=1 default=ignore]    pam_exec.so quiet /path/to/check-lid
auth    sufficient                     pam_fprintd.so
auth    required                       pam_unix.so
```

See [INTEGRATION.md](docs/INTEGRATION.md) for distro-specific guides (NixOS, Arch, Debian, Fedora).

## Usage

```bash
check-lid && echo "Lid closed" || echo "Lid open"
check-lid --verbose  # Debug output
check-lid --help
```

## Why D-Bus?

| Approach | Pros | Cons |
|----------|------|------|
| **D-Bus** | Authoritative, consistent | Requires systemd |
| procfs | No dependencies | Path varies |
| sysfs | Direct hardware access | Path varies |

## Security

- Security-hardened build flags (stack protector, RELRO, FORTIFY_SOURCE; PIE for `check-lid`, PIC with only the `pam_sm_*` symbols exported for the module)
- Runs as the calling user or inside the calling process (no privilege escalation)
- Only reads lid state via D-Bus
- Logs to syslog (`check-lid`: LOG_AUTH facility; module: `pam_syslog`)
- Test-mode hooks are compiled out of release builds

## License

GPL-3.0 - see [LICENSE](LICENSE) for details.
