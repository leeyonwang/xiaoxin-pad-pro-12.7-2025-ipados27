#!/usr/bin/env python3
"""Build & 4K-sign TB375FC arm64e iPadOS 27.0.1 on-device IPA installer daemon (WiFi agent).

Toolchain/SDK are auto-detected via xcrun so the script works on any Xcode 26.x
(macos-26 CI runners included) without editing hardcoded paths.
"""
import json
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
SRC = HERE / "tb375fc-ipa-install.mm"
ENT = HERE / "entitlements.plist"
PLIST = HERE / "com.tb375fc.ipainstall.plist"
OUT = HERE / "tb375fc-ipa-install"
META = HERE / "build.json"


def xcrun(*args: str) -> str:
    return subprocess.check_output(["xcrun", *args]).decode().strip()


def main():
    clangxx = xcrun("-sdk", "iphoneos", "--find", "clang++")
    strip = xcrun("-sdk", "iphoneos", "--find", "strip")
    sdk = xcrun("-sdk", "iphoneos", "--show-sdk-path")
    sdk_version = xcrun("-sdk", "iphoneos", "--show-sdk-version")
    target = f"arm64e-apple-ios{sdk_version}"
    print(f"clang++ = {clangxx}\nSDK     = {sdk} ({sdk_version})\ntarget  = {target}")

    subprocess.run([
        clangxx,
        "-target", target,
        "-isysroot", sdk,
        "-O2", "-DNDEBUG", "-std=gnu++17", "-fobjc-arc", "-fstack-protector-strong",
        "-Wno-deprecated-declarations",
        "-x", "objective-c++", str(SRC),
        "-lobjc",
        "-lz",
        "-framework", "Foundation",
        "-framework", "CoreFoundation",
        "-o", str(OUT),
    ], check=True)
    subprocess.run([strip, "-x", str(OUT)], check=True)
    subprocess.run([
        "codesign", "--force", "--sign", "-", "--pagesize", "4096",
        "--identifier", "com.tb375fc.ipainstall",
        "--entitlements", str(ENT),
        str(OUT),
    ], check=True)
    subprocess.run(["codesign", "--verify", "--strict", str(OUT)], check=True)
    detail = subprocess.run(
        ["codesign", "--display", "--verbose=4", str(OUT)],
        capture_output=True, text=True, check=True,
    ).stderr
    cdhash = re.search(r"^CDHash=([a-f0-9]{40})$", detail, re.M)[1]
    assert re.search(r"^Page size=4096$", detail, re.M), detail
    meta = {
        "binary": str(OUT),
        "size": OUT.stat().st_size,
        "cdhash": cdhash,
        "plist": str(PLIST),
    }
    META.write_text(json.dumps(meta, indent=2) + "\n")
    print(f"Built {OUT.name}: {OUT.stat().st_size:,} B, 4K signed, CDHash={cdhash}")


if __name__ == "__main__":
    main()
