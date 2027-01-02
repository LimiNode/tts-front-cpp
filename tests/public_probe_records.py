"""Transport line endings must not change the bytes replayed by the public probe."""
from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    source = Path(temp) / "records.hex"
    result = Path(temp) / "result.tsv"
    probe = [sys.argv[1], result, source]
    rows = [text.encode().hex().encode() for text in ("12:30", "до\n2\r\nкг\r", "")]
    outputs = []
    for ending in (b"\n", b"\r\n"):
        source.write_bytes(ending.join(rows) + ending)
        subprocess.run(probe, check=True)
        outputs.append(result.read_bytes())
    originals = [line.split(b"|")[3] for line in outputs[0].splitlines()]
    if outputs[0] != outputs[1] or originals != [row for row in rows for _ in range(8)]:
        raise SystemExit("record boundaries or encoded payload changed")
    for invalid in (b"61\r\r\n", b"6\r\n", b"61\r62\n"):
        source.write_bytes(invalid)
        if subprocess.run(probe).returncode != 2:
            raise SystemExit(f"accepted malformed record {invalid!r}")
