---
name: any-tech-architect
description: Work with the Any Tech ARCHITECT generator in AmneziaClient, including AmneziaWG config and XRay REALITY client link compatibility, local generation, and deciding whether Architect itself needs changes.
---

# Any Tech ARCHITECT

The [source repository](https://github.com/VAIPROG/Any-Tech-ARCHITECT) contains
the generator used by the [public web app](https://architect.vai-rice.space/).
The source inspected for this guide is
[4.5.2 at `1c1bc847`](https://github.com/VAIPROG/Any-Tech-ARCHITECT/tree/1c1bc8478fbc2344d81f991d8013ca57d637def2).
Record the actual revision used by each integration or compatibility check.

## Locate the generator

- AmneziaWG generation starts at `genCfg` in
  `src/engines/awg/generator/index.ts`. Check `renderConf` in the same
  directory's `render.ts` for the text output. The upstream
  `scripts/awg-gen.sh` is an offline AmneziaWG-only option.
- XRay generation starts at `generateXray` in `src/engines/xray/generate.ts`.
  In `src/engines/xray/render.ts`, `buildClientUri` produces a client link
  when the inputs allow it. `buildServerInbound` produces the server-side
  inbound object.
- The upstream package is private and declares no package exports at the inspected
  revision. `api/v1.json` reports `IN_DEVELOPMENT`. For programmable reuse,
  inspect a local checkout at a known revision and verify the internal entry
  points there before relying on them.

## Check the AmneziaClient boundary

1. Determine whether the task needs a complete client config, a client link,
   or settings for self-hosted generation. Compare the actual export with the
   destination parser or model. Check field support in the target AmneziaClient
   build and its protocol backend.
2. For native imports, start with
   `client/core/controllers/selfhosted/importController.cpp`. Check a complete
   AmneziaWG client `.conf` or XRay `vless://` link through the existing
   import path. If a change touches self-hosted generation, inspect the matching
   configurator and installer before assigning settings to either side.
3. Use synthetic inputs and check which fields survive import and serialization.
   For shared changes, follow the repository's verification rules for native,
   self-hosted, and Premium/Free configs and the Windows and macOS backends that
   consume the fields. Start with `MultipleImportsTest` for import and the relevant
   XRay model or serialization suite when those paths change.

Use the existing upstream as long as its exports or local generator satisfy the
requested work. Consider a separate fork when the required change must be made
and maintained in Architect itself.
