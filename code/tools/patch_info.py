#!/usr/bin/env python3
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SHAPES = {
    'stable': r'\d+\.\d+\.\d+',
    'experimental': r'\d+\.\d+\.\d+-preview-\d+',
    'beta': r'\d+\.\d+\.\d+-beta-\d+',
}
HOTFIX = r'(\d+\.\d+\.\d+) Hotfix(?: ([2-9]|[1-9]\d+))?'


def key(version):
    m = re.fullmatch(r'(\d+)\.(\d+)\.(\d+)(?:-(beta|preview)-(\d+))?', version)
    stage = {'beta': 0, 'preview': 1, None: 2}[m.group(4)]
    return int(m.group(1)), int(m.group(2)), int(m.group(3)), stage, int(m.group(5) or 0)


def read_code(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        text = f.read()
    version = re.search(r'^#define PRODUCT_VERSION "([^"]+)"', text, re.M).group(1)
    shown = re.search(r'^#define PRODUCT_VERSION_SHOWN (?:"([^"]+)"|PRODUCT_VERSION)\s*$', text, re.M).group(1)
    return version, shown or version


def problem(version, shown):
    if not any(re.fullmatch(shape, version) for shape in SHAPES.values()):
        return f'{version} is not X.Y.Z, X.Y.Z-preview-N or X.Y.Z-beta-N'
    if shown == version:
        return None
    hotfix = re.fullmatch(HOTFIX, shown)
    if not hotfix:
        return f'the visible version must be {version}, or "X.Y.Z Hotfix" when it is a hotfix, not {shown}'
    if not re.fullmatch(SHAPES['stable'], version) or key(version) <= key(hotfix.group(1)):
        return f'{shown} needs an internal X.Y.Z version above {hotfix.group(1)}, not {version}'
    return None


def main():
    version, shown = read_code(os.path.join(HERE, '..', 'qcommon', 'q_shared.h'))
    wrong = problem(version, shown)
    if wrong:
        sys.exit(f'::error::{wrong}')
    if sys.argv[1:] == ['title']:
        print(shown)
    elif shown != version:
        print(f'#name {shown}')


if __name__ == '__main__':
    main()
