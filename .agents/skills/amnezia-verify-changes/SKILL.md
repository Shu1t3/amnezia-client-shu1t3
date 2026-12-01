---
name: amnezia-verify-changes
description: Verify AmneziaClient fork changes using diff-driven local builds, Qt tests, QML runtime checks, and affected Windows and macOS contracts. Use after implementation or for verification-only requests.
---

# Verify AmneziaClient Changes

Identify the baseline and review the diff, including staged, unstaged, and
relevant untracked files. Use the approved plan to establish expected behavior
and apply the Essential Commands and Which Check When sections of
[AGENTS.md](../../../AGENTS.md). Use existing build output when its configuration
matches the change. Inspect `client/tests/CMakeLists.txt` to identify existing
test targets. Run applicable rows together when a change spans multiple areas.

| Change | Local verification |
| --- | --- |
| C++ | Build affected targets. If the change touches covered code, configure with `AMNEZIA_BUILD_TESTS=ON`, build the relevant test targets, and run them with `ctest --test-dir <build>/client/tests --output-on-failure -R '<test-regex>'`. Confirm that the regex selected the intended tests. |
| QML | Build and open every changed page and any page using a changed component. If the app cannot run, use the QML engine to load affected files with the required modules and resource paths. Record which screens were exercised and any runtime checks left unverified. |
| Protocol config, import, connection | Exercise self-hosted, Premium/Free, and native configs through affected Windows and macOS backends. Check applicable config formats, stored settings, client-service IPC, gateway APIs, and protocol behavior against the approved compatibility baseline. Keep fixtures and logs within the repository's privacy rules. |
| CMake, Conan recipes, app icon | Reconfigure in a clean build directory with the platform's Qt and Conan configuration, then build the affected targets. |
| Translations | Run `lrelease` for every `.ts` file and confirm matching finished string counts and zero unfinished entries. |
| Documentation or skills only | Check affected links and formatting. Validate new or changed skills with the skill creator validator when available. |

Finish with a review of the diff and `git diff --check`. During implementation,
diagnose and fix failures caused by the change, then rerun the affected checks.
For verification-only requests, report failures and leave the files intact.
Report commands, outcomes, and platforms exercised. Identify skipped or
blocked checks by platform and affected behavior, including the missing
toolchain, host, or fixture.
