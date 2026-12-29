#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Zaparoo Project Contributors.
"""Restart a zapdisplay accessory into download mode, ready for flashing."""

import argparse
import sys

from zapdisplay_client import ZapDisplayClient, discover


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default="auto")
    args = parser.parse_args()

    if args.port == "auto":
        found = discover()
        if found is None:
            print("NOT_FOUND", file=sys.stderr)
            return 1
        client = found[0]
    else:
        client = ZapDisplayClient(args.port)
        client.open()
        client.hello()

    try:
        client.command("BOOTLOADER")
    finally:
        client.close()
    print("OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
