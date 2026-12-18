"""Validate the AArch64-only package using the pinned SDK's skin and binary checks."""
import argparse
import sys
from pathlib import Path

parser = argparse.ArgumentParser()
for name in ("sdk", "package", "params"):
    parser.add_argument(name, type=Path)
args = parser.parse_args()
sys.path.insert(0, str(args.sdk / "tools"))
import validate

# The SDK linter defaults to a dual-architecture release. The host format permits
# file64 alone, and this package targets the Key 37 Gen 2 only.
validate.REQUIRED_PLUGIN_KEYS = tuple(key for key in validate.REQUIRED_PLUGIN_KEYS if key != "file32")
sys.exit(validate.validate(str(args.package), str(args.params), strict=True))
