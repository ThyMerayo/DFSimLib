#!/usr/bin/env python3
"""Fails when the deterministic simulation module uses something that can diverge between platforms.

Scans Source/DFSimCore and Source/DFSimFactory (tests excluded) and reports every banned token, ignoring
comments and string literals. Run from the plugin root before committing; exit code 1 lists the offences.
"""

import re
import sys
from pathlib import Path

SOURCE = Path(__file__).resolve().parent.parent / "Source"
MODULES = ["DFSimCore", "DFSimFactory"]

BANNED = [
    (r"\bfloat\b|\bdouble\b", "float types differ across platforms; use FFixed or integers"),
    (r"\bFMath\b|\bFVector\w*\b|\bFRotator\b|\bFQuat\b|\bFTransform\b", "engine math is float based"),
    (r"<cmath>|<math\.h>|\bstd::(sin|cos|tan|sqrt|pow|exp|log)\b", "libm results differ across platforms"),
    (r"\bFRandomStream\b|\bFMath::Rand\w*\b|\brand\s*\(", "use FPcg32 with state owned by the simulation"),
    (r"\bTMap\b|\bTSet\b|\bstd::unordered_\w+", "iteration order is not stable; use arrays with stable ids"),
    (r"\bGetTypeHash\b|\bstd::hash\b", "hashes vary per run and platform; use FStateHasher"),
    (r"\bFPlatformTime\b|\bFDateTime\b|\bFTimespan\b|\bstd::chrono\b", "no wall-clock time in the simulation"),
    (r"\bUObject\b|\bUCLASS\b|\bUSTRUCT\b|\bAActor\b|\bUWorld\b|CoreUObject|\"Engine/", "the simulation must not depend on the engine framework"),
    (r"\blong\b|\bsize_t\b|\bSIZE_T\b", "width varies per platform; use int32/int64/uint32/uint64"),
]


def strip(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)


def main() -> int:
    offences = []
    for module in MODULES:
        root = SOURCE / module
        for path in sorted(root.rglob("*")):
            if path.suffix not in (".h", ".cpp", ".inl") or "Tests" in path.relative_to(root).parts:
                continue
            lines = strip(path.read_text(encoding="latin-1")).splitlines()
            for number, line in enumerate(lines, 1):
                for pattern, reason in BANNED:
                    if re.search(pattern, line):
                        offences.append(f"{path.relative_to(SOURCE.parent)}:{number}: {reason}: {line.strip()}")
    for offence in offences:
        print(offence)
    return 1 if offences else 0


if __name__ == "__main__":
    sys.exit(main())
