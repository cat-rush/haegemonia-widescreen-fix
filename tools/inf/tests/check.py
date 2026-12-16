"""Exercise the Windows CLI on scratch files. Optional Game_Inf input is read-only."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import argparse
import struct


def invoke(*args, stdin='', success=True):
    result = run([tool, *args], input=stdin.encode('utf-8'), capture_output=True, timeout=60)
    assert (result.returncode == 0) == success, (args, result.returncode, result.stdout, result.stderr)
    return result.stdout + result.stderr


def check(tmp):
    source = tmp / 'Test font 字.inf'
    packed = tmp / 'packed.inf'
    decoded = tmp / 'decoded.inf'
    source.write_bytes(b'A=1.25e-7,1.25e12,-0\r\n')
    invoke('encode', source, packed)
    assert struct.unpack_from('<HB', packed.read_bytes(), 16) == (0, 3)
    for i, f in enumerate([1.25e-7, 1.25e12, -0.0]):
        off = 19 + 5*i
        assert packed.read_bytes()[off:off+5] == struct.pack('<Bf', 1, f)
    decoded.touch()  # MapEditor passes an already-created temporary output.
    invoke('decode', packed, decoded)
    assert decoded.read_bytes() == b'A=0.000000125,1250000000000,-0\r\n'
    assert b'IDENTICAL' in invoke('roundtrip', packed)

    text = (b'\xef\xbb\xbf[Start]\n{\n[Draw]{}\nshortcut=Console,KEY_BACK_QUOTE\n'
            b'Empty= ; comment\nQuoted=""\nLabel="a, b; \\"quoted\\""\nPath="a b\\c"\n}\n')
    source.write_bytes(text)
    assert b'sections=2 items=5' in invoke('check', source)
    invoke(source, stdin='\n')
    assert source.read_bytes() == text
    invoke(source, stdin='yes\n')
    binary = source.read_bytes()
    assert binary.startswith(bytes.fromhex('ada5ffff'))
    invoke(source, stdin='y\n')
    assert b'Empty=\r\n\tQuoted=""' in source.read_bytes()
    assert b'Label="a, b; \\"quoted\\""' in source.read_bytes()
    invoke('encode', source)
    assert source.read_bytes() == binary

    short = tmp / 'short file.inf'
    short.write_bytes(b'A=1')
    assert b'items=1' in invoke('check', short)
    line = f'check "{short}"\n"{short}"\nn\nexit\n'
    assert invoke(stdin=line).count(b'items=1') == 2
    line = f'check "{source}"\n{source}\nn\nexit\n'
    assert invoke(stdin=line).count(b'items=5') == 2
    assert source.read_bytes() == binary
    assert short.read_bytes() == b'A=1'
    invoke('encode', short, packed, decoded, success=False)
    bad = tmp / 'bad.inf'
    for raw in [b'A='+b'1,'*255+b'1', b'[A]{\nKey="missing', b'X=123\0extra', b'A=1,']:
        bad.write_bytes(raw)
        invoke('encode', bad, success=False)
        assert bad.read_bytes() == raw
    bad.write_bytes(binary[:-1])
    invoke('decode', bad, source, success=False)
    assert source.read_bytes() == binary
    with short.open('rb'):
        invoke('encode', short, success=False)
    assert short.read_bytes() == b'A=1' and not list(tmp.glob('*.tmp'))

    tree = tmp / 'mixed files'
    tree.mkdir()
    (tree / 'broken.inf').write_bytes(binary[:-1])
    (tree / 'ok.INF').write_bytes(binary)
    (tree / 'text.inf').write_bytes(text)
    out = tmp / 'output'
    result = invoke('decodeall', tree, out, success=False)
    assert b'1 failed' in result and b'1 skipped' in result and (out / 'ok.INF').is_file()
    invoke('decodeall', tree, tree / 'child', success=False)
    assert not (tree / 'child').exists()
    invoke('decodeall', tmp / 'missing', out, success=False)
    print('CLI, drop confirmation, converter, invalid input, locked output and mixed batch passed')


def corpus(tmp, root):
    out = tmp / 'decoded'
    print(invoke('decodeall', root, out).decode('utf-8'))
    count = 0
    different = []
    for path in out.rglob('*.inf'):
        packed = tmp / 'again.inf'
        invoke('encode', path, packed)
        if packed.read_bytes() != (root / path.relative_to(out)).read_bytes():
            different.append(path.relative_to(out))
        count += 1
    assert count and not different, (count, len(different), different[:5])
    print(f'{count} binary files reproduced byte-for-byte via text')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('game_inf', type=Path, nargs='?')
    options = parser.parse_args()
    tool = options.exe.resolve()
    with TemporaryDirectory() as scratch:
        check(Path(scratch))
        if options.game_inf:
            corpus(Path(scratch), options.game_inf.resolve())
