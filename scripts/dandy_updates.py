"""Pinned Sparkle packaging for Dandy's macOS beta channel.

Only the signing Mac uses the Keychain. No updater SDK or key is needed to
build Chromium, run tests or package a manual-only development build.
"""
import base64
import hashlib
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET

VERSION = "2.11.0"
ARCHIVE = f"Sparkle-{VERSION}.tar.xz"
DOWNLOAD = f"https://github.com/sparkle-project/Sparkle/releases/download/{VERSION}/{ARCHIVE}"
SHA256 = "34940e60a4f8a0b1c3bcbb8a6ecc15a0708b55d0b667e9a3bfc732df354bb89e"
ACCOUNT = "io.github.dannykim32.PersonalChromium.beta"
FEED = "https://raw.githubusercontent.com/dannykim32/dandy-browser/updates/beta.xml"
RELEASES = "https://github.com/dannykim32/dandy-browser/releases/download"
NS = "{http://www.andymatuschak.org/xml-namespaces/sparkle}"
FRAMEWORK = Path("Contents/Frameworks/Sparkle.framework")


def unpack(archive, work):
    # Extract the exact bytes that passed the pin, including signing tools.
    data = archive.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError("Unexpected Sparkle SDK digest")
    subprocess.run(["/usr/bin/tar", "-xf", "-", "-C", work, "./Sparkle.framework",
                    "./LICENSE", "./bin"], input=data, check=True)
    return work / "bin"


def stage(app, archive, beta):
    if not 3 <= beta <= 99:
        raise ValueError("Expected a beta sequence number from 3 to 99")
    info_path = app / "Contents/Info.plist"
    info = plistlib.loads(info_path.read_bytes())
    major, minor = info["CFBundleVersion"].split(".")
    build = f"{int(major)}.{int(minor)}.{beta}"
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        unpack(archive, root)
        framework = app / FRAMEWORK
        shutil.copytree(root / "Sparkle.framework", framework, symlinks=True)
        # The browser process is not Mac App Sandbox packaged. Chromium's
        # renderer sandbox is independent and requires no exceptions here.
        for name in ("XPCServices", "Headers", "PrivateHeaders", "Modules"):
            (framework / name).unlink()
            shutil.rmtree(framework / "Versions/B" / name)
        shutil.copyfile(root / "LICENSE", app / "Contents/Resources/SPARKLE_LICENSE.txt")
    info.update(CFBundleVersion=build, SUFeedURL=FEED, SUEnableAutomaticChecks=True,
                SUAutomaticallyUpdate=True, SUScheduledCheckInterval=21600,
                SUSendProfileInfo=False, SUShowReleaseNotes=False,
                SUVerifyUpdateBeforeExtraction=True, SURequireSignedFeed=True,
                SURequireFeedBundleIdentifier=True, SUAllowsKeyRotationBeforeExtraction=False)
    info_path.write_bytes(plistlib.dumps(info))
    return {"beta": beta, "build": build, "sparkle": VERSION, "feed": FEED}


def key(tools, *, bootstrap=False):
    command = [tools / "generate_keys", "--account", ACCOUNT]
    if bootstrap:
        # Bootstrap on the signing machine. Repeated attempts reuse the key.
        subprocess.run(command, check=True)
    public = subprocess.check_output([*command, "-p"], text=True).strip()
    if len(base64.b64decode(public, validate=True)) != 32:
        raise ValueError("Missing or invalid Dandy update public key")
    return public


def sign_framework(app, identity):
    framework = app / FRAMEWORK
    for part in (framework / "Versions/B/Autoupdate",
                 framework / "Versions/B/Updater.app", framework):
        subprocess.run(["codesign", "--force", "--sign", identity,
                        "--options", "runtime", "--timestamp", part], check=True)


def prepare_signing(app, sdk, identity, metadata):
    with tempfile.TemporaryDirectory() as tmp:
        public = key(unpack(sdk, Path(tmp)), bootstrap=metadata["beta"] == 3)
    path = app / "Contents/Info.plist"
    info = plistlib.loads(path.read_bytes())
    if info["CFBundleVersion"] != metadata["build"] or info["SUFeedURL"] != FEED:
        raise ValueError("Update configuration differs from the stage")
    info["SUPublicEDKey"] = public
    path.write_bytes(plistlib.dumps(info))
    sign_framework(app, identity)
    return public


def validate_feed(feed, metadata, bundle_id, archive, url):
    channel = ET.parse(feed).getroot().find("channel")
    if channel is None or len(channel.findall("item")) != 1:
        raise ValueError("Expected a single update in beta.xml")
    item = channel.find("item")
    enclosure = item.find("enclosure")
    if (channel.findtext(NS + "bundleIdentifier") != bundle_id or
            item.findtext(NS + "version") != metadata["build"] or
            enclosure is None or enclosure.get("url") != url or
            enclosure.get("length") != str(archive.stat().st_size) or
            len(base64.b64decode(enclosure.get(NS + "edSignature", ""), validate=True)) != 64):
        raise ValueError("Unexpected bundle, build, download or signature in beta.xml")
    return enclosure.get(NS + "edSignature")


def generate_feed(tools, archive, metadata, bundle_id, directory, key_args):
    # Run Sparkle on an isolated directory containing only the final ZIP.
    # Never let its archiver move the signing kit or unrelated release files.
    download = f"{RELEASES}/v0.1.0-beta.{metadata['beta']}/"
    candidate = directory / archive.name
    shutil.copyfile(archive, candidate)
    subprocess.run([tools / "generate_appcast", *key_args,
                    "--download-url-prefix", download, directory], check=True)
    feed = directory / "beta.xml"
    if not feed.exists():
        (directory / "appcast.xml").rename(feed)
    signature = validate_feed(feed, metadata, bundle_id, archive, download + archive.name)
    verify = [tools / "sign_update", *key_args, "--verify"]
    subprocess.run([*verify, archive, signature], check=True)
    subprocess.run([*verify, feed], check=True)
    return feed


def verify_configuration(app, metadata):
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    public = metadata.get("public_key", "")
    if (not (app / FRAMEWORK / "Sparkle").is_file() or
            info.get("SUPublicEDKey") != public or
            len(base64.b64decode(public, validate=True)) != 32 or
            info.get("SUFeedURL") != FEED or metadata.get("feed") != FEED or
            info.get("CFBundleVersion") != metadata["build"] or
            not all(info.get(flag) is True for flag in (
                "SURequireSignedFeed", "SURequireFeedBundleIdentifier",
                "SUVerifyUpdateBeforeExtraction", "SUEnableAutomaticChecks",
                "SUAutomaticallyUpdate"))):
        raise ValueError("Signed app is missing its expected update configuration")


def seal(sdk, app, archive, metadata):
    verify_configuration(app, metadata)
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    with tempfile.TemporaryDirectory(dir=archive.parent) as tmp:
        work = Path(tmp)
        tools = unpack(sdk, work)
        if key(tools) != info["SUPublicEDKey"]:
            raise ValueError("The update key does not match the signed application")
        directory = work / "archives"
        directory.mkdir()
        feed = generate_feed(tools, archive, metadata, info["CFBundleIdentifier"],
                             directory, ["--account", ACCOUNT])
        feed.rename(archive.parent / "beta.xml")
