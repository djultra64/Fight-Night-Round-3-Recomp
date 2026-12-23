#!/usr/bin/env python3
"""Find guest functions whose address is taken but that were never recompiled.

An indirect call to one of them ends the game with "Call to invalid or
unregistered function". Every address the original image stores in its data or
builds in code must be a registered function, a place inside generated code
reached only by its own function, or a recognized table. Anything else fails.

Reads the original executable and the private generated code. Prints addresses
only, never guest code. A clean result cannot prove that no address is computed
in some other way at run time. Project work: djultra64.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct

BASE = 0x82000000
BLR, BCTR = 0x4E800020, 0x4E800420
# Interior code addresses that data words contain by coincidence. 0x827914EC
# belongs to a packed byte table (its neighbours are 000C8301, 83028203...).
COINCIDENCES = {(0x827914EC, 0x820E8104)}
DEFINE = re.compile(r'DEFINE_REX_FUNC\((\w+)\) \{')
MAPPING = re.compile(r'\{ 0x([0-9A-F]{8}), (\w+) \}')
# X-form instructions (primary opcode 31) that write rA, or no general register.
WRITES_RA = {24, 26, 27, 28, 58, 60, 124, 284, 316, 412, 444, 476, 536, 539, 792, 794, 824,
             826, 827, 922, 954, 986}
WRITES_NONE = {0, 4, 6, 7, 32, 38, 39, 54, 68, 71, 86, 103, 135, 144, 146, 149, 150, 151, 167, 178,
               199, 214, 215, 231, 246, 278, 359, 407, 467, 470, 487, 519, 535, 551, 567, 598,
               599, 631, 647, 661, 662, 663, 679, 695, 727, 725, 759, 854, 918, 983, 1014}


def retail_key(sdk):
    """The SDK already carries the public constant that opens retail executables."""
    text = (Path(sdk) / 'src/system/xex_module.cpp').read_text(encoding='utf-8')
    values = re.search(r'xe_xex2_retail_key\[16\] = \{([^}]*)\}', text)
    key = bytes(int(value, 16) for value in re.findall(r'0x[0-9A-Fa-f]{2}', values[1])) if values else b''
    if len(key) != 16:
        raise ValueError('The SDK does not provide the executable key')
    return key


def aes_tables():
    exp, value = [], 1
    for _ in range(255):
        exp.append(value)
        value ^= (value << 1) ^ (0x11B if value & 0x80 else 0)
    log = {number: index for index, number in enumerate(exp)}
    times = lambda a, b: exp[(log[a] + log[b]) % 255] if a and b else 0
    sbox = []
    for number in range(256):
        inverse = exp[-log[number] % 255] if number else 0
        sbox.append(0x63 ^ inverse ^ (inverse << 1 | inverse >> 7) & 255 ^ (inverse << 2 | inverse >> 6) & 255
                    ^ (inverse << 3 | inverse >> 5) & 255 ^ (inverse << 4 | inverse >> 4) & 255)
    inverse_sbox = bytes(sbox.index(number) for number in range(256))
    return bytes(sbox), inverse_sbox, {f: bytes(times(f, n) for n in range(256)) for f in (9, 11, 13, 14)}


def aes_cbc_decrypt(key, data):
    """AES-128-CBC with a zero vector, computed on 16 byte planes at once."""
    sbox, inverse_sbox, factor = aes_tables()
    words, rcon = [key[i:i + 4] for i in range(0, 16, 4)], 1
    for index in range(4, 44):
        word = words[-1]
        if index % 4 == 0:
            word = bytes(sbox[byte] for byte in word[1:] + word[:1])
            word = bytes([word[0] ^ rcon]) + word[1:]
            rcon = rcon << 1 ^ (0x11B if rcon & 0x80 else 0)
        words.append(bytes(a ^ b for a, b in zip(word, words[-4])))
    rounds = [b''.join(words[i:i + 4]) for i in range(0, 44, 4)]
    size = len(data) // 16
    if not size or len(data) % 16:
        raise ValueError('Encrypted data is not a whole number of blocks')

    def xor(*planes):
        total = 0
        for plane in planes:
            total ^= int.from_bytes(plane, 'little')
        return total.to_bytes(size, 'little')

    state = [xor(data[i::16], bytes([rounds[10][i]]) * size) for i in range(16)]
    for number in range(9, -1, -1):
        state = [state[(i - 4 * (i % 4)) % 16].translate(inverse_sbox) for i in range(16)]
        state = [xor(state[i], bytes([rounds[number][i]]) * size) for i in range(16)]
        if number:
            mixed = []
            for i in range(16):
                column, row = i - i % 4, i % 4
                mixed.append(xor(*(state[column + (row + step) % 4].translate(factor[f])
                                   for step, f in enumerate((14, 11, 13, 9)))))
            state = mixed
    previous = bytes(16) + data[:-16]
    result = bytearray(len(data))
    for i in range(16):
        result[i::16] = xor(state[i], previous[i::16])
    return bytes(result)


def load_image(xex, key):
    """Memory image of an encrypted executable with basic compression."""
    data = Path(xex).read_bytes()
    magic, _, header, _, security, count = struct.unpack_from('>4s5I', data)
    if magic != b'XEX2':
        raise ValueError('Not a supported executable')
    options = dict(struct.unpack_from('>II', data, 24 + 8 * i) for i in range(count))
    info = options[0x3FF]
    size, encryption, compression = struct.unpack_from('>IHH', data, info)
    if compression != 1 or encryption not in (0, 1) or options.get(0x10201) != BASE:
        raise ValueError('Unsupported executable layout')
    blocks = [struct.unpack_from('>II', data, info + 8 + 8 * i) for i in range((size - 8) // 8)]
    body = data[header:header + sum(length for length, _ in blocks)]
    if encryption:
        session = aes_cbc_decrypt(key, data[security + 0x150:security + 0x160])
        body = aes_cbc_decrypt(session, body)
    image, offset = bytearray(), 0
    for length, zeros in blocks:
        image += body[offset:offset + length] + bytes(zeros)
        offset += length
    if image[:2] != b'MZ':
        raise ValueError('The executable did not decode correctly')
    return bytes(image)


class Image:
    def __init__(self, data):
        self.data = data
        self.words = struct.unpack_from(f'>{len(data) // 4}I', data)
        pe, = struct.unpack_from('<I', data, 0x3C)
        count, = struct.unpack_from('<H', data, pe + 6)
        optional, = struct.unpack_from('<H', data, pe + 20)
        self.sections = {}
        for i in range(count):
            at = pe + 24 + optional + 40 * i
            size, start = struct.unpack_from('<II', data, at + 8)
            end = min(start + size, len(data)) & ~3
            self.sections[data[at:at + 8].rstrip(b'\0').decode('latin1')] = (BASE + start, BASE + end)

    def word(self, address):
        return self.words[(address - BASE) >> 2]

    def items(self, name):
        start, end = self.sections.get(name, (0, 0))
        return ((address, self.word(address)) for address in range(start, end, 4))


def branch_target(word, address):
    if word >> 26 == 18:
        offset = (word & 0x03FFFFFC ^ 0x02000000) - 0x02000000
    elif word >> 26 == 16:
        offset = (word & 0xFFFC ^ 0x8000) - 0x8000
    else:
        return None
    return (offset if word & 2 else address + offset) & 0xFFFFFFFF


def read_generated(directory, image):
    """Registered starts, and which generated functions contain each address."""
    directory = Path(directory)
    init = (directory / 'fnr3_init.cpp').read_text(encoding='utf-8')
    names = {name: int(address, 16) for address, name in MAPPING.findall(init)}
    owners, checked = {}, 0
    for path in sorted(directory.glob('fnr3_recomp.*.cpp')):
        address = start = None
        with path.open(encoding='utf-8') as stream:
            for line in stream:
                if line.startswith('\t// '):
                    if address is None:
                        raise ValueError(f'{path.name}: instruction outside a function')
                    text = line[4:].split()
                    if text[0] in ('b', 'bl'):
                        if branch_target(image.word(address), address) != int(text[1], 16):
                            raise ValueError(f'Generated code differs from the image at 0x{address:08X}')
                        checked += 1
                    owners.setdefault(address, set()).add(start)
                    address += 4
                elif line.startswith('loc_'):
                    address = int(line[4:12], 16)
                elif line.startswith('DEFINE_REX_FUNC('):
                    address = start = names[DEFINE.match(line)[1]]
    if not owners or not checked:
        raise ValueError('No generated code to check')
    return {address: name for name, address in names.items()}, owners, checked


def code_constants(image, starts, owners):
    """Yield (instruction, value) for every text address built from immediates."""
    low, high = image.sections['.text']
    known = {}
    for address, word in image.items('.text'):
        if address in starts:
            known.clear()
        if address not in owners:
            continue
        op, d, a = word >> 26, word >> 21 & 31, word >> 16 & 31
        value = target = None
        if op in (14, 15):
            immediate = ((word & 0xFFFF ^ 0x8000) - 0x8000) << (16 if op == 15 else 0)
            origin = 0 if a == 0 else known.get(a)
            target, value = d, None if origin is None else (origin + immediate) & 0xFFFFFFFF
        elif op in (24, 25):
            origin = known.get(d)
            target = a
            value = None if origin is None else origin | (word & 0xFFFF) << (16 if op == 25 else 0)
        elif op == 31:
            extended = word >> 1 & 0x3FF
            if extended == 444 and d == word >> 11 & 31:
                known[a] = known.get(d)
                continue
            target = None if extended in WRITES_NONE else a if extended in WRITES_RA else d
        elif op in (20, 21, 23, 26, 27, 28, 29, 30):
            target = a
        elif op in (7, 8, 12, 13, 32, 34, 40, 42, 58):
            target = d
        elif op in (33, 35, 41, 43):
            known[a] = None
            target = d
        elif op in (37, 39, 45, 49, 51, 53, 55) or op == 62 and word & 3 == 1:
            target = a
        if target is None:
            continue
        known[target] = value
        # A lone upper half is not an address yet.
        if value is not None and op in (14, 24) and low <= value < high and not value & 3:
            yield address, value


def scope_targets(image, starts):
    """Data words that belong to exception scope tables: {word address: value}."""
    text, rdata = image.sections['.text'], image.sections['.rdata']
    result = {}
    for address, handler in image.items('.text'):
        if handler not in starts or address + 4 >= text[1]:
            continue
        table = image.word(address + 4)
        if not rdata[0] <= table < rdata[1]:
            continue
        for at in range(table + 4, table + 4 + 16 * image.word(table), 4):
            if at >= rdata[1]:
                raise ValueError(f'Exception table at 0x{table:08X} exceeds its section')
            result[at] = image.word(at)
    return result


def extent(image, start, starts, owners, taken):
    """Bytes up to the unconditional exit that no forward branch jumps over."""
    limit, address, last = image.sections['.text'][1], start, start
    while address < limit and address not in owners and (address == start or address not in taken):
        word = image.word(address)
        if word == 0:
            break
        target = branch_target(word, address)
        if word >> 26 == 16 and target is not None and address < target < start + 0x1000 \
                and target not in owners and target not in taken:
            last = max(last, target)
        address += 4
        if (word in (BLR, BCTR) or word >> 26 == 18 and not word & 1) and address > last:
            break
    return address - start


def sweep(image, starts, owners):
    low, high = image.sections['.text']
    imports = {start + step for start, name in starts.items() if name.startswith('__imp__')
               for step in range(0, 16, 4)}
    scope = scope_targets(image, starts)
    references = {}
    for section in ('.rdata', '.data'):
        for at, value in image.items(section):
            if low <= value < high and not value & 3:
                references.setdefault(value, []).append((section, at))
    for address, begin in image.items('.pdata'):
        if (address - image.sections['.pdata'][0]) % 8 == 0 and low <= begin < high:
            references.setdefault(begin, []).append(('.pdata', address))
    for at, value in code_constants(image, starts, owners):
        references.setdefault(value, []).append(('code', at))

    def is_switch_table(address, at):
        """Consecutive addresses inside the very function that loads the table."""
        for i in range(3):
            owner = owners.get(image.word(address + 4 * i), set()) if address + 4 * i < high else set()
            if not owner & owners[at]:
                return False
        return True

    missing, interior = {}, {}
    count = dict(registered=0, local=0, exception=0, switch=0, coincidence=0)
    for value, sources in sorted(references.items()):
        if value in starts or value in imports:
            count['registered'] += 1
            continue
        kinds, left = set(), []
        for section, at in sources:
            if section == '.rdata' and at in scope:
                kinds.add('exception')
            elif section == 'code' and owners[at] & owners.get(value, set()):
                kinds.add('local')
            elif section == 'code' and value not in owners and is_switch_table(value, at):
                kinds.add('switch')
            elif (at, value) in COINCIDENCES:
                kinds.add('coincidence')
            else:
                left.append((section, at))
        for kind in kinds:
            count[kind] += 1
        if left:
            (interior if value in owners else missing)[value] = left
    taken = set(missing)
    rows = [{'address': value, 'size': extent(image, value, starts, owners, taken), 'references': refs}
            for value, refs in missing.items()]
    inside = [{'address': value, 'function': min(owners[value]), 'references': refs}
              for value, refs in interior.items()]
    return {'functions': len(starts), 'addresses': len(references),
            'accepted': count, 'missing': rows, 'interior': inside}


def where(references):
    return ', '.join(f'{section}@{at:08X}' for section, at in references[:3]) \
        + (f' and {len(references) - 3} more' if len(references) > 3 else '')


def check(xex, sdk, generated, digest=None, toml=False):
    """Print the result and return True when every address has its function."""
    if digest and hashlib.sha256(Path(xex).read_bytes()).hexdigest() != digest:
        raise ValueError('The executable differs from the supported edition')
    image = Image(load_image(xex, retail_key(sdk)))
    starts, owners, checked = read_generated(generated, image)
    result = sweep(image, starts, owners)
    accepted = ', '.join(f'{name} {number}' for name, number in result['accepted'].items())
    print(f"Guest function sweep: {result['functions']} registered functions, "
          f"{result['addresses']} addresses taken ({accepted}), "
          f"{checked} branches checked")
    for row in result['missing']:
        print(f"0x{row['address']:08X} = {{ size = 0x{row['size']:02X} }}" if toml else
              f"UNREGISTERED 0x{row['address']:08X}, {row['size']} bytes: {where(row['references'])}")
    for row in result['interior']:
        print(f"INTERIOR 0x{row['address']:08X} in sub_{row['function']:08X}: {where(row['references'])}")
    print(f"Unregistered functions with their address taken: {len(result['missing'])}. "
          f"Foreign references into a function: {len(result['interior'])}.")
    return not result['missing'] and not result['interior']


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--xex', type=Path, required=True)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--generated', type=Path, required=True)
    parser.add_argument('--toml', action='store_true', help='print entries to review for fnr3_analysis.toml')
    args = parser.parse_args()
    try:
        raise SystemExit(0 if check(args.xex, args.sdk, args.generated, toml=args.toml) else 1)
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit(f'Guest function sweep failed: {error}')
