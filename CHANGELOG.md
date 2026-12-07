# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.2.0] - 2026-12-07

### Added

- Add the `pam_lid_block.so` PAM module, which returns `PAM_AUTHINFO_UNAVAIL` while the lid is closed and `PAM_IGNORE` otherwise
- Add the `pam_lid_block(8)` man page
- Install the module to `$PREFIX/lib/security` and its man page with `task install`
- Publish `pam_lid_block.so` as a release asset

### Changed

- Recommend `pam_lid_block.so` with `requisite` for fingerprint-only services such as `gdm-fingerprint`, whose `pam_exec.so` setup makes GNOME Shell 51 clear the password field in a loop while the lid is closed

### Fixed

- Correct the PAM control flag guide: `[success=die]` fails the stack rather than granting access, and `pam_exec.so` reports a non-zero exit as `PAM_SYSTEM_ERR`

### Security

- Build the released `check-lid` without test hooks; the v0.1.0 asset honoured `CHECK_LID_TEST_*` environment variables that force the reported lid state

[Unreleased]: https://github.com/shini4i/pam-lid-block/compare/v0.2.0...HEAD
[0.2.0]: https://github.com/shini4i/pam-lid-block/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/shini4i/pam-lid-block/releases/tag/v0.1.0
