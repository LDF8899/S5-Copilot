"""Build AIMIC or LOGPROBE with the bundled SDK, without a firmware image or SD card."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sdk = root / "AIDIAG/Luminol"
out = root / "build"
sys.path.insert(0, str(sdk / "tools"))
import build_devkit as kit

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plugin", choices=("aimic", "logprobe"), default="aimic")
    parser.add_argument("--check-04", action="store_true", help="Compare with the tested 0.4 image")
    args = parser.parse_args()
    if args.check_04 and args.plugin != "aimic":
        parser.error("--check-04 only applies to aimic")
    out.mkdir(exist_ok=True)
    subprocess.run([sys.executable, "tools/sdkgen.py"], cwd=sdk, check=True)
    arm = kit.find_default_arm_bin()
    kit.build_s5p_plugin(arm, sdk / "plugins" / f"{args.plugin}.c",
                         sdk / "sdk/include/generated/s5_plugin.ld", out, out)
    src = out / f"{args.plugin}.s5p"
    target = out / f"{args.plugin.upper()}.S5P"
    src.replace(target)
    digest = hashlib.sha256(target.read_bytes()).hexdigest()
    print(target, digest)
    if args.check_04:
        record = json.loads((root / "AIDIAG/Voice/dist/card.json").read_text(encoding="utf-8"))
        if digest != record["plugin"] or record["version"] != "0.4":
            raise SystemExit("Output differs from 0.4. Check the source revision and Arm toolchain.")
        print("PASS: exact AIMIC 0.4 match")

if __name__ == "__main__":
    main()
