# Releasing Swayz

How a version goes from this folder to the [OpenMPC catalog](https://open-mpc.github.io/) and its Plugin Manager.
The rules come from [open-mpc/mpc-vst-plugins](https://github.com/open-mpc/mpc-vst-plugins) (`docs/CATALOG.md`,
`docs/CATALOG_SPEC.md`, `docs/RELEASING.md`, `docs/POLICY.md` and the pull-request template). Read them again if
something here disagrees: theirs win.

| | |
|---|---|
| Catalog id | `swayz` (never changes) |
| Repo | [GreasyCratez/Swayz](https://github.com/GreasyCratez/Swayz) |
| Catalog entry | [catalog/swayz.json](../catalog/swayz.json), the file that goes into `catalog/plugins/` upstream |
| Tag | `v<version>`, e.g. `v1.1.0` |
| Licence | MIT ([LICENSE](../LICENSE)); `release.py` copies it into every zip |

## Never change

The plugin `uid` (`G4NC`), the `.so` name (`swayz`), the catalog id, and the order of the parameters (only add at the
end). Versions are `X.Y.Z`: Z for fixes, Y for new parameters or pages, X only if parameter indices ever change.

## Steps

1. **Version.** Set `version` in `plugin.json`. Add a line to the README's changes if there is one.
2. **Build and test.** `python tools/build_all.py` must end with host_sim `Result: PASS` and `0 errors`.
   On Linux / WSL, `tools/check_linux.sh` must end with `all Linux checks passed`.
3. **On the MPC (for Verified).** Install the built folder, try it, then add a line to [tested.json](../tested.json):
   `{ "version": "1.1.0", "device": "MPC Key 61", "firmware": "3.10.1.12", "date": "YYYY-MM-DD" }`.
   `version` must be the release you are about to publish. A 64-bit MPC test needs `(Gen2)` in `device`.
   No device test means the plugin lists as Listed (no badge), not Verified. Never record a test that did not happen.
4. **Screenshot.** `docs/screenshots/swayz.png` shows the plugin's MPC page (2:1 is ideal, e.g. 1280 x 640), with no
   manufacturer names or logos. Pin the `screenshot` URL in `catalog/swayz.json` to the new tag.
5. **Release files.** `python tools/release.py` checks the catalog entry, then makes `release/swayz/`:
   `Swayz-<v>-mpc-armv7.zip` (32-bit MPCs), `Swayz-<v>-mpc-aarch64.zip` (64-bit MPCs),
   `Swayz-<v>-mpc-sdk.zip` (one folder for copying by hand), `SHA256SUMS.txt`, `catalog_check.txt` (must say
   `OK` twice) and `catalog-pr.md` (the pull-request text). It uses open-mpc's own tools, pinned in `OPENMPC_COMMIT`;
   move the pin to open-mpc's current `main` before each release.
6. **Commit, tag, push.** Commit, then `git tag v<version>` and push the branch and the tag.
7. **GitHub release.** Make a release from the tag (not a draft, not a prerelease, unless it is a beta) and attach all
   three zips **before** opening the catalog pull request, or the catalog's CI finds nothing.
8. **Catalog pull request.** In your fork of `open-mpc/mpc-vst-plugins`, make a topic branch (not `main`), copy
   `catalog/swayz.json` to `catalog/plugins/swayz.json`, and open the pull request with `catalog-pr.md` as its
   text. One entry per pull request, and nothing outside `catalog/plugins/`. Tick the template's boxes honestly.

## Catalog rules worth remembering

* `summary`: at most 350 characters, plain ASCII, describes the plugin (no marketing, no credits). "X-style" is fine;
  a manufacturer's name in the plugin name, skin art or screenshot is not.
* Only claim the testing you did: "tested on" needs a `tested.json` record.
* No ROMs, firmware, samples you have no rights to, Akai stock skin files or Steinberg SDK code, in the repo or the zips.
  Keep IP addresses and serial numbers out of the repo.
* Do not set the maintainer-only fields (`tier`, `featured`, `flags_reviewed`, `devices`, `retire`), and never put
  versions or checksums in the entry.
