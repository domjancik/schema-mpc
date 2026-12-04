"""Validate the installable manifest for the selected MPC ABI."""

import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "sdk" / "tools"))
import validate

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder", type=Path)
parser.add_argument("architecture", choices=("arm32", "arm64"))
args = parser.parse_args()
unused = "file32" if args.architecture == "arm64" else "file64"
manifest = args.folder / "plugin.json"
data = json.loads(manifest.read_text(encoding="utf-8"))
data.pop(unused, None)
manifest.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
validate.REQUIRED_PLUGIN_KEYS = tuple(key for key in validate.REQUIRED_PLUGIN_KEYS if key != unused)
sys.exit(validate.validate(str(args.folder), None, True))
