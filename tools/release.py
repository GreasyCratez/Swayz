#!/usr/bin/env python3
"""Make the GitHub release files and the catalog pull-request text for the OpenMPC plugin catalog.

    python tools/release.py                 every catalog entry in catalog/*.json
    python tools/release.py --id <id>       just that one (a repo that ships more than one plugin)
    python tools/release.py --check-only    check the entries and the built folders, make nothing
    python tools/release.py --from <dir>    pack <dir> (a "GreasyCratez - VST - <Name>" folder, e.g. the copy that was
                                            tested on the MPC) instead of build/; says if it differs from build/

Run tools/build_all.py first: this packs what it built. For each catalog/<id>.json it finds the plugin folder whose
plugin.json "name" matches the entry, then uses open-mpc's own tools (https://github.com/open-mpc/mpc-vst-plugins,
cloned once into <sdk>/.sdk-tools/open-mpc at OPENMPC_COMMIT below):

  tools/sdk_release.py     SDK folder -> <Name>-<v>-mpc-armv7.zip (32-bit MPCs) + <Name>-<v>-mpc-aarch64.zip (64-bit)
  tools/catalog_check.py   --catalog on both zips (the check the catalog runs; it must say OK)
  tools/sdk_zip.py         <Name>-<v>-mpc-sdk.zip: the one folder to copy into "VST2 Plugins" by hand

and writes release/<id>/: the three zips, SHA256SUMS.txt, catalog_check.txt and catalog-pr.md (the pull-request text
with the check output and checksums filled in). Nothing is uploaded or pushed: see docs/RELEASING.md for the rest.

Standard library only; works on Windows, macOS and Linux. The SDK is the folder two levels up (<sdk>/plugins/<this>),
or set MPC_SDK=/path/to/mpc-plugin-builder-sdk.
"""
import argparse
import fnmatch
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

OPENMPC_URL = "https://github.com/open-mpc/mpc-vst-plugins.git"
OPENMPC_COMMIT = "b0e836fe4e7c7c5c81fafe504a53109d7cee44ae"   # open-mpc/mpc-vst-plugins main, 2026-12-15

# Extra options for open-mpc's release.py, per catalog id (e.g. --user-data for files the plugin keeps outside its
# folder, --requires "..." for a hardware requirement). Most plugins need none.
EXTRA = {}

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
OPENMPC = os.path.join(SDK, ".sdk-tools", "open-mpc")
ID_RE = re.compile(r"^[a-z0-9]+(-[a-z0-9]+)*$")
ALLOWED = {"id", "name", "author", "repo", "kind", "license", "summary", "style", "tags", "screenshot", "asset_pattern",
           "youtube", "tip", "homepage", "source_available", "collection", "previous_repos", "min_os", "depends",
           "conflicts"}


def fail(msg):
    sys.exit("release.py: " + msg)


def run(cmd, **kw):
    print("   $ " + " ".join('"%s"' % c if " " in c else c for c in cmd), flush=True)
    r = subprocess.run(cmd, **kw)
    if r.returncode:
        fail("command failed (exit %d)" % r.returncode)
    return r


def plugin_folders():
    """Every folder in this repo with a plugin.json: the repo root and any companion plugin beside it."""
    out = []
    for pj in [os.path.join(PROJ, "plugin.json")] + sorted(glob.glob(os.path.join(PROJ, "*", "plugin.json"))):
        if os.path.isfile(pj):
            with open(pj, encoding="utf-8") as f:
                out.append((os.path.dirname(pj), json.load(f)))
    return out


def load_entries():
    entries = []
    for path in sorted(glob.glob(os.path.join(PROJ, "catalog", "*.json"))):
        with open(path, encoding="utf-8") as f:
            e = json.load(f)
        name = os.path.splitext(os.path.basename(path))[0]
        problems = []
        if e.get("id") != name:
            problems.append("id %r must equal the file name %r" % (e.get("id"), name))
        if not ID_RE.match(e.get("id", "")):
            problems.append("id must be lowercase letters, digits and single hyphens")
        for k in ("id", "name", "author", "repo", "kind", "license", "summary"):
            if not isinstance(e.get(k), str) or not e[k].strip():
                problems.append("missing %s" % k)
        if len(e.get("summary", "")) > 350:
            problems.append("summary is %d characters (max 350)" % len(e["summary"]))
        if any(ord(c) > 126 for c in e.get("summary", "")):
            problems.append("summary has non-ASCII characters (use plain ASCII punctuation)")
        if len(e.get("tags", [])) > 8:
            problems.append("more than 8 tags")
        if e.get("kind") not in ("instrument", "effect", "addin"):
            problems.append("kind must be instrument, effect or addin")
        extra = set(e) - ALLOWED
        if extra:
            problems.append("fields the catalog does not take (or only maintainers set): %s" % ", ".join(sorted(extra)))
        shot = e.get("screenshot", "")
        if shot and not re.match(r"^https://raw\.githubusercontent\.com/%s/[^/]+/" % re.escape(e.get("repo", "")), shot):
            problems.append("screenshot must be a raw.githubusercontent.com URL in %s" % e.get("repo"))
        if re.search(r"/(main|master|HEAD|dev)/", shot):
            problems.append("screenshot is pinned to a branch; pin it to the release tag")
        if problems:
            fail("catalog/%s.json:\n  - %s" % (name, "\n  - ".join(problems)))
        entries.append(e)
    if not entries:
        fail("no catalog/*.json entry in %s" % PROJ)
    return entries


def ensure_openmpc():
    if not os.path.isdir(os.path.join(OPENMPC, "tools")):
        print("== fetching open-mpc tools @ %s" % OPENMPC_COMMIT[:12], flush=True)
        os.makedirs(os.path.dirname(OPENMPC), exist_ok=True)
        run(["git", "clone", "-q", "--filter=blob:limit=2m", OPENMPC_URL, OPENMPC])
    head = subprocess.run(["git", "-C", OPENMPC, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if head != OPENMPC_COMMIT:
        subprocess.run(["git", "-C", OPENMPC, "fetch", "-q", "origin"])
        run(["git", "-C", OPENMPC, "checkout", "-q", OPENMPC_COMMIT])


def registry_check(entries):
    """open-mpc's own entry check (catalog_build.check_entry at OPENMPC_COMMIT), the one the catalog pull request's
    pre-check runs: since 2026-12-07 every tag must be in catalog/tags.json (aliases, retired tags and a tag equal to
    the entry's kind or style are refused, and there is a minimum and maximum count). Our own checks above do not know
    that vocabulary; Puddlez's PR #1455 failed on "random-modulation" (2026-12-08). Fails before anything is made."""
    sys.path.insert(0, os.path.join(OPENMPC, "tools"))
    try:
        import catalog_build
    except Exception as x:   # an old pin without it: say so instead of passing silently
        fail("cannot load open-mpc's catalog_build.py (%s): move OPENMPC_COMMIT to open-mpc main" % x)
    if not os.path.isfile(os.path.join(OPENMPC, "catalog", "tags.json")):
        fail("OPENMPC_COMMIT %s predates catalog/tags.json (2026-12-07): move it to open-mpc main" % OPENMPC_COMMIT[:12])
    for e in entries:
        problems = catalog_build.check_entry(e, e["id"] + ".json")
        if problems:
            fail("catalog/%s.json fails open-mpc's registry check (catalog/tags.json is the tag list):\n  - %s"
                 % (e["id"], "\n  - ".join(problems)))
        print("OK  %-18s registry check (tags in catalog/tags.json)" % e["id"])


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def compare_trees(a, b):
    """Relative paths that differ between two plugin folders (LICENSE / NOTICE, which release.py adds, are skipped)."""
    def files(root):
        out = {}
        for d, _, fs in os.walk(root):
            for f in fs:
                rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, "/")
                if rel not in ("LICENSE", "NOTICE"):
                    out[rel] = sha256(os.path.join(d, f))
        return out
    fa, fb = files(a), files(b)
    return sorted(k for k in set(fa) | set(fb) if fa.get(k) != fb.get(k))


def tested_line(entry, version, multi):
    path = os.path.join(PROJ, "tested.json")
    if not os.path.isfile(path):
        return None
    with open(path, encoding="utf-8") as f:
        recs = json.load(f)
    for r in recs:
        if r.get("version") == version and (r.get("id") == entry["id"] or (not multi and "id" not in r)):
            return "%s, MPC OS %s, %s" % (r["device"], r["firmware"], r["date"])
    return None


def pr_text(e, version, tag, zips, checks, sums, tested):
    shots = e.get("screenshot", "")
    dev = ("Device: %s (in the plugin repo's `tested.json`)." % tested) if tested else \
          "Offline only: not yet run on an MPC for this version (no `tested.json` record, so it lists as Listed)."
    listed = os.path.isfile(os.path.join(OPENMPC, "catalog", "plugins", e["id"] + ".json"))
    return """Title: {verb} {name} ({id})

## What and why

{verbs} `catalog/plugins/{id}.json`: {name}. {summary}

Source: https://github.com/{repo} ({license}). Built with Akai's MPC Plugin SDK; the release zips were made with this
repo's `tools/sdk_release.py` (open-mpc @ {pin}) from the SDK folder.

Release: https://github.com/{repo}/releases/tag/{tag}

`tools/catalog_check.py --catalog --expect-id {id} --expect-repo {repo}`:
```
{checks}
```

SHA-256:
```
{sums}
```
(The release also carries `{sdkzip}`, made with `tools/sdk_zip.py`, for copying by hand.)

{dev}

## Checks
- [x] Offline first: the plugin repo's own tests (DSP checks, Akai SDK validation + host_sim{linux}); skin previewed offline
- [{dv}] Device-verified, or marked "offline only" above (device, MPC OS version, date)
- [x] Catalog-conformant (`catalog_check.py --catalog` OK, above)
- [ ] No manufacturer names or logos in the skin art, screenshot or plugin name (descriptive "X-style" in summary/tags is fine)
- [{dv}] New catalog entry: `tested.json` in the plugin repo with device and MPC OS version, to be Verified
- [x] Opened from a topic branch, one entry, check output and SHA-256 above, screenshot pinned to tag `{tag}`{shotnote}
- [x] No docs needed: {verbl} one catalog entry only
- [x] Repo stays device-generic (no IPs, serials, Akai stock skin files or Steinberg SDK)
""".format(verb="Update" if listed else "Add", verbl="updates" if listed else "adds", verbs="Updates" if listed else "Adds", name=e["name"], id=e["id"], summary=e["summary"], repo=e["repo"], license=e["license"], pin=OPENMPC_COMMIT[:7],
           tag=tag, checks="\n".join(checks), sums="\n".join(sums), sdkzip=os.path.basename(zips[-1]), dev=dev,
           dv="x" if tested else " ", linux=", Linux sanitizer + end-to-end checks" if os.path.isfile(
               os.path.join(HERE, "check_linux.sh")) else "",
           shotnote="" if ("/%s/" % tag) in shots else "  **(screenshot URL is not pinned to %s yet: fix it)**" % tag)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--id", help="only this catalog entry")
    ap.add_argument("--check-only", action="store_true", help="check the entries and built folders, make nothing")
    ap.add_argument("--from", dest="src", help="pack this plugin folder instead of build/ (one catalog entry only)")
    a = ap.parse_args()

    entries = load_entries()
    multi = len(entries) > 1
    if a.id:
        entries = [e for e in entries if e["id"] == a.id] or fail("no catalog/%s.json" % a.id)
    folders = plugin_folders()

    jobs = []
    for e in entries:
        match = [(d, pj) for d, pj in folders if pj.get("name") == e["name"]]
        if len(match) != 1:
            fail("catalog/%s.json: name %r matches %d plugin.json files (need exactly one)" % (e["id"], e["name"], len(match)))
        d, pj = match[0]
        built = os.path.join(d, "build", "%s - VST - %s" % (pj["manufacturer"], pj["name"]))
        if a.src:
            if len(entries) != 1:
                fail("--from packs one plugin: add --id <id>")
            src = os.path.abspath(a.src)
            with open(os.path.join(src, "plugin.json"), encoding="utf-8") as f:
                spj = json.load(f)
            if (spj.get("name"), spj.get("manufacturer"), spj.get("uid")) != (pj["name"], pj["manufacturer"], pj["uid"]):
                fail("%s is not %s by %s (uid %s)" % (src, pj["name"], pj["manufacturer"], pj["uid"]))
            if spj.get("version") != pj["version"]:
                fail("%s is version %s, plugin.json says %s" % (src, spj.get("version"), pj["version"]))
            if os.path.isfile(os.path.join(built, "plugin.json")):
                diff = compare_trees(built, src)
                print("   --from: %s" % ("byte-identical to build/" if not diff else
                                         "differs from build/ in: " + ", ".join(diff)))
            built = src
        if not os.path.isfile(os.path.join(built, "plugin.json")):
            fail("%s is not built: run python tools/build_all.py first" % built)
        for need in (os.path.join("Plugin Skins", "TUI.json"), "version.xml"):
            if not os.path.isfile(os.path.join(built, need)):
                fail("%s has no %s (the catalog refuses a plugin without a skin)" % (built, need))
        if pj.get("license") != e["license"]:
            fail("catalog/%s.json license %r differs from plugin.json %r" % (e["id"], e["license"], pj.get("license")))
        version = pj["version"]
        tag = ("%s-v%s" % (e["id"], version)) if multi else ("v%s" % version)
        jobs.append((e, built, version, tag))
        if multi:   # several plugins share this repo: each entry needs an asset_pattern that picks only its own zip
            pat = e.get("asset_pattern") or fail("catalog/%s.json needs an asset_pattern (this repo ships %d plugins)"
                                                 % (e["id"], len(load_entries())))
            for other in load_entries():
                stem = re.sub(r"[^A-Za-z0-9]+", "-", other["name"]).strip("-")
                hit = fnmatch.fnmatch("%s-%s-mpc-armv7.zip" % (stem, version), pat)
                if hit != (other["id"] == e["id"]):
                    fail("catalog/%s.json asset_pattern %r %s %s's zips" % (e["id"], pat, "matches" if hit else "misses",
                                                                             other["id"]))
        print("OK  %-18s %s %s  (tag %s)" % (e["id"], pj["name"], version, tag))
    ensure_openmpc()
    registry_check(entries)
    if a.check_only:
        return

    tools = os.path.join(OPENMPC, "tools")
    for e, built, version, tag in jobs:
        out = os.path.join(PROJ, "release", e["id"])
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        stem = re.sub(r"[^A-Za-z0-9]+", "-", e["name"]).strip("-")
        print("\n== %s %s -> release/%s" % (e["id"], version, e["id"]), flush=True)
        for doc in ("LICENSE", "NOTICE"):   # the licence text travels inside every zip (the catalog pre-check looks)
            if os.path.isfile(os.path.join(PROJ, doc)):
                shutil.copyfile(os.path.join(PROJ, doc), os.path.join(built, doc))
        cmd = [sys.executable, os.path.join(tools, "sdk_release.py"), built, "--version", version, "--id", e["id"],
               "--repo", e["repo"], "--license", e["license"], "-o", out]
        extra = list(EXTRA.get(e["id"], []))
        if multi:
            extra += ["--asset-name", stem]
        if extra:
            cmd += ["--"] + extra
        run(cmd)
        zips = [os.path.join(out, "%s-%s-mpc-%s.zip" % (stem, version, arch)) for arch in ("armv7", "aarch64")]
        zips = [z for z in zips if os.path.isfile(z)] or fail("sdk_release.py made no zips in %s" % out)
        checks = []
        for z in zips:
            r = subprocess.run([sys.executable, os.path.join(tools, "catalog_check.py"), z, "--catalog",
                                "--expect-id", e["id"], "--expect-repo", e["repo"]], capture_output=True, text=True)
            line = (r.stdout + r.stderr).strip()
            print(line)
            checks += ["%s: %s" % (os.path.basename(z), l) for l in (line.splitlines() or ["(no output)"])]
            if r.returncode:
                fail("catalog_check.py failed on %s" % z)
        sdkzip = os.path.join(out, "%s-%s-mpc-sdk.zip" % (stem, version))
        run([sys.executable, os.path.join(tools, "sdk_zip.py"), sdkzip] + zips)
        zips.append(sdkzip)
        sums = ["%s  %s" % (sha256(z), os.path.basename(z)) for z in zips]
        with open(os.path.join(out, "SHA256SUMS.txt"), "w", newline="\n") as f:
            f.write("\n".join(sums) + "\n")
        with open(os.path.join(out, "catalog_check.txt"), "w", newline="\n") as f:
            f.write("\n".join(checks) + "\n")
        with open(os.path.join(out, "catalog-pr.md"), "w", newline="\n") as f:
            f.write(pr_text(e, version, tag, zips, checks, sums[:-1], tested_line(e, version, multi)))
        print("\n".join(sums))
    print("\nDone. Next: docs/RELEASING.md (tag, GitHub release with these zips, then the catalog pull request).")


if __name__ == "__main__":
    main()
