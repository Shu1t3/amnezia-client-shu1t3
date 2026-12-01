---
name: amnezia-sync-upstream
description: Evaluate or integrate AmneziaVPN upstream dev changes into the personal AmneziaClient fork. Preserve the fork's Windows and macOS behavior, assess release compatibility, and verify merged Git ancestry.
---

# Sync AmneziaClient With Upstream

1. Follow the Personal Fork workflow in [AGENTS.md](../../../AGENTS.md) and
   the [project goals](../../../docs/PROJECT_GOALS.md). Confirm the fork
   target and fetch `dev` from the official `amnezia-vpn/amnezia-client`
   repository. Record the original fork SHA, the fetched upstream SHA, their
   merge base, and the latest official release tag. Use the release to check
   compatibility and the pinned `dev` SHA as the integration base. If the fetch
   fails, identify any cached refs used and report their freshness as unverified.
2. Compare both branches from the merge base. For
   `git rev-list --left-right --count "$fork_sha...$upstream_sha"`, the counts
   are fork ahead then behind. Review the upstream changes and overlapping
   fork work. Use `--cherry-mark` to locate equivalent patches and inspect the
   current files where behavior may have diverged. If there is no merge base,
   confirm the source and resolve shallow history before integrating.
3. Plan which changes to accept, adapt, or omit and give the reason for
   material decisions. Account for dependencies among changes, affected
   Windows and macOS backends, core contracts, and inherited GitHub Actions
   workflows. Follow the version rules in [AGENTS.md](../../../AGENTS.md).
   If the current fork already accounts for every upstream change, use
   [upstream history reconciliation](../amnezia-reconcile-upstream/SKILL.md).
4. After plan approval, integrate in a clean checkout without disturbing user
   edits. Prefer a normal merge, reviewing auto-merged changes as well as
   conflicts. For diverged branches or selective integration, use
   `git merge --no-commit --no-ff "$upstream_sha"` so the result can be checked
   before committing. A fast-forward is suitable when the fork is an ancestor
   and the upstream tree is accepted in full. Resolve conflicts according to
   the approved decisions and review the result against the original fork SHA.
   Cherry-picked patches need a merge if the upstream SHA remains outside the
   fork's ancestry.
5. Run [change verification](../amnezia-verify-changes/SKILL.md) on the
   integrated diff. Follow the repository's commit and push authorization
   rules. After the integration is committed, verify that
   `git merge-base --is-ancestor "$upstream_sha" HEAD` succeeds and
   `git rev-list --left-right --count "HEAD...$upstream_sha"` reports zero
   behind. Verify the resulting tree against the planned integration.

Report the target branch, pinned upstream SHA, release baseline, material
integration decisions, checks run, and ahead/behind before and after. Specify
whether the result is pending, local, or published. Before an authorized push,
refresh the refs and account for any new commits. Verify the remote count from
refreshed refs after publishing.
