"""Invalid arguments must fail before OpenCL enumeration; no physical GPU needed."""
import subprocess
import sys
from pathlib import Path

cli = str(Path(sys.argv[1]).resolve())
cases = [
    (["1", "5", "3", "8", "4194305"], "Hash cap must be"),
    (["1", "5", "3", "8", "0"], "Hash cap must be"),
    (["1", "5", "3", "8", "1048577"], "Hash cap must be"),
    (["1", "11", "3", "8", "4194304"], "Duration must be"),
    (["1", "5", "4", "8", "4194304"], "Duration must be"),
    (["1", "5", "3", "16", "1048576"], "CPU verification workers must be"),
    (["1", "5", "3", "8", "-1"], "Invalid unsigned integer"),
    (["1", "5", "3", "8", "4294967296"], "Invalid unsigned integer"),
    (["1", "5", "3", "8", "4194304x"], "Invalid unsigned integer"),
    # Original call forms remain recognized.
    (["1", "0", "3"], "Duration must be"),
    (["1", "5", "3", "3"], "CPU verification workers must be"),
]
for args, expected in cases:
    result = subprocess.run(
        [cli, "gpu-monitored-test", *args],
        text=True, capture_output=True, timeout=5,
    )
    report = result.stdout + result.stderr
    if result.returncode != 1 or expected not in report or "GPU sample:" in report:
        raise AssertionError(f"{args}: {result.returncode} {report}")
print(f"All {len(cases)} CLI bound rejection cases passed before device access.")

for value in ["0", "65", "-1", "1x", "4294967296"]:
    r = subprocess.run([cli,"gpu-target-fixture",value],text=True,capture_output=True,timeout=5)
    if r.returncode != 1 or "GPU entry must be 1..64" not in r.stderr:
        raise AssertionError((value,r.returncode,r.stdout,r.stderr))
print("Target fixture invalid GPU indexes rejected before device access.")
