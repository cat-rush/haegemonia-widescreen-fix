"""Build release-1.2.zip and its SHA-256 sidecar using only public files."""
import argparse
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
RELEASE = 'release-1.2'
SOURCE = ROOT / 'assets' / RELEASE
MANIFEST_SHA = '6b140c33256c706e88d07b7b2ab69687c61e0b2c996ef3cccd9696fce5a4a68e'
EXTRAS = ('LICENSE.txt', 'MANUAL.txt', 'FONTS-OFL.txt', 'Install.bat',
          'Restore.bat', 'D3D8TO9-LICENSE.txt')


def read(root, name):
    path = root / name
    if path.resolve() != path or not path.is_file():
        raise ValueError(f'Missing or linked file: {path}')
    return path.read_bytes()


def members(repack):
    # Only shipped files belong in the manifest. Setup generates the local
    # language list after MISSING.txt and restores them in reverse order.
    manifest = read(SOURCE, 'Files.sha256')
    if sha256(manifest).hexdigest() != MANIFEST_SHA:
        raise ValueError('Unexpected release-1.2 manifest')
    files = {}
    for line in manifest.decode('ascii').splitlines():
        digest, name = line.split('  ', 1)
        data = read(SOURCE, name)
        if sha256(data).hexdigest() != digest:
            raise ValueError(f'Changed release asset: {name}')
        files[name] = data

    if not repack:
        for name in ('d3d8.dll', 'd3d8to9.dll', 'hghook.ini'):
            files['Payload/' + name] = read(ROOT, name)
        if b'hook DLL loaded (1.2-v' not in files['Payload/d3d8.dll']:
            raise ValueError('Expected a Fix 1.2 build from build.bat')
        if files['Payload/d3d8to9.dll'] != read(ROOT, 'vendor/d3d8to9/d3d8to9.dll'):
            raise ValueError('Renderer differs from vendor/d3d8to9')

    new_manifest = ''.join(f'{sha256(data).hexdigest()}  {name}\n'
                           for name, data in files.items()).encode('ascii')
    setup = read(SOURCE, 'Setup.ps1')
    pin = MANIFEST_SHA.encode('ascii')
    if setup.count(pin) != 1:
        raise ValueError('Setup.ps1 does not reference the expected manifest')
    files['Files.sha256'] = new_manifest
    files['Setup.ps1'] = setup.replace(pin, sha256(new_manifest).hexdigest().encode('ascii'))
    for name in EXTRAS:
        files[name] = read(SOURCE, name)
    if not repack:
        for name in ('LICENSE.txt', 'MANUAL.txt'):
            files[name] = read(ROOT, name)
        files['D3D8TO9-LICENSE.txt'] = read(ROOT, 'vendor/d3d8to9/LICENSE.txt')
    return files


def package(repack=False):
    files = members(repack)
    dest = ROOT / (RELEASE + '.zip')
    sidecar = dest.with_suffix('.zip.sha256')
    with TemporaryDirectory(dir=ROOT) as tmp:
        archive = Path(tmp) / dest.name
        with ZipFile(archive, 'w') as z:
            for name, data in files.items():
                info = ZipInfo(name)  # Fixed timestamps and platform for repeatable archives.
                info.create_system = 0
                z.writestr(info, data, compress_type=ZIP_DEFLATED)
        with ZipFile(archive) as z:
            if z.namelist() != list(files) or any(z.read(k) != v for k, v in files.items()):
                raise ValueError('ZIP verification failed')
        checksum = sha256(archive.read_bytes()).hexdigest() + '  ' + dest.name
        (Path(tmp) / sidecar.name).write_bytes((checksum + '\r\n').encode('ascii'))
        archive.replace(dest)
        (Path(tmp) / sidecar.name).replace(sidecar)
    print(f'{len(files)} files verified: {checksum}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repack', action='store_true',
                        help='Use the complete shipped distribution instead of local build outputs')
    package(parser.parse_args().repack)
