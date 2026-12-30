#!/usr/bin/env python3
"""Add visible ExitBootServices diagnostics to the checked-out DarwinBoot.c.

Run in CI before the firmware build.  The source tree is a throw-away checkout
under UniXNU/, so the patch is intentionally applied there and not stored as
a fork of the loader.
"""
import sys
from pathlib import Path

MARK = "DARWINBOOT: EBS attempt"


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: patch-darwinboot-diag.py DarwinBoot.c")
    path = Path(sys.argv[1])
    text = path.read_text()
    if MARK in text:
        print("DarwinBoot diagnostics already present")
        return
    validated = '  Print (L"DARWINBOOT: inputs validated; exiting boot services\\n");\n'
    if validated not in text:
        raise SystemExit("inputs-validated print not found")
    text = text.replace(
        validated,
        validated + '  Print (L"DARWINBOOT: entering EBS loop\\n");\n',
        1,
    )
    loop = "  for (Attempt = 0; Attempt < 3; Attempt++) {\n"
    if loop not in text:
        raise SystemExit("ExitBootServices loop not found")
    text = text.replace(
        loop,
        loop + '    Print (L"DARWINBOOT: EBS attempt %lu\\n", (UINT64)(Attempt + 1));\n',
        1,
    )
    call = "    Status = gBS->ExitBootServices (mImage, Key);\n"
    if call not in text:
        raise SystemExit("ExitBootServices call not found")
    text = text.replace(
        call,
        call
        + "    if (EFI_ERROR (Status)) {\n"
        + '      Print (L"DARWINBOOT: EBS fail status=0x%lx attempt=%lu\\n", (UINT64)Status, (UINT64)Attempt);\n'
        + "    }\n",
        1,
    )
    path.write_text(text)
    print("DarwinBoot diagnostics installed")


if __name__ == "__main__":
    main()
