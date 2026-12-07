"""First-party native code participating in the Win32 product builds."""
from pathlib import Path
import re

EXCLUDED = re.compile(r"(?:^|/)fbe/extras/|(?:^|/)(?:ExportEPUB|ExportDOCX)_i\.[ch]$", re.IGNORECASE)


def first_party_path(root, filename, origin=None):
    if not filename:
        return None
    path = (Path(origin or root) / filename).resolve()
    try:
        relative = path.relative_to(root)
    except ValueError:
        return None
    if relative.parts[0:1] != ("src",) or EXCLUDED.search(relative.as_posix()):
        return None
    return relative.as_posix()
