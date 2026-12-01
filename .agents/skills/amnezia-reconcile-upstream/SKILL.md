---
name: amnezia-reconcile-upstream
description: Reconcile AmneziaClient fork history when upstream dev changes are already accounted for and Git still reports commits behind. Preserve the fork tree and commits while recording upstream ancestry.
---

# Reconcile AmneziaClient Upstream History

1. Follow the Personal Fork and committing rules in [AGENTS.md](../../../AGENTS.md).
   Confirm the target fork branch and obtain a fresh SHA for
   `amnezia-vpn/amnezia-client`'s `dev`. Record the original fork SHA and the
   upstream SHA. Use a clean checkout, isolated from any user edits.
2. Confirm a shared merge base and measure ahead/behind with
   `git rev-list --left-right --count "$fork_sha...$upstream_sha"`. The second
   number is behind. If the upstream SHA is already an ancestor, report zero
   behind and finish.
3. Review upstream changes since the merge base against the current fork. Use
   `git log --left-right --cherry-mark --oneline "$fork_sha...$upstream_sha"` to
   find equivalent patches, then confirm the current behavior. Account for each
   upstream change as carried over, replaced by equivalent fork behavior, or
   explicitly approved for omission. If any change remains unassessed or needs
   implementation, switch to [upstream synchronization](../amnezia-sync-upstream/SKILL.md).
   If the merge base is missing, resolve shallow history or confirm the source
   before proceeding.
4. With the approved plan, prepare an ancestry-only merge with HEAD at the
   original fork SHA. `--no-ff` also preserves the fork tree when a fast-forward
   is possible. The `ours` merge strategy preserves the entire current tree.

   ```sh
   git merge --no-commit --no-ff -s ours "$upstream_sha"
   git diff --cached --exit-code "$fork_sha" --
   git diff --exit-code --
   ```

   Both diffs must be empty. Confirm `MERGE_HEAD` equals the pinned upstream
   SHA. Create the merge commit only when authorized by the user. Record why
   the upstream changes were already accounted for and identify any approved
   omissions in the proposed commit message.
5. After committing, verify that both original SHAs are ancestors, the tree
   matches the original fork tree, and the second count is zero.

   ```sh
   git merge-base --is-ancestor "$fork_sha" HEAD
   git merge-base --is-ancestor "$upstream_sha" HEAD
   git diff --exit-code "$fork_sha" HEAD --
   git rev-list --left-right --count "HEAD...$upstream_sha"
   ```

Report the pinned SHAs, ahead/behind before and after, and whether the merge
is pending, committed locally, or published. A pending merge leaves the
branch's behind count unchanged. Ahead can remain nonzero. After an authorized
push to the fork, compare refreshed remote refs before reporting the result
on GitHub. If upstream advanced, assess the new commits before including them
in the merge.
