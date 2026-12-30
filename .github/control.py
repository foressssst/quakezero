import json
import os
import re
import subprocess
import sys

ZERO = '0' * 40
VACIO = '4b825dc642cb6eb9a060e54bf8d69288fbee4904'
LICENCIA = re.compile(r'licen[cs]|copyright|public[ -]domain|based on', re.I)
PUBLICA = re.compile(r'(pre)?release:', re.I)

TERCEROS = ('code/AL/', 'code/zlib/', 'code/libdeflate/', 'code/jpeg-8c/', 'code/libjpeg-turbo/', 'code/libs/', 'code/libogg/', 'code/libvorbis/', 'code/opus/',
            'code/opusfile/', 'code/curl/', 'code/SDL3/', 'code/autoupdater/', 'code/renderercommon/vulkan/', 'code/pl_mpeg/', 'node_modules/')
SUELTOS = {'code/qcommon/unzip.c', 'code/qcommon/unzip.h', 'code/qcommon/ioapi.c', 'code/qcommon/ioapi.h',
           'code/qcommon/md5.c', 'code/qcommon/puff.c', 'code/qcommon/puff.h', 'code/sys/sys_autoupdater.c',
           'code/renderervk/shaders/spirv/shader_data.c'}
TIPO_C = ('.c', '.h', '.cpp', '.m', '.glsl', '.frag', '.vert', '.tmpl', '.s', '.rc', '.menu', '.shader', '.cfg')
TIPO_WEB = ('.ts', '.tsx', '.js', '.jsx', '.mjs', '.cjs', '.css')
TIPO_GATO = ('.py', '.sh', '.yml', '.yaml', '.cmake', '.mk', '.ps1', '.psm1')
NOMBRES_GATO = ('Makefile', 'CMakeLists.txt', 'Dockerfile')
TIPO_XML = ('.vcxproj', '.filters', '.props', '.targets', '.plist', '.xml', '.manifest')


def git(*args):
    r = subprocess.run(['git'] + list(args), capture_output=True)
    return r.returncode, r.stdout.decode('utf-8', 'replace')


def patrones():
    crudo = os.environ.get('CONTROL_PATRONES', '')
    if not crudo:
        return None
    return {k: re.compile(v, re.I | re.M) for k, v in json.loads(crudo).items()}


def sin_cadenas(linea, plantillas=False):
    linea = re.sub(r'"(?:\\.|[^"\\])*"', '""', linea)
    linea = re.sub(r"'(?:\\.|[^'\\])*'", "''", linea)
    return re.sub(r'`(?:\\.|[^`\\])*`', '``', linea) if plantillas else linea


def tercero(ruta):
    return ruta in SUELTOS or ruta.startswith(TERCEROS) or ruta.endswith('.pbxproj')


def comenta(ruta, linea, numero):
    nombre = os.path.basename(ruta)
    ext = os.path.splitext(nombre)[1].lower()
    s = linea.strip()
    if ext in TIPO_C or (ext == '.txt' and ruta.startswith('ui/')):
        t = sin_cadenas(linea)
        return '//' in t or '/*' in t
    if ext in TIPO_WEB:
        t = sin_cadenas(linea, True)
        return re.search(r'(?<![:/])//|/\*', t) is not None
    if ext in TIPO_XML:
        return '<!--' in linea
    if ext in ('.bat', '.cmd'):
        return re.match(r'\s*(rem\b|::)', linea, re.I) is not None
    if ext in TIPO_GATO or nombre in NOMBRES_GATO:
        if numero == 1 and s.startswith('#!'):
            return False
        if ext in ('.ps1', '.psm1') and '<#' in linea:
            return True
        return s.startswith('#') or re.search(r'\s#(\s|$)', sin_cadenas(linea)) is not None
    return False


def cabecera(ruta, lineas):
    exentas = set()
    dentro = False
    for i, linea in enumerate(lineas, 1):
        s = linea.strip()
        if dentro:
            exentas.add(i)
            dentro = '*/' not in s
            continue
        if not s or comenta(ruta, linea, i):
            exentas.add(i)
            dentro = '/*' in s and '*/' not in s.split('/*', 1)[1]
            continue
        break
    texto = '\n'.join(lineas[i - 1] for i in sorted(exentas))
    return exentas if LICENCIA.search(texto) else set()


def agregadas(base, sha, ruta):
    _, diff = git('diff', '-U0', '--no-color', '--no-ext-diff', base, sha, '--', ruta)
    numeros = set()
    for m in re.finditer(r'^@@ -\S+ \+(\d+)(?:,(\d+))? @@', diff, re.M):
        inicio, cantidad = int(m.group(1)), int(m.group(2) or 1)
        numeros.update(range(inicio, inicio + cantidad))
    return numeros


def revisar_arbol(base, sha, publico, p, fallas):
    _, estado = git('diff', '--name-status', '-M', '--no-color', base, sha)
    for fila in estado.splitlines():
        partes = fila.split('\t')
        if not partes or partes[0].startswith('D'):
            continue
        ruta, nuevo = partes[-1], partes[0].startswith('A')
        if publico and p['nombres'].search(ruta):
            fallas.append(f'archivo no permitido: {ruta}')
        if tercero(ruta):
            continue
        codigo, texto = git('show', f'{sha}:{ruta}')
        if codigo or '\x00' in texto:
            continue
        lineas = texto.splitlines()
        exentas = cabecera(ruta, lineas) if nuevo else set()
        for n in sorted(agregadas(base, sha, ruta)):
            if n > len(lineas):
                continue
            linea = lineas[n - 1]
            if n not in exentas and comenta(ruta, linea, n):
                fallas.append(f'comentario en {ruta}:{n}')
            if p['ia_codigo'].search(linea) or (publico and p['metodo'].search(linea)):
                fallas.append(f'texto no permitido en {ruta}:{n}')


def revisar_commit(sha, publico, desde_pr, p, fallas):
    _, mensaje = git('log', '-1', '--format=%B', sha)
    corto = sha[:8]
    if desde_pr:
        if PUBLICA.match(mensaje):
            fallas.append(f'{corto}: una versión solo se publica desde main, no desde un pull request')
        return
    if p['ia'].search(mensaje):
        fallas.append(f'{corto}: el mensaje tiene texto no permitido')
    if publico and (p['metodo'].search(mensaje) or p['direccion'].search(mensaje)):
        fallas.append(f'{corto}: el mensaje tiene texto no permitido')


def main():
    publico = len(sys.argv) > 1 and sys.argv[1] == 'publico'
    p = patrones()
    desde_pr = os.environ.get('EVENTO') == 'pull_request'
    if p is None and not desde_pr:
        print('Falta el secreto CONTROL_PATRONES.')
        return 1
    cabeza = os.environ['CABEZA']
    base = os.environ.get('BASE', '')
    if not base or base == ZERO or git('cat-file', '-e', base)[0] != 0:
        _, padres = git('log', '-1', '--format=%P', cabeza)
        base = padres.split()[0] if padres.split() else VACIO
    if desde_pr:
        _, comun = git('merge-base', base, cabeza)
        base = comun.strip() or base
    fallas = []
    _, lista = git('rev-list', cabeza, '--not', base) if base != VACIO else git('rev-list', cabeza)
    for sha in lista.split():
        revisar_commit(sha, publico, desde_pr, p, fallas)
    if not desde_pr:
        revisar_arbol(base, cabeza, publico, p, fallas)
    if fallas:
        print('El control encontró problemas:')
        for f in fallas[:60]:
            print('  ' + f)
        if len(fallas) > 60:
            print(f'  ... y {len(fallas) - 60} más')
        return 1
    print('Control sin observaciones.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
