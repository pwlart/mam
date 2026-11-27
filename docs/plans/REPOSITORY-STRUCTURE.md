# Standalone repository structure

27 November 2026. The maintainer confirmed the portable-map console works
and requested a permanent latest launcher, a home for architecture and one
place for MAM plans. The existing local Release is the initial selection.
The executable carries the build identity it had when tested.

| Location | Owner and contents |
| --- | --- |
| [MAM_LATEST.command](../../MAM_LATEST.command) | Stable Finder entry to the selected tested console |
| [launch](../../launch/releases.json) | Named local releases and executable entry points. Build artifacts are generated under ignored build directories. |
| [Documentation](../README.md) | Build, operating, file-format and contributor guides |
| [Architecture](../architecture/README.md) | Engine, console, threading, ownership, timing and design contracts |
| [Plans](README.md) | Roadmap and each MAM implementation plan |
| [Handover](../HANDOVER.md), [decisions](../decisions/README.md), [verification](../verification/README.md) | Current pickup, rationale and scoped evidence |

## Work from a separate directory

From a MAM checkout, choose an unused sibling directory on your Mac:

```sh
bash tools/standalone_checkout.sh "$HOME/Music/mam"
```

The [checkout helper](../../tools/standalone_checkout.sh) copies committed
branches and tags into an independent Git object store, restores the hosting
remote when the source has one, and prepares the selected release there.
It preserves repository-local author name and email when configured. The
original checkout and its historical builds remain available to its existing
consumers. New MAM development can start in the new directory. Local edits,
other generated builds and untracked files belong to their original checkout.

## Migration and verification

1. Inventory existing plans, contracts, named apps and consuming launchers.
   Preserve the production project's source permissions, media, raw captures
   and historical render/build records with that project.
2. Move MAM documents to their canonical directories. Rebase relative links
   and leave small forwarding pages at established document paths. Keep file
   formats and schema locations stable.
3. Register each named local console by its clean source revision and build
   directory. Point latest to the maintainer-tested entry. Historical launchers
   delegate by name. Opening must fail if the selected bundle is missing,
   unsigned, damaged or identifies a different revision.
4. From an independent local clone in a path containing spaces, check the
   docs, build the selected historical revision, verify the embedded identities
   and signature, and exercise opening through a stub. Run the native and Swift
   fixtures there. The user’s checkout and historical binaries retain their paths.
5. For subsequent promotions, add a named record, prepare and verify it,
   record the maintainer’s review, then change the catalog’s latest field.
   Reverting that single field selects the previous tested app. The [launcher
   guide](../LAUNCHERS.md) gives the commands.

Downstream projects can link a stable launcher or choose a named revision for
reproduction. Each project keeps its own integration checkpoints. A new MAM
plan starts in this repository even when another project requests the change.
