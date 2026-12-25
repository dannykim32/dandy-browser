#!/usr/bin/env python3
"""Stage, Developer ID sign, notarize, and seal a standalone macOS ZIP.

Signing reuses the pinned Chromium per-component entitlements and signing order.
Authentication uses a named notarytool Keychain profile, never a password argument.
"""

import argparse
import asyncio
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile

import dandy_updates
from chromium import APP_NAME, BUNDLE_ID, DATA_DIRECTORY, ROOT, Checkout, SetupError, install_model_client_resources
from provenance import RECORD_NAME, bundle_digest, signing_helpers, verify_build_record

MACHO = {b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xcf", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca"}


def run(*args, capture=False):
    return subprocess.run([str(a) for a in args], check=True, text=True,
                          capture_output=capture).stdout


def inspect_bundle(bundle):
    bundle = bundle.resolve()
    info = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
    if (info.get("CFBundleIdentifier") != BUNDLE_ID
            or info.get("CrProductDirName") != DATA_DIRECTORY):
        raise SetupError("Unexpected app or profile identity")
    count = 0
    seen = set()
    with tempfile.TemporaryDirectory(prefix="dandy-verify-") as temp:
        for path in bundle.rglob("*"):
            if path.is_symlink() and not path.resolve().is_relative_to(bundle):
                raise SetupError("Bundle symlink escapes: " + str(path.relative_to(bundle)))
            if not path.is_file() or path.resolve() in seen:
                continue
            seen.add(path.resolve())
            with path.open("rb") as stream:
                if stream.read(4) not in MACHO:
                    continue
            count += 1
            # otool interprets parentheses in helper names as archive syntax.
            probe = Path(temp) / f"{count}.macho"
            shutil.copyfile(path, probe)
            deps = run("otool", "-L", probe, capture=True).splitlines()[1:]
            for dep in deps:
                # otool prints a new, unindented heading for each slice of
                # a universal binary. Inspect dependencies in every slice.
                if dep.startswith(f"{probe} (architecture ") and dep.endswith("):"):
                    continue
                target = dep.strip().split(" (", 1)[0]
                if target.startswith("/") and not target.startswith(("/System/", "/usr/lib/")):
                    raise SetupError("Non-system absolute dependency: " + target)
            loads = run("otool", "-l", probe, capture=True).splitlines()
            for index, line in enumerate(loads):
                if line.strip() == "cmd LC_RPATH":
                    target = loads[index + 2].strip().removeprefix("path ").split(" (", 1)[0]
                    if target.startswith("/") and not target.startswith(("/System/", "/usr/lib/")):
                        raise SetupError("Non-system absolute rpath: " + target)
    if count < 2:
        raise SetupError("No standalone browser framework/helpers found")
    return {"version": info["CFBundleShortVersionString"], "bundle_id": BUNDLE_ID,
            "mach_o_count": count}


def save(stage, record):
    (stage / "release.json").write_text(json.dumps(record, indent=2) + "\n")


def verify_signed(bundle):
    run("codesign", "--verify", "--deep", "--strict", bundle)
    teams = set()
    for app in [bundle, *bundle.rglob("*.app")]:
        result = subprocess.run(["codesign", "--display", "--verbose=4", str(app)],
                                check=True, capture_output=True, text=True)
        details = result.stderr
        team = re.search(r"^TeamIdentifier=(.+)$", details, re.M)
        if not team or team[1] == "not set" or "Timestamp=" not in details or "runtime" not in details:
            raise SetupError("Missing team, secure timestamp, or hardened runtime: " + app.name)
        teams.add(team[1])
        entitlements = run("codesign", "--display", "--entitlements", ":-", app, capture=True)
        if entitlements.strip() and plistlib.loads(entitlements.encode()).get("com.apple.security.get-task-allow"):
            raise SetupError("Development debugging entitlement in release: " + app.name)
    if len(teams) != 1:
        raise SetupError("Nested apps have inconsistent signing teams")


def stage_release(args):
    stage = args.stage.resolve()
    if stage.exists():
        raise SetupError("Choose a new staging directory; existing stages are immutable inputs")
    if run("git", "-C", ROOT, "status", "--porcelain", capture=True).strip():
        raise SetupError("Commit source changes before staging a release")
    checkout = Checkout(ROOT, configuration="distribution")
    provenance = verify_build_record(checkout, args.bundle)
    # Staging runs in the source checkout. Signing kits need no network or feeds.
    import site_protection
    import site_protection_feed
    try:
        site_protection.verify_snapshot()
        # Off is fine. Half filled in would ship as silently off.
        site_protection_feed.channel()
    except (ValueError, OSError) as error:
        raise SetupError(str(error)) from error
    report = inspect_bundle(args.bundle)
    stage.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=stage.parent, prefix=".release-stage-") as directory:
        pending = Path(directory) / "candidate"
        record = copy_unsigned_stage(args.bundle, signing_helpers(args.bundle), pending, provenance, report, checkout.src)
        if getattr(args, "beta", None) is not None:
            sdk = pending / dandy_updates.ARCHIVE
            shutil.copyfile(args.sparkle_archive, sdk)
            app = pending / "unsigned" / (APP_NAME + ".app")
            record["updates"] = dandy_updates.stage(app, sdk, args.beta)
            record.update(inspect_bundle(app))
            record["staged_bundle_sha256"] = bundle_digest(app)
            save(pending, record)
        pending.rename(stage)
    print(json.dumps(record, indent=2))


def copy_unsigned_stage(bundle, packaging, stage, provenance, report, src):
    unsigned = stage / "unsigned"
    unsigned.mkdir(parents=True)
    run("ditto", bundle.resolve(), unsigned / (APP_NAME + ".app"))
    staged_app = unsigned / (APP_NAME + ".app")
    if bundle_digest(staged_app) != provenance["bundle_sha256"]:
        raise SetupError("Compiled app changed during staging")
    resources = staged_app / "Contents/Resources"
    resource_files = (
        (ROOT / "LICENSE", "PERSONAL_LICENSE.txt"),
        (ROOT / "NOTICE.md", "PERSONAL_NOTICE.md"),
        (ROOT / "licenses/CHROMIUM.txt", "CHROMIUM_LICENSE.txt"),
    )
    for original, name in resource_files:
        shutil.copy2(original, resources / name)
    install_model_client_resources(ROOT, staged_app, src)
    (resources / RECORD_NAME).write_text(json.dumps(provenance, indent=2, sort_keys=True) + "\n")
    shutil.copytree(packaging, unsigned / packaging.name, symlinks=True)
    if bundle_digest(unsigned / packaging.name) != provenance["packaging_sha256"]:
        raise SetupError("Signing helpers changed during staging")
    lock = json.loads((ROOT / "chromium.lock.json").read_text())
    record = {**report, "source_commit": run("git", "-C", ROOT, "rev-parse", "HEAD", capture=True).strip(),
              "chromium_revision": lock["chromium"]["revision"], "signed": False,
              "notarized": False, "sealed": False,
              "build_input_digest": provenance["input_digest"],
              "compiled_bundle_sha256": provenance["bundle_sha256"],
              "staged_bundle_sha256": bundle_digest(staged_app),
              "packaging_sha256": provenance["packaging_sha256"]}
    save(stage, record)
    return record


def verify_unsigned(stage, record):
    unsigned = stage / "unsigned"
    for directory, key in ((APP_NAME + ".app", "staged_bundle_sha256"),
                           (APP_NAME + " Packaging", "packaging_sha256")):
        if key not in record or bundle_digest(unsigned / directory) != record[key]:
            raise SetupError("Unsigned release inputs changed or lack provenance: " + directory)


def sign_release(args, record):
    identities = run("security", "find-identity", "-v", "-p", "codesigning", capture=True)
    found = re.findall(r'\b([A-Fa-f0-9]{40}) "(Developer ID Application: [^"]+)"', identities)
    matches = [(digest, label) for digest, label in found
               if args.identity in (digest, label)]
    if len(matches) != 1:
        raise SetupError("Select one installed Developer ID Application identity by exact label or SHA-1")
    if record["signed"]:
        raise SetupError("This stage is already signed")
    verify_unsigned(args.stage, record)
    source = args.stage / "unsigned" / (APP_NAME + " Packaging")
    with tempfile.TemporaryDirectory(prefix=".signing-", dir=args.stage) as temp:
        work = Path(temp)
        packaging = work / source.name
        shutil.copytree(source, packaging, symlinks=True)
        if bundle_digest(packaging) != record["packaging_sha256"]:
            raise SetupError("Signing helpers changed while preparing signing")
        # Lazy imports may create __pycache__ files. Run the upstream signer
        # entirely from this temporary tools directory.
        sys.path.insert(0, str(packaging))
        try:
            sign_with_helpers(args, record, matches[0], packaging, work)
        finally:
            sys.path.remove(str(packaging))
            for name, module in list(sys.modules.items()):
                if name == "signing" or name.startswith("signing."):
                    location = getattr(module, "__file__", None)
                    if location and Path(location).is_relative_to(packaging):
                        del sys.modules[name]


def sign_with_helpers(args, record, identity, packaging, work):
    from signing import chromium_config, model, parts, standard_invoker

    class ReleaseConfig(chromium_config.ChromiumCodeSignConfig):
        @property
        def run_spctl_assess(self):
            # Gatekeeper assessment requires the notary ticket. It is mandatory
            # in seal_release, after stapling. All signature checks still run.
            return False

    # STAPLE tells the upstream signer to include secure timestamps. This entry
    # point only signs; notarization remains a separate explicit command.
    config = ReleaseConfig(identity=identity[0], notarize=model.NotarizeAndStapleLevel.STAPLE,
                           invoker=lambda c: standard_invoker.Invoker(argparse.Namespace(notary_arg=[]), c))
    if (config.version != record["version"] or config.base_bundle_id != BUNDLE_ID
            or config.app_product != APP_NAME):
        raise SetupError("Packaging properties do not match the staged app")
    destination = args.stage / "signed"
    # Sign an isolated copy. A signer or verification failure leaves the stage
    # unsigned and retryable, without partially overwriting a previous attempt.
    signed = work / "signed"
    signed.mkdir()
    run("ditto", args.stage / "unsigned" / (APP_NAME + ".app"), signed / (APP_NAME + ".app"))
    paths = model.Paths(str(work), str(signed), str(signed))
    for entitlement in packaging.glob("*.plist"):
        shutil.copy2(entitlement, signed / entitlement.name)
    # Replace linker ad-hoc signatures only in this isolated copy. Retain
    # the tested unsigned artifact and never change a running bundle.
    for part in parts.get_parts(config).values():
        run("codesign", "--remove-signature", signed / part.path)
    if "updates" in record:
        record["updates"]["public_key"] = dandy_updates.prepare_signing(
            signed / (APP_NAME + ".app"), args.stage / dandy_updates.ARCHIVE,
            identity[0], record["updates"])
    asyncio.run(parts.sign_chrome(paths, config, sign_framework=True))
    verify_signed(signed / (APP_NAME + ".app"))
    if destination.exists() or destination.is_symlink():
        number = 1
        while (args.stage / f"signed.failed-{number}").exists():
            number += 1
        destination.rename(args.stage / f"signed.failed-{number}")
    signed.rename(destination)
    record.update(signed=True, signing_identity=identity[1])
    save(args.stage, record)


def notarize_release(args, record):
    if not record["signed"]:
        raise SetupError("Sign before notarizing")
    if record["notarized"]:
        raise SetupError("This stage is already notarized")
    bundle = args.stage / "signed" / (APP_NAME + ".app")
    archive = args.stage / "notary-upload.zip"
    verify_signed(bundle)
    run("ditto", "-c", "-k", "--keepParent", bundle, archive)
    result = json.loads(run("xcrun", "notarytool", "submit", archive,
                            "--keychain-profile", args.notary_profile, "--wait",
                            "--output-format", "json", capture=True))
    (args.stage / "notary-result.json").write_text(json.dumps(result, indent=2) + "\n")
    if result.get("status") != "Accepted":
        raise SetupError("Apple did not accept the submission; inspect notary-result.json")
    # Chromium helpers are individually executable bundles. Staple inside out.
    for child in sorted(bundle.rglob("*.app"), key=lambda p: len(p.parts), reverse=True):
        run("xcrun", "stapler", "staple", child)
    run("xcrun", "stapler", "staple", bundle)
    record.update(notarized=True, notarization_id=result["id"])
    save(args.stage, record)


def archive_name(version, source_commit):
    return f"Dandy-Browser-{version}-{source_commit[:12]}-mac-arm64.zip"


def seal_release(args, record):
    if not record["notarized"]:
        raise SetupError("Notarize and staple before producing a distributable archive")
    source_commit = record.get("source_commit")
    if not isinstance(source_commit, str) or not re.fullmatch(r"[0-9a-f]{40}", source_commit):
        raise SetupError("Release source commit is missing or invalid")
    version = record.get("version")
    if not isinstance(version, str) or not re.fullmatch(r"[0-9]+(?:\.[0-9]+){3}", version):
        raise SetupError("Release version is missing or invalid")
    bundle = args.stage / "signed" / (APP_NAME + ".app")
    if inspect_bundle(bundle)["version"] != version:
        raise SetupError("Signed app version differs from the release record")
    verify_signed(bundle)
    run("xcrun", "stapler", "validate", bundle)
    run("spctl", "--assess", "--type", "execute", "--verbose=2", bundle)
    # Chromium's version does not change for every browser iteration. Include
    # this exact source cut so manual tester downloads cannot share a name.
    destination = args.stage / archive_name(version, source_commit)
    if destination.exists():
        raise SetupError("Release archive already exists")
    run("ditto", "-c", "-k", "--keepParent", bundle, destination)
    if "updates" in record:
        try:
            dandy_updates.seal(args.stage / dandy_updates.ARCHIVE, bundle,
                               destination, record["updates"])
        except Exception:
            destination.unlink()
            raise
    with destination.open("rb") as archive:
        digest = hashlib.file_digest(archive, "sha256").hexdigest()
    (args.stage / "SHA256SUMS").write_text(f"{digest}  {destination.name}\n")
    record.update(sealed=True, archive=destination.name, sha256=digest)
    save(args.stage, record)
    print(destination)


def signing_kit(args, record):
    """Move compute output to a signing Mac without moving a private key."""
    if record["signed"]:
        raise SetupError("Create a signing kit from an unsigned stage")
    verify_unsigned(args.stage, record)
    kit = args.stage / "signing-kit"
    kit.mkdir()
    shutil.copytree(args.stage / "unsigned", kit / "unsigned", symlinks=True)
    shutil.copy2(args.stage / "release.json", kit / "release.json")
    (kit / "scripts").mkdir()
    if "updates" in record:
        shutil.copy2(args.stage / dandy_updates.ARCHIVE, kit / dandy_updates.ARCHIVE)
    for name in ("release.py", "chromium.py", "provenance.py", "dandy_updates.py"):
        shutil.copy2(ROOT / "scripts" / name, kit / "scripts" / name)
    shutil.copy2(ROOT / "chromium.lock.json", kit / "chromium.lock.json")
    (kit / "README.txt").write_text(
        "Dandy Browser signing kit. No private key or browser profile is included.\n"
        "Use your personal Mac, Python 3.11+, and Xcode command-line tools. No Chromium compilation is needed.\n"
        "From this directory, select the exact personal Developer ID Application certificate.\n"
        "python3 scripts/release.py sign --stage . --identity 'Developer ID Application: NAME (TEAM)'\n"
        "If signing or verification fails, correct the issue and repeat sign; unsigned inputs remain intact.\n"
        "Configure notarization credentials directly in Terminal, never in chat:\n"
        "xcrun notarytool store-credentials personal-chromium\n"
        "python3 scripts/release.py notarize --stage . --notary-profile personal-chromium\n"
        "python3 scripts/release.py seal --stage .\n"
        "Return the final Dandy Browser ZIP, SHA256SUMS and release.json for signed-artifact acceptance.\n"
        "The notary-upload.zip is an intermediate, not a release.\n")
    if "updates" in record:
        with (kit / "README.txt").open("a") as guide:
            guide.write(
                "This kit enables automatic updates. Beta 3 creates or reuses the Dandy beta "
                "Sparkle key on this signing Mac. Keep the key in the Keychain and back it up "
                "securely. Use this same Mac and key for future betas. Return the signed "
                "beta.xml alongside the exact sealed ZIP. Never edit the feed or include "
                "the signing key in any handoff. Nothing is published automatically.\n")
    destination = args.stage / "Dandy-Browser-signing-kit.zip"
    run("ditto", "-c", "-k", "--keepParent", kit, destination)
    with destination.open("rb") as archive:
        digest = hashlib.file_digest(archive, "sha256").hexdigest()
    (args.stage / "SIGNING_KIT_SHA256").write_text(f"{digest}  {destination.name}\n")
    print(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["inspect", "stage", "kit", "sign", "notarize", "seal"])
    parser.add_argument("--stage", type=Path)
    parser.add_argument("--bundle", type=Path)
    parser.add_argument("--identity")
    parser.add_argument("--notary-profile")
    parser.add_argument("--beta", type=int, help="Enable Sparkle for this numbered beta")
    parser.add_argument("--sparkle-archive", type=Path, help=dandy_updates.DOWNLOAD)
    args = parser.parse_args()
    if args.beta is not None or args.sparkle_archive:
        if args.action != "stage" or args.beta is None or not args.sparkle_archive:
            parser.error("Use --beta and --sparkle-archive together when staging")
    if args.action in ("inspect", "stage") and args.bundle is None:
        parser.error("--bundle is required")
    if args.action != "inspect" and args.stage is None:
        parser.error("--stage is required")
    if args.action == "sign" and not args.identity:
        parser.error("--identity must select your personal Developer ID Application certificate")
    if args.action == "notarize" and not args.notary_profile:
        parser.error("--notary-profile is required; configure it directly with notarytool")
    try:
        if args.action == "inspect":
            print(json.dumps(inspect_bundle(args.bundle), indent=2))
        elif args.action == "stage":
            stage_release(args)
        else:
            if args.stage is None:
                raise SetupError("--stage is required")
            args.stage = args.stage.resolve()
            record = json.loads((args.stage / "release.json").read_text())
            {"kit": signing_kit, "sign": sign_release, "notarize": notarize_release, "seal": seal_release}[args.action](args, record)
        return 0
    except (SetupError, OSError, ValueError, subprocess.CalledProcessError) as error:
        print("Release stopped: " + str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
