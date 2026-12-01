# Project Goals

- Maintain a personal fork of the AmneziaVPN desktop client for Windows and
  macOS, provided as is. Build and verify locally. Never open pull requests
  against the original project.
- Keep the fork compatible with the latest official release of the original
  [AmneziaVPN client](https://github.com/amnezia-vpn/amnezia-client/releases).
  Preserve config and import formats, stored settings, client-service IPC,
  gateway APIs and protocol behavior.
- Use the upstream development branch as the synchronization base. Keep the
  fork's delta small by preferring plugins and existing extension points and
  minimizing integration changes in shared code. Prefer Rust for plugins when
  the architecture and local builds on Windows and macOS allow it.
- Use Any Tech ARCHITECT as the selected configuration generator. Treat it as
  a separate upstream project and prefer the existing native import path for
  complete client exports.

## Criteria for Future Analysis

- **Core contracts.** Identify the affected contracts and how to verify
  compatibility with the latest official release. For shared config, import
  or connection code, account for self-hosted, Premium/Free and native configs.
- **Windows and macOS.** Identify the affected backends and shared
  dependencies on both platforms. State which local builds and behavior
  checks are needed on each platform.
- **Upstream synchronization.** Identify the affected shared code and existing
  extension points. Assess whether a plugin can keep the integration small and
  where the fork's delta may conflict with updates to the upstream development
  branch.
