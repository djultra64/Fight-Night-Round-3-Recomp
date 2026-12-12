#!/usr/bin/env python3
"""Validated native60 transform of private codegen output. Project work: djultra64.

Never modifies its input. Output contains generated game code and stays private.
Every invocation starts from original generated code; patched input is rejected.
"""
import argparse
import hashlib
from pathlib import Path
import re

# Validate the callback even though its original implementation is retained.
VOLUME_HOOKS = {
    '822499A0': ('8c9bf2d7a18c032f441926903d3336b43343fdcddd99d3338911c8fd8c697489', None, None),
    '82522AB8': ('db3b00d27d466c13863808e075950689db71905ec4c447619b3831eb7ce84965',
                 '82522DF0', 'ReadColors'),
    '8252DD70': ('9c66b4b866ebc0fdb86403df724492e7d65b90f8100164e9a7ed91a652ca6936',
                 '8252E218', 'ClampColors'),
    '8252F0D8': ('033b86c539ca75f7ac2cc6ef8afc56a018a75c90cd856cb5811e91415b2c6b60',
                 '8252F224', 'StoreColors'),
}
# Pin the predicate owners, worker, notification and waiter together. The
# register carrying the request is live only at the identified call sites.
# The fourth caller of the waiter is the worker's own queue wait (8235F70C).
IO_WAIT_CALLERS = ('8235EA2C', '8235E99C', '8235EABC')
IO_WAIT_PROTOCOL = {
    '8235E928': '5b2d9dfdd0e4d8c9df233ac423165c078836d5e3f5008d905258ee97b6d5c1b4',
    '8235E9C8': '983cf182be0680065e251eef16b3e0463995ee3bf6f1a86a80025b48131520f7',
    '8235EA58': '824c03dcf8b265079c6e27bea89d4993e31e9202e509f93b59dce68575d5d0c5',
    '8235F620': '54db7bffeea2c5c84a31e2bc8f0369a5e428dec0db027c08db643323e9f926af',
    '8238C2E0': '97cfee08ac58fdd4e49941b5963901fbaf59699ea5c2d3fcbda1ebcbc7fad5e5',
    '8238C190': '597451d51e553a2559db14a760322345a1d900a750d7d782660f8b8478a65be3',
}
TARGETS = (*IO_WAIT_PROTOCOL, *VOLUME_HOOKS, '821EFB18', '8226E838', '82265A20', '82223260', '821A3D78', '821A3E58', '822552E8',
           '82315B70', '823042B0', '8240A628', '82248450', '82236220', '82224770')
FUNCTION = re.compile(r'^DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\) \{', re.MULTILINE)


def replace_exact(text, old, new, count=1):
    actual = text.count(old)
    if actual != count:
        raise ValueError(f'Expected {count} occurrences of {old!r}; found {actual}')
    return text.replace(old, new)


def before_epilogue(body, call, stack_size):
    marker = f'\t// addi r1,r1,{stack_size}\n'
    return replace_exact(body, marker, '\t' + call + ';\n' + marker)


def verify_original(address, body, digest):
    # Validate the complete function, independently of unit ordering and line endings.
    original, end, _ = body.partition('\n}')
    if not end or hashlib.sha256((original + end).encode()).hexdigest() != digest:
        raise ValueError(f'{address}: unexpected original code, review the fast path')


def patch_editor_mesh(body):
    verify_original('821EFB18', body,
                    '687324cd257f4915eb534d3a8efb09f09a47ca7ed94bd2713625e6785650c842')
    prologue = '\tREX_FUNC_PROLOGUE();\n'
    body = replace_exact(body, prologue, prologue + """
    fnr3::port::mesh::Set fnr3_vertices;
    const bool fnr3_editor = ctx.lr == 0x8222914C;
    bool fnr3_indexed = false;
""")
    # The original makes two passes. Re-read the list after allocation and
    # check that no output can overlap it before using the second snapshot.
    for outer, inner, count, mask, first, triangles in (
            ('821EFC14', '821EFC6C', 9, 8, 7, '0u'),
            ('821EFD04', '821EFD5C', 8, 7, 9, 'ctx.r30.u32')):
        start = 'loc_' + outer + ':'
        body = replace_exact(body, start, f"""
    fnr3_indexed = fnr3_editor && fnr3::port::mesh::Set::Eligible(
        ctx.r23.u32, ctx.r24.u32, ctx.r1.u32, ctx.r28.u32, ctx.r29.u32, {triangles});
    if (fnr3_indexed) {{
      fnr3_vertices.Build(ctx.r23.u32, ctx.r24.u32,
          [&](uint32_t addr) -> uint32_t {{ return REX_LOAD_U32(addr); }});
    }}
""" + start)
        loop = 'loc_' + inner + ':'
        body = replace_exact(body, loop, f"""
    // Repeating the last OR cannot change a membership bit. Execute the
    // final iteration normally to retain the original registers and flags.
    if (fnr3_indexed && ctx.r{first}.u32 < 65535 && ctx.r5.u32 < 65535 &&
        ctx.r6.u32 < 65535) {{
      ctx.r{mask}.u64 = fnr3_vertices.Mask(ctx.r{first}.u32, ctx.r5.u32, ctx.r6.u32);
      ctx.r10.u64 += 4 * (ctx.r24.u32 - 1);
      ctx.r{count}.u64 = 1;
    }}
""" + loop)
    return body


def patch_io_wait(body):
    # The completion worker publishes request+4 and signals without taking
    # the caller's outer mutex. Recheck inside the same global region as the
    # atomic waiter count used by the notifier. A pending request will be
    # registered before the notifier can inspect the count.
    prologue = '\tREX_FUNC_PROLOGUE();\n'
    callers = ' || '.join(f'ctx.lr == 0x{address}' for address in IO_WAIT_CALLERS)
    body = replace_exact(body, prologue, prologue +
                         f'\tconst bool fnr3_io_wait = {callers};\n')
    lock = '\tREX_ENTER_GLOBAL_LOCK();\n'
    load = '\t// lwarx r11,0,r31\n'
    # No waiter has been added. Leave the outer mutex owned by the caller,
    # restore the interrupt mask and use the original register epilogue.
    return replace_exact(body, lock + load, lock + """
    if (fnr3_io_wait && REX_LOAD_U32(ctx.r28.u32 + 4) != 0) {
        std::atomic_thread_fence(std::memory_order_seq_cst);
        ctx.msr = (ctx.r10.u32 & 0x8020) | (ctx.msr & ~0x8020);
        REX_LEAVE_GLOBAL_LOCK();
        ctx.r3.s64 = 0;
        goto loc_8238C2D4;
    }
""" + load)


def patch_function(address, body):
    if 'Fnr3' in body or 'fnr3_' in body:
        raise ValueError(f'{address}: input already patched or instrumented; regenerate original code')
    if address in IO_WAIT_PROTOCOL:
        verify_original(address, body, IO_WAIT_PROTOCOL[address])
        return patch_io_wait(body) if address == '8238C190' else body
    if address in VOLUME_HOOKS:
        digest, label, function = VOLUME_HOOKS[address]
        verify_original(address, body, digest)
        if not function:
            return body
        marker = f'loc_{label}:'
        # The address helpers preserve the platform-specific physical offset.
        call = f'    fnr3::port::volume::{function}(ctx,\n'
        if function == 'ReadColors':
            call += '        [&](uint32_t a) -> uint8_t { return REX_LOAD_U8(a); },\n'
        call += ('        [&](uint32_t a) -> uint32_t { return REX_LOAD_U32(a); },\n'
                 '        [&](uint32_t a, uint32_t v) { REX_STORE_U32(a, v); });\n')
        return replace_exact(body, marker, call + marker)
    if address == '821EFB18':
        return patch_editor_mesh(body)
    if address == '82224770':
        # Float-normalized collision planes can self-dot one ULP above 1.
        # acos then returns NaN, so duplicate planes fill the fixed local group
        # arrays and corrupt the guest stack. Repair only tiny domain overshoot
        # at this plane comparison; retain the original acos and invalid inputs.
        call = '\tctx.lr = 0x82224A84;\n\tsub_826F92D8(ctx, base);'
        return replace_exact(body, call,
            '\t// Fnr3: tolerate four float ULPs of normalized-plane roundoff.\n'
            '\tif (ctx.f1.f64 > 1.0 && ctx.f1.f64 <= 1.000000476837158203125)\n'
            '\t\tctx.f1.f64 = 1.0;\n'
            '\telse if (ctx.f1.f64 < -1.0 && ctx.f1.f64 >= -1.000000476837158203125)\n'
            '\t\tctx.f1.f64 = -1.0;\n' + call)
    if address == '82236220':
        body = replace_exact(body, '\tREX_FUNC_PROLOGUE();',
            '\tREX_FUNC_PROLOGUE();\n\tconst auto fnr3_scale = Fnr3EnginePrimitiveScale(base, ctx.lr);')
        # Scale final positions only: shared geometry, offsets, UVs and Z stay intact.
        body = replace_exact(body, '\t// beq cr6,0x82236448',
            '\tctx.f0.f64 = double(float(ctx.f0.f64 * fnr3_scale[0]));\n'
            '\tctx.f13.f64 = double(float(ctx.f13.f64 * fnr3_scale[1]));\n'
            '\t// beq cr6,0x82236448')
        return replace_exact(body, '\t// fcmpu cr6,f0,f12',
            '\tctx.f13.f64 = double(float(ctx.f13.f64 * fnr3_scale[0]));\n'
            '\tctx.f0.f64 = double(float(ctx.f0.f64 * fnr3_scale[1]));\n'
            '\t// fcmpu cr6,f0,f12')
    if address == '82315B70':
        return replace_exact(body, '\tif (!ctx.cr6.eq) goto loc_82315C40;',
                             '\tif (ctx.cr6.lt) goto loc_82315C40;')
    if address == '823042B0':
        body = replace_exact(body, '\ttemp.u32 = REX_LOAD_U32(ctx.r11.u32 + -4);',
                             '\ttemp.u32 = REX_LOAD_U32(0x82842B54);')
        return replace_exact(body, '\ttemp.u32 = REX_LOAD_U32(ctx.r11.u32 + 0);',
                             '\ttemp.u32 = REX_LOAD_U32(0x82842B58);')
    if address == '8240A628':
        return replace_exact(body, '\t// lbz r7,93(r11)',
                             '\tFnr3ScaleEngineFontMatrix(ctx, base);\n\t// lbz r7,93(r11)')
    if address == '82248450':
        for lr, texture in (('822486A0', 40), ('82248808', 44), ('822489F8', 44),
                            ('82248BC0', 44), ('82248C90', 40)):
            anchor = '\tctx.lr = 0x' + lr + ';\n\tsub_82379358(ctx, base);'
            body = replace_exact(body, anchor, '\tctx.lr = 0x' + lr + ';\n' +
                '\tFnr3DrawBloom(ctx, base, REX_LOAD_U32(ctx.r27.u32 + ' + str(texture) + '));')
        return body
    if address == '8226E838':
        # Restore before stock phase selection, then replay override after it.
        body = replace_exact(body, '\tREX_FUNC_PROLOGUE();',
                             '\tREX_FUNC_PROLOGUE();\n\tFnr3Native60Begin(base);')
        replace_exact(body, '\tREX_STORE_U32(ctx.r3.u32 + 484, ctx.r11.u32);', '')
        return before_epilogue(body, 'Fnr3ReplayPhaseEnd(base)', 96)
    if address == '82265A20':
        # This mode job owns the final stock clock write. Applying earlier is overwritten.
        replace_exact(body, '\tREX_STORE_U32(ctx.r3.u32 + 484, ctx.r11.u32);', '')
        return replace_exact(body, '\treturn;', '\tFnr3Native60End(base);\n\treturn;')
    if address == '821A3D78':
        replace_exact(body, '\t// lwz r31,8(r3)', '')
        return before_epilogue(body, 'Fnr3ReplaySequenceBegin(base,ctx.r31.u32)', 112)
    if address == '821A3E58':
        return replace_exact(body, '\tREX_FUNC_PROLOGUE();',
                             '\tREX_FUNC_PROLOGUE();\n\tFnr3ReplaySequenceEnd(base);')
    if address == '82223260':
        body = replace_exact(body, '\tuint32_t ea{};',
                             '\tuint32_t ea{};\n\tfnr3::port::timing::CrowdAdvance fnr3_crowd;')
        marker = '\tif (!ctx.cr6.gt) goto loc_82223340;'
        body = replace_exact(body, marker, marker +
                             '\n\tfnr3_crowd = fnr3::port::timing::AdvanceCrowd(ctx.f0.f64);')
        store = 'temp.f32 = float(ctx.f0.f64);\n\tREX_STORE_U32(ctx.r31.u32 + 832, temp.u32);'
        if body.count(store) != 2:
            raise ValueError('82223260: expected exactly two elapsed-sample stores')
        pos = body.index(store, body.index(store) + len(store))
        body = body[:pos] + body[pos:].replace(store,
                    'temp.f32 = fnr3_crowd.remainder;\n\tREX_STORE_U32(ctx.r31.u32 + 832, temp.u32);', 1)
        return replace_exact(body, 'ctx.r11.s64 = ctx.r11.s64 + 2;',
                             'ctx.r11.s64 = ctx.r11.s64 + fnr3_crowd.samples;')
    if address == '822552E8':
        body = replace_exact(body, '\tuint32_t ea{};',
                             '\tuint32_t ea{};\n\tconst float fnr3_replay_scale = Fnr3ReplayTickScale(base);')
        call = '\tsub_82255148(ctx, base);'
        body = replace_exact(body, call,
                 '\tctx.f1.f64 = double(float(ctx.f1.f64 * fnr3_replay_scale));\n' + call, 2)
        decrement = 'ctx.r11.s64 = ctx.r11.s64 + -1;'
        if body.count(decrement) != 2:
            raise ValueError('822552E8: expected countdown and state-transition decrements')
        countdown = '\t// lwz r11,44(r31)'
        replace_exact(body, countdown, '', 2)
        pos = body.index(countdown, body.index('sub_82255148'))
        at = body.index(decrement, pos)
        body = body[:at] + body[at:].replace(decrement,
                   'ctx.r11.u64 = Fnr3ReplayCountdown(ctx.r31.u32,ctx.r11.u32,fnr3_replay_scale);', 1)
        return replace_exact(body, 'ctx.f0.f64 = double(float(ctx.f13.f64 + ctx.f0.f64));',
                   'ctx.f0.f64 = double(float(ctx.f13.f64 + ctx.f0.f64 * fnr3_replay_scale));')
    raise ValueError('Unknown hook: ' + address)


def find_units(source):
    units = {}
    found = {}
    for path in sorted(source.glob('fnr3_recomp.*.cpp')):
        text = path.read_text(encoding='utf-8')
        functions = list(FUNCTION.finditer(text))
        selected = []
        for i, match in enumerate(functions):
            address = match.group(1)
            if address not in TARGETS:
                continue
            if address in found:
                raise ValueError('Duplicate guest function: ' + address)
            found[address] = path.name
            end = functions[i + 1].start() if i + 1 < len(functions) else len(text)
            selected.append((address, match.start(), end))
        if selected:
            units[path.name] = (text, selected)
    if set(found) != set(TARGETS):
        raise ValueError('Missing guest functions: ' + ', '.join(sorted(set(TARGETS) - set(found))))
    return units


def transform(source, output):
    source, output = Path(source), Path(output)
    if source.resolve() == output.resolve():
        raise ValueError('Generated originals and transformed copies must be separate')
    # Complete validation before writing any output; partial transforms never compile.
    transformed = {}
    for name, (text, functions) in find_units(source).items():
        for address, start, end in reversed(functions):
            try:
                text = text[:start] + patch_function(address, text[start:end]) + text[end:]
            except ValueError as error:
                raise ValueError(f'{name} / {address}: {error}') from error
        if any(address == '821EFB18' for address, *_ in functions):
            text = '#include "port_vertex_set.h"\n' + text
        if any(address in VOLUME_HOOKS for address, *_ in functions):
            text = '#include "port_career_native.h"\n' + text
        transformed[name] = '#include "port_timing.h"\n#include "port_resolution.h"\n' + text
    output.mkdir(parents=True, exist_ok=True)
    for name, text in transformed.items():
        path = output / name
        if not path.exists() or path.read_text(encoding='utf-8') != text:
            temporary = path.with_suffix(path.suffix + '.tmp')
            temporary.write_text(text, encoding='utf-8', newline='\n')
            temporary.replace(path)
    return sorted(transformed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, required=True)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--list', action='store_true', help='List affected units for CMake discovery')
    args = parser.parse_args()
    if args.list:
        print(';'.join(find_units(args.input)))
    elif args.output:
        transform(args.input, args.output)
    else:
        parser.error('--output is required unless --list is used')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit(str(error))
