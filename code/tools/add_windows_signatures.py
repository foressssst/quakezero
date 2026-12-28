import argparse
import hashlib
import os
import re
import struct
import sys
import zipfile
from io import BytesIO

WINDOWS = {
    'game': re.compile(r'^(?:quakezero|ioquakelive)-windows-(?:x64|arm64)\.zip$'),
    'launcher': re.compile(r'^quakezero-setup-windows-(?:x64|arm64)\.exe$'),
}
LAUNCHERS = ('quakezero-launcher.exe', 'ioquakelive-launcher.exe')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def is_program(name):
    return name.lower().endswith(('.exe', '.dll'))


def is_pack(name):
    return name.lower().endswith('.pk3')


def programs(archive, folder=''):
    for info in archive.infolist():
        if is_program(info.filename):
            yield folder + info.filename, archive.read(info)
        elif is_pack(info.filename):
            with zipfile.ZipFile(BytesIO(archive.read(info))) as pack:
                yield from programs(pack, f'{folder}{info.filename}/')


def header(data):
    if len(data) < 0x40 or data[:2] != b'MZ':
        raise ValueError('not a Windows program')
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0':
        raise ValueError('not a Windows program')
    optional = pe + 24
    magic = struct.unpack_from('<H', data, optional)[0]
    if magic not in (0x10b, 0x20b):
        raise ValueError('unknown program format')
    return optional + 64, optional + (96 if magic == 0x10b else 112) + 4 * 8


def is_signed(data):
    return struct.unpack_from('<II', data, header(data)[1])[1] != 0


def without_signature(data):
    checksum, security = header(data)
    offset, size = struct.unpack_from('<II', data, security)
    out = bytearray(data)
    if size:
        if offset % 8 or offset + size != len(data):
            raise ValueError('the signature is not at the end of the file')
        del out[offset:]
    out[checksum:checksum + 4] = bytes(4)
    out[security:security + 8] = bytes(8)
    out += bytes(-len(out) % 8)
    return bytes(out)


def replacement(name, data, bundle, skip):
    if is_signed(data):
        return None
    signed = bundle.get(sha256(data))
    if signed is None:
        if name.rsplit('/', 1)[-1] in skip:
            return None
        sys.exit(f'{name}: no signed copy')
    if not is_signed(signed) or without_signature(signed) != without_signature(data):
        sys.exit(f'{name}: the signed copy is not the same program')
    return signed


def sign_zip(source, target, bundle, skip, folder=''):
    changed = {}
    with zipfile.ZipFile(source) as old, zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as new:
        new.comment = old.comment
        for info in old.infolist():
            data = old.read(info)
            name = folder + info.filename
            if is_program(name):
                signed = replacement(name, data, bundle, skip)
                if signed is not None:
                    changed[name] = data = signed
            elif is_pack(name):
                pack = BytesIO()
                found = sign_zip(BytesIO(data), pack, bundle, skip, f'{name}/')
                if found:
                    changed.update(found)
                    data = pack.getvalue()
            entry = zipfile.ZipInfo(info.filename, info.date_time)
            entry.compress_type = info.compress_type
            entry.external_attr = info.external_attr
            entry.create_system = info.create_system
            new.writestr(entry, data)
    return changed


def read_list(path):
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().split('\n')
    if lines.pop() != '':
        sys.exit('files.txt has an unexpected format')
    header = [l for l in lines if l.startswith('#')]
    files = [l.split(' ') for l in lines[len(header):]]
    if lines[:len(header)] != header or not all(len(l) == 3 for l in files):
        sys.exit('files.txt has an unexpected format')
    return header, files


def apply(kind, files, bundle_path, output, skip=()):
    with zipfile.ZipFile(bundle_path) as z:
        bundle = {i.filename: z.read(i) for i in z.infolist()}
    os.makedirs(output, exist_ok=True)
    changed = {}
    lines, listed = read_list(os.path.join(files, 'files.txt'))
    for name, size, digest in listed:
        if WINDOWS[kind].match(name):
            source = os.path.join(files, name)
            target = os.path.join(output, name)
            with open(source, 'rb') as f:
                data = f.read()
            if str(len(data)) != size or sha256(data) != digest:
                sys.exit(f'{name}: does not match files.txt')
            if kind == 'game':
                found = sign_zip(source, target, bundle, skip)
            else:
                signed = replacement(name, data, bundle, skip)
                found = {name: signed} if signed is not None else {}
                with open(target, 'wb') as f:
                    f.write(signed if signed is not None else data)
            if not found:
                os.remove(target)
            else:
                with open(target, 'rb') as f:
                    data = f.read()
                size, digest = str(len(data)), sha256(data)
                changed.update({f'{name}/{k}' if kind == 'game' else k: v for k, v in found.items()})
        lines.append(f'{name} {size} {digest}')
    if not changed:
        sys.exit('nothing to sign')
    with open(os.path.join(output, 'files.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    return changed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--kind', choices=sorted(WINDOWS), required=True)
    ap.add_argument('--files', required=True)
    ap.add_argument('--bundle', required=True)
    ap.add_argument('--output', required=True)
    ap.add_argument('--programs')
    ap.add_argument('--skip-launcher', action='store_true')
    args = ap.parse_args()
    changed = apply(args.kind, args.files, args.bundle, args.output, LAUNCHERS if args.skip_launcher else ())
    for name, data in changed.items():
        print(f'{name}: same program, signed')
        if args.programs:
            os.makedirs(args.programs, exist_ok=True)
            with open(os.path.join(args.programs, f'{sha256(data)[:16]}-{name.rsplit("/", 1)[-1]}'), 'wb') as f:
                f.write(data)


if __name__ == '__main__':
    main()
