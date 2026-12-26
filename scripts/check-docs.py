#!/usr/bin/env python3
"""Check contracts that are intentionally duplicated between code and documentation."""

from __future__ import annotations

import pathlib
import re
import sys


ROOT = pathlib.Path(__file__).resolve().parents[1]
SUPPORTED_PLATFORMS = (
    "Windows",
    "Linux",
    "Raspberry Pi",
    "macOS",
    "iOS",
    "Android",
    "Apple TV",
    "Android TV",
)


def fail(message: str) -> None:
    """Record a consistency failure without hiding subsequent diagnostics."""
    print(f"documentation check: {message}", file=sys.stderr)
    failures.append(message)


failures: list[str] = []
runtime = "\n".join(
    (ROOT / path).read_text(encoding="utf-8") for path in ("src/core/Runtime.h", "src/core/Runtime.cpp")
)
architecture = (ROOT / "docs/ARCHITECTURE.md").read_text(encoding="utf-8")
compatibility = (ROOT / "docs/COMPATIBILITY.md").read_text(encoding="utf-8")
readme = (ROOT / "README.md").read_text(encoding="utf-8")
platforms = (ROOT / "docs/PLATFORMS.md").read_text(encoding="utf-8")
networking = (ROOT / "docs/NETWORKING.md").read_text(encoding="utf-8")
mdns = "\n".join(
    (ROOT / path).read_text(encoding="utf-8")
    for path in (
        "src/qt/MdnsAdvertiser.h",
        "src/qt/MdnsAdvertiser_apple.cpp",
        "src/qt/MdnsAdvertiser_udp.cpp",
        "src/qt/WebApiServer.cpp",
    )
)

# These values are the serialized ABI-table contract written by Runtime::writeAbiTable.
for literal, description in (
    ("202", "host-call count"),
    ("0x28080967", "current ABI hash"),
    ("0x006427c2", "compatibility hash 0"),
    ("0x6be6e8d0", "compatibility hash 1"),
    ("0x260f6136", "compatibility hash 2"),
    ("0xb3845925", "compatibility hash 3"),
    ("0x71b93e23", "compatibility hash 4"),
    ("0x37657de4", "compatibility hash 5"),
    ("0x0c8e97ea", "compatibility hash 6"),
    ("0xa54883e7", "compatibility hash 7"),
    ("0x544d8242", "compatibility hash 8"),
    ("0x22f1daae", "compatibility hash 9"),
    ("0xe9738f6c", "compatibility hash 10"),
    ("0x202d7587", "compatibility hash 11"),
    ("0x61cd4735", "compatibility hash 12"),
    ("0xfe1f7da3", "compatibility hash 13"),
    ("0x09996dc8", "compatibility hash 14"),
    ("0x23d9dda4", "compatibility hash 15"),
    ("0x5aa3dfdd", "compatibility hash 16"),
    ("0xe87fa0c4", "compatibility hash 17"),
):
    if literal not in runtime:
        fail(f"Runtime.cpp no longer contains the documented {description} {literal}")
    if literal not in architecture and literal not in compatibility:
        fail(f"the {description} {literal} is absent from architecture/compatibility documentation")

for platform in SUPPORTED_PLATFORMS:
    if platform.casefold() not in readme.casefold():
        fail(f"README omits supported platform {platform}")
    if platform.casefold() not in platforms.casefold():
        fail(f"docs/PLATFORMS.md omits supported platform {platform}")

expected_helpers = {
    "Windows": "scripts/build-windows.ps1",
    "Linux": "scripts/build-linux.sh",
    "Raspberry Pi": "scripts/build-raspbian.sh",
    "macOS": "scripts/build-macos.sh",
    "iOS": "scripts/build-ios.sh",
    "Android": "scripts/build-android.sh",
    "Apple TV": "scripts/build-tvos.sh",
    "Android TV": "scripts/build-android-tv.sh",
}
for platform, helper in expected_helpers.items():
    if not (ROOT / helper).is_file():
        fail(f"{platform} build helper is missing: {helper}")

for literal, description in (
    ("_prg32._tcp", "device DNS-SD service type"),
    ("8080", "device HTTP port"),
    ("prg32-http-1", "device API discovery version"),
    ("path=/api", "device API TXT path"),
    ("runtime=qt", "device runtime TXT value"),
):
    if literal not in mdns:
        fail(f"mDNS/API implementation omits the documented {description} {literal}")
    if literal not in networking:
        fail(f"docs/NETWORKING.md omits the {description} {literal}")

for manifest in ("platform/ios/Info.plist", "platform/tvos/Info.plist"):
    if "_prg32._tcp" not in (ROOT / manifest).read_text(encoding="utf-8"):
        fail(f"{manifest} does not declare the PRG32 Bonjour service")

for document in sorted((ROOT / "docs").glob("*.md")):
    text = document.read_text(encoding="utf-8")
    headings = [line for line in text.splitlines() if re.match(r"^#{1,6} ", line)]
    if not headings or not headings[0].startswith("# "):
        fail(f"{document.relative_to(ROOT)} has no level-one title")
    if re.search(r"^#######", text, re.MULTILINE):
        fail(f"{document.relative_to(ROOT)} contains a heading deeper than level six")

if failures:
    raise SystemExit(1)
print("documentation check: code, platform, and document contracts agree")
