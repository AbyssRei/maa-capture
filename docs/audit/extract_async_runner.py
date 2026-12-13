"""Extract the fixed upstream worker method from a separately supplied source."""
from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b"\r\n", b"\n")
digest = hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()
if digest != "f4288432cbfab493d96c299519a758e0ae38149a":
    raise SystemExit(f"Unexpected AsyncRunner source blob for {source_path}: {digest}")
source = data.decode("utf-8")
start = source.index("template <typename Item>\ninline void AsyncRunner<Item>::working()")
end = source.index("\ntemplate <typename Item>", start + 1)
Path(output_path).write_text(source[start:end] + "\n", encoding="utf-8", newline="\n")
