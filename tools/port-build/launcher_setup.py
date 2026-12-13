"""Portable, windowless RecompLauncher setup. Work: djultra64."""
from contextlib import contextmanager, nullcontext
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import uuid

import install

# Sorted relative paths and byte lengths of the supported USA extraction.
# Check the whole inventory before copying anything from a selected folder.
INVENTORY_SHA256 = 'bd4765da1380eb0dcc55820ca01ba659f19574b41d8ebb912faaf3f08433b8fa'
GAME_DIRS = {'anim', 'audio', 'commands', 'common', 'credits', 'cscripts',
             'fe', 'gui', 'locale', 'preload', 'render', 'scripts'}
COPY_MARKER = '.fnr3-copy'


def check_path(path):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    if (stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or (stat.S_ISREG(info.st_mode) and info.st_nlink > 1)
            or not (stat.S_ISREG(info.st_mode) or stat.S_ISDIR(info.st_mode))):
        raise install.WrongInput('Choose a regular folder without links or special files.')


def data_root(args):
    root = Path(os.environ.get('RECOMPLAUNCHER_DATA', ''))
    if not root.is_absolute():
        raise ValueError('Start Easy Setup with an absolute RECOMPLAUNCHER_DATA folder.')
    if args.user_data_root or args.cache_root:
        raise ValueError('Remove path overrides. RecompLauncher manages user data and cache.')
    check_path(root)
    root = root.resolve()
    for name in ('user', 'cache', 'logs', 'game-data', '.fnr3-previous', '.fnr3-ready',
                 'user/port-settings.toml', 'cache/port-overrides', 'cache/input-glyphs'):
        check_path(root / name)
    return root


def game_files(source, manifest, *, retained=False, verified_xex=False):
    files = {}
    def visit(directory):
        for entry in directory.iterdir():
            if directory == source:
                if retained and entry.name == COPY_MARKER:
                    continue
                if not retained and entry.name not in GAME_DIRS and entry.name != 'default.xex':
                    continue
            check_path(entry)
            if entry.is_dir():
                visit(entry)
            else:
                files[entry.relative_to(source).as_posix()] = entry.stat().st_size
    visit(source)
    if not verified_xex:
        install.verify_data(source, manifest)
    inventory = '\n'.join(f'{name}:{files[name]}' for name in sorted(files))
    if hashlib.sha256(inventory.encode()).hexdigest() != manifest.get('inventory_sha256', INVENTORY_SHA256):
        raise install.WrongInput('Choose the complete, unmodified Fight Night Round 3 (USA) folder.')
    return sorted(files)


def retained_id(data):
    marker = data / COPY_MARKER
    check_path(marker)
    if marker.is_file():
        value = marker.read_text(encoding='ascii', errors='replace').strip()
        if len(value) == 64 and all(c in '0123456789abcdef' for c in value):
            return value
    raise ValueError('The game-data folder is unmanaged. Move it aside and run Easy Setup again.')


@contextmanager
def import_copy(package, root, source, manifest):
    data = root / 'game-data'
    previous = root / '.fnr3-previous'
    # Some launcher front ends create folders.game before running setup.
    # rmdir is atomic and cannot remove any files placed here by the player.
    if data.is_dir() and not any(data.iterdir()):
        data.rmdir()
    if previous.exists() and not data.exists():
        retained_id(previous)
        previous.rename(data)
    current = retained_id(data) if data.exists() else None
    if source is None:
        if not current:
            raise install.WrongInput('Run Easy Setup and select your USA disc ISO or extracted folder.')
        game_files(data, manifest, retained=True)
        yield data, current
        return
    check_path(source)
    source = source.resolve()
    if source == data and current:
        game_files(data, manifest, retained=True)
        yield data, current
        return
    if root.is_relative_to(source) or source.is_relative_to(data):
        raise install.WrongInput('Choose a separate game folder outside the installation.')
    if source.is_dir():
        print('progress 0.1 Checking the extracted game', flush=True)
        files = game_files(source, manifest)
        digest = hashlib.sha256()
        for name in files:
            sha = manifest['xex']['sha256'] if name == 'default.xex' else install.sha256(source / name)
            digest.update(sha.encode('ascii'))
        identity = digest.hexdigest()
    else:
        print('progress 0.1 Verifying the disc image', flush=True)
        install.check_iso_size(source, manifest)
        extractor = install.verify_iso(package, root, source, manifest)
        identity = manifest['iso']['sha256']
    damaged = False
    if current:
        try:
            game_files(data, manifest, retained=True)
        except install.WrongInput:
            # A marked copy can lose a file between launches. Let a fresh
            # selection repair it, preserving unknown files outside the cache.
            damaged = True
        if not damaged and current == identity:
            yield data, current
            return
    # The launcher's scratch directory is on the same volume and is cleared
    # even on cancellation. Never implicitly use the system temporary folder.
    scratch = root.parent / '.recomplauncher-tmp'
    if not scratch.is_dir() or scratch != Path(os.environ.get('TMPDIR', '')):
        scratch = root
    check_path(scratch)
    with tempfile.TemporaryDirectory(dir=scratch, prefix='.fnr3-import-') as work:
        stage = Path(work) / 'game-data'
        print('progress 0.35 Importing game files', flush=True)
        if source.is_dir():
            stage.mkdir()
            for name in files:
                target = stage / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source / name, target)
        else:
            install.extract_iso(extractor, source, stage, manifest)
            try:
                game_files(stage, manifest, retained=True, verified_xex=True)
            except install.WrongInput as error:
                raise ValueError('Extraction incomplete. Check available space and run Easy Setup again.') from error
        with (stage / COPY_MARKER).open('x', encoding='ascii') as marker:
            marker.write(identity)
        # Run both generators before replacing a working installation.
        yield stage, identity
        if current:
            if previous.exists():
                # A previous run stopped after publishing its copy. Only
                # retire a backup with our marker and the exact disc inventory.
                retained_id(previous)
                game_files(previous, manifest, retained=True)
                previous.rename(Path(work) / 'interrupted')
            data.rename(previous)
        stage.rename(data)
        if current:
            if damaged:
                previous.rename(root / ('.fnr3-incomplete-' + uuid.uuid4().hex))
            else:
                previous.rename(Path(work) / 'old')


def setup(package, root, args, prepare):
    ready = root / '.fnr3-ready'
    data = root / 'game-data'
    sources = [path for path in (args.game, args.game_data_root, args.iso) if path is not None]
    if len(sources) > 1 or (sources and not args.prepare_only):
        raise ValueError('Select one game copy in Easy Setup before pressing Play.')
    manifest = json.loads((package / 'support/input-manifest.json').read_text(encoding='utf-8'))
    try:
        if args.prepare_only or args.regenerate_assets:
            ready.unlink(missing_ok=True)
            copy = import_copy(package, root, sources[0] if sources else None, manifest)
        else:
            if not ready.is_file() or not data.is_dir():
                raise ValueError('Run Easy Setup in RecompLauncher before pressing Play.')
            check_path(data / 'default.xex')
            install.verify_data(data, manifest)
            copy = nullcontext((data, retained_id(data)))
        for name in ('port-overrides', 'input-glyphs'):
            for path in (root / 'cache' / name).rglob('*'):
                check_path(path)
        with copy as (source, identity):
            frontend, glyphs, build, rebuilt = prepare(
                package, source, root / 'cache', args.regenerate_assets, copy_id=identity, ready=ready)
        if not ready.is_file() or ready.read_text(encoding='utf-8', errors='replace').strip() != build:
            with tempfile.NamedTemporaryFile(mode='w', dir=root, delete=False) as output:
                output.write(build + '\n')
            Path(output.name).replace(ready)
        if args.prepare_only:
            print('progress 1 Ready' if rebuilt else 'progress 1 Already built', flush=True)
    except install.WrongInput as error:
        raise ValueError(f'wrong-input game {error}') from error
    except subprocess.CalledProcessError as error:
        reason = error.stderr or ''
        if any(message in reason for message in ('unsupported retail resource SHA256',
                                                  'Original glyph hash mismatch',
                                                  'unsupported frontend sibling inventory')):
            raise ValueError('wrong-input game Choose an unmodified Fight Night Round 3 (USA) copy.') from error
        if reason:
            print(reason, file=sys.stderr)
        raise ValueError('Could not generate assets. Check free space and run Easy Setup again.') from error
    return data, frontend, glyphs
