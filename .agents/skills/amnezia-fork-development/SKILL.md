---
name: amnezia-fork-development
description: Plan, obtain approval for, and hand off any change to the personal AmneziaClient fork, including Windows and macOS changes, plugins, upstream compatibility, and local builds.
---

# AmneziaClient Fork Development

Read the Personal Fork section in the repository's `AGENTS.md`. Use the
planning chat for read-only inspection, questions and plan approval. Use a
new chat for implementation.

## Plan and obtain approval

1. Define the expected behavior and scope. Check which existing contracts
   are relevant and identify the latest official upstream release by tag or
   commit. For synchronization work, identify the upstream development
   revision separately and plan how to preserve the fork's changes.
2. Look for an existing extension point or a small adapter. Describe the
   boundary and the changes required in shared code. When proposing a Rust
   plugin, account for the interface with C++/Qt, any resource ownership
   across that interface, and local builds on Windows and macOS. Explain
   architectural constraints if a plugin or Rust is impractical.
3. Specify how to verify the affected contracts and behavior locally on each
   supported target. For platform cleanup, name the targets and shared
   dependencies affected. For workflow cleanup, identify the files or
   triggers to remove. Ask the user to resolve any ambiguity, including gaps
   in access to a required build or test platform.
4. Present the resolved plan and wait for explicit approval. Review or
   discussion of a draft does not approve implementation.

## Hand off and implement

1. Open a new Codex chat without the planning transcript. Pass the approved
   plan, resolved decisions, repository location, branch or worktree, upstream
   baseline, and completion checks. Choose the model, reasoning effort, and
   investigation depth that fit the work.
2. Start a goal in that chat whose completion criteria match the approved
   plan. If a new ambiguity or scope change arises, pause and ask the user.
   Resume only after the user approves the resolution.
   Increase the last component of `AMNEZIA_FORK_VERSION` once per approved
   set of application changes. For upstream synchronization alone, keep the
   fork version and update the displayed AmneziaVPN equivalent through
   `AMNEZIAVPN_VERSION`.
3. Inspect the final diff and run the approved local checks. Report which
   targets and contracts were verified and any remaining limitations. Mark the
   goal complete when its agreed criteria are met.
