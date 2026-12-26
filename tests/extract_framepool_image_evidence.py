from pathlib import Path
import re
import sys


source, output = map(Path, sys.argv[1:])
# Copy the production namespace and type (including attach/get bodies), not a
# test substitute. Fail if the source boundary moves rather than testing stale code.
blocks = re.findall(
    r"^MWS_NS_BEGIN\nnamespace detail \{\nstruct FramePoolImageEvidence \{.*?^\};\n\}\n(?=namespace \{)",
    source.read_text(encoding="utf-8"),
    re.MULTILINE | re.DOTALL,
)
if len(blocks) != 1:
    raise SystemExit(f"Expected one FramePoolImageEvidence block in {source}, found {len(blocks)}")
output.write_text(blocks[0] + "MWS_NS_END\n", encoding="utf-8")
