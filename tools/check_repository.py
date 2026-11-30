#!/usr/bin/env python3
"""Check publishable files and relative Markdown links without external services."""
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
MEDIA = {".wav", ".aiff", ".aif", ".caf", ".mp3", ".m4a", ".flac", ".ogg", ".opus",
         ".mp4", ".mov", ".zip", ".gz", ".tar", ".bundle", ".o", ".a", ".dylib", ".pfx", ".p12"}
BUILD_PART = re.compile(r"^(build(?:[.-].*)?|\.venv|__pycache__|\.pytest_cache|dist)$")
HOME_PATH = re.compile(r"/(?:Users|home)/[A-Za-z0-9_.-]+/")
LINK = re.compile(r"!?\[[^\]]*\]\((<[^>]+>|[^)\s]+)(?:\s+[\"'][^)]*)?\)")
REFERENCE = re.compile(r"^ {0,3}\[[^\]]+\]:\s*(<[^>]+>|\S+)", re.MULTILINE)
CREDENTIAL_NAMES = {".netrc", ".npmrc", ".pypirc", "credentials.json", "id_rsa", "id_ed25519", "id_ecdsa"}


def source_files(root):
    result = subprocess.run(["git", "-C", str(root), "ls-files", "--cached",
                             "--others", "--exclude-standard", "-z"],
                            check=True, capture_output=True)
    return sorted({root / name.decode() for name in result.stdout.split(b"\0") if name})


def local_link_error(root, document, target):
    """Check portable local links, including encoded paths and symlink escapes."""
    target = target.removeprefix("<").removesuffix(">")
    try:
        parsed = urlsplit(target)
    except ValueError:
        return f"malformed link {target}"
    if parsed.scheme and parsed.scheme != "file":
        return None
    if not parsed.path and not parsed.scheme and not parsed.netloc:
        return None  # Same-document anchor or query.
    path = unquote(parsed.path)
    if parsed.scheme == "file" or parsed.netloc or Path(path).is_absolute():
        return f"nonportable local link {target}"
    try:
        destination = (document.parent / path).resolve()
        if not destination.is_relative_to(root.resolve()):
            return f"link escapes repository {target}"
        if not destination.exists():
            return f"missing relative link {target}"
    except (OSError, RuntimeError, ValueError):
        return f"unresolvable relative link {target}"
    return None


def check(root=ROOT):
    errors = []
    paths = source_files(root)
    for path in paths:
        relative = path.relative_to(root)
        if not path.exists():
            errors.append(f"{relative}: indexed file missing")
            continue
        if path.is_symlink() or not path.is_file():
            errors.append(f"{relative}: source must be a regular file")
            continue
        if any(BUILD_PART.match(part) for part in relative.parts):
            errors.append(f"{relative}: generated build/environment path")
        if path.suffix.lower() in MEDIA or path.name in CREDENTIAL_NAMES or (
                path.name.startswith(".env") and path.name != ".env.example"):
            errors.append(f"{relative}: artifact or credential filename")
        data = path.read_bytes()
        if len(data) > 2 * 1024 * 1024:
            errors.append(f"{relative}: oversized or binary source")
            continue
        if relative.parent == Path("docs/screenshots") and path.suffix == ".png":
            if not (data.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR")
                    and data.endswith(b"\x00\x00\x00\x00IEND\xaeB\x60\x82")):
                errors.append(f"{relative}: invalid PNG screenshot")
            continue
        if b"\0" in data:
            errors.append(f"{relative}: oversized or binary source")
            continue
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError:
            errors.append(f"{relative}: non-UTF-8 source")
            continue
        if not relative.parts[0] == "vendor" and HOME_PATH.search(text):
            errors.append(f"{relative}: personal home-directory path")
        if path.suffix.lower() == ".md":
            for target in LINK.findall(text) + REFERENCE.findall(text):
                error = local_link_error(root, path, target)
                if error:
                    errors.append(f"{relative}: {error}")
    for error in errors:
        print(error, file=sys.stderr)
    print(f"Repository hygiene: {len(paths)} files, {len(errors)} errors.")
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(check())
