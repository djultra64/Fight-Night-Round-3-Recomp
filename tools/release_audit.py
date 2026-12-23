#!/usr/bin/env python3
"""Check the public source tree for private/proprietary inputs. Work: djultra64."""
import argparse
import hashlib
from pathlib import Path
import re
import unicodedata

FORBIDDEN_DIRECTORIES = {'.research', '.superpowers', '.cache', '.codex', '.codex-attachments', '.agents', '.release',
                         'assets', 'runtime', 'logs', 'build', 'dist', '__pycache__'}
FORBIDDEN_EXTENSIONS = {'.iso', '.xex', '.xbe', '.big', '.rdc', '.dmp', '.core', '.pyc', '.xsh', '.xpso', '.fxo', '.spv'}
# Reviewed images, pinned by content. Any other binary file is still rejected.
APPROVED_IMAGES = {
    'docs/images/gameplay.jpg': '86bc7d742520d8b9713f0f4abafd1364b1240ad19f74826b4896d03b62213918',
}
PRIVATE_TEXT = re.compile(r'/(?:var/)?home/[^/\s]+/|-----BEGIN (?:RSA |OPENSSH |EC )?PRIVATE KEY-----|gh[opusr]_[A-Za-z0-9]{30,}', re.I)
# Private names, as length and SHA-256 of the name in lower case without accents, spaces or punctuation.
# To add one: python3 -c "import hashlib; w = input(); print(len(w), hashlib.sha256(w.encode()).hexdigest())"
PRIVATE_NAMES = {
    (12, '41d738b8c26d88974a62488685f2b26fe916f16df9d39ce877df8599657318a8'),
    (13, '87f0d4e0da538c6f299dd8e1393279be148bb12f9e1efcdbc5e1e2a1624158f1'),
}
WORD = re.compile(r'[^\W_]+')


def private_name(text, names=None):
    """Whether the text holds a private name: a word, part of a longer word, or two consecutive words."""
    names = PRIVATE_NAMES if names is None else names
    text = ''.join(c for c in unicodedata.normalize('NFKD', text.casefold()) if not unicodedata.combining(c))
    words = WORD.findall(text)
    sizes = {size for size, _ in names}
    found = {word[i:i + size] for word in set(words) for size in sizes for i in range(len(word) - size + 1)}
    found |= {a + b for a, b in zip(words, words[1:]) if len(a) + len(b) in sizes}
    return any((len(name), hashlib.sha256(name.encode()).hexdigest()) in names for name in found)


def audit(root):
    errors = []
    count = 0
    for path in sorted(root.rglob('*')):
        relative = path.relative_to(root)
        if '.git' in relative.parts:
            continue
        if path.is_symlink():
            errors.append(str(relative) + ': unexpected symlink')
            continue
        if not path.is_file():
            continue
        count += 1
        if any(part in FORBIDDEN_DIRECTORIES for part in relative.parts):
            errors.append(str(relative) + ': private/generated directory')
        if path.suffix.lower() in FORBIDDEN_EXTENSIONS:
            errors.append(str(relative) + ': original/private binary content')
        if relative.parts[0] == 'generated' and relative.as_posix() != 'generated/rexglue.cmake':
            errors.append(str(relative) + ': generated guest content')
        raw = path.read_bytes()
        if hashlib.sha256(raw).hexdigest() == APPROVED_IMAGES.get(relative.as_posix()):
            continue
        try:
            text = raw.decode('utf-8')
        except UnicodeDecodeError:
            errors.append(str(relative) + ': non-text source file')
            continue
        if PRIVATE_TEXT.search(text) or private_name(text):
            errors.append(str(relative) + ': private identity/path/credential pattern')
    if errors:
        raise ValueError('\n'.join(errors))
    return count


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    args = parser.parse_args()
    try:
        print('Public source boundary audit passed: ' + str(audit(args.root)) + ' files.')
    except ValueError as error:
        raise SystemExit(str(error))
