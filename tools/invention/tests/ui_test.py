"""Exercise the compiled Win32 editor against temporary copies of Steam tables."""
import ctypes as ct
import csv
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess
import hashlib
import sys
import tempfile
import time


user = ct.windll.user32
user.SetProcessDPIAware()
send = user.SendMessageW
send.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
send.restype = wt.LPARAM
child = user.GetDlgItem


def await_window(proc, cls):
    for _ in range(100):
        hwnd = 0
        while hwnd := user.FindWindowExW(0, hwnd, cls, None):
            pid = wt.DWORD()
            user.GetWindowThreadProcessId(hwnd, ct.byref(pid))
            if pid.value == proc.pid and user.IsWindowVisible(hwnd):
                return hwnd
        time.sleep(.04)
    raise RuntimeError(f'{cls} not visible, exit: {proc.poll()}')


def read(hwnd):
    buf = ct.create_unicode_buffer(4096)
    send(hwnd, 13, len(buf), ct.addressof(buf))
    return buf.value


def capture(hwnd, dest):
    """Optional PrintWindow layout check; capture only this test window."""
    import struct
    import zlib
    gdi = ct.windll.gdi32
    bounds = wt.RECT()
    user.GetWindowRect(hwnd, ct.byref(bounds))
    w, h = bounds.right - bounds.left, bounds.bottom - bounds.top
    screen = user.GetDC(hwnd)
    dc = gdi.CreateCompatibleDC(screen)
    bitmap = gdi.CreateCompatibleBitmap(screen, w, h)
    old = gdi.SelectObject(dc, bitmap)
    time.sleep(.15)
    assert user.PrintWindow(hwnd, dc, 2)
    gdi.SelectObject(dc, old)
    bits = ct.create_string_buffer(w*h*4)
    info = struct.pack('<IiiHH24x', 40, w, -h, 1, 32)
    assert gdi.GetDIBits(dc, bitmap, 0, h, bits, info, 0)
    gdi.DeleteObject(bitmap)
    gdi.DeleteDC(dc)
    user.ReleaseDC(hwnd, screen)
    rgb = bytearray(w*h*3)
    for i in range(3):
        rgb[i::3] = bits.raw[2-i::4]
    def chunk(tag, data):
        return struct.pack('>I', len(data))+tag+data+struct.pack('>I', zlib.crc32(tag+data))
    data = b''.join(b'\0'+rgb[i:i+w*3] for i in range(0, len(rgb), w*3))
    dest.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', w,h,8,2,0,0,0))+
                     chunk(b'IDAT', zlib.compress(data))+chunk(b'IEND', b''))


def exercise(proc, work, images):
    main = await_window(proc, 'HgInventionEditor')
    panel = child(main, 29)
    def field(i): return child(panel, 1000+i)
    def command(i): send(main, 0x111, i, 0)
    def write(control, value):
        buf = ct.create_unicode_buffer(value)
        assert send(control, 12, 0, ct.addressof(buf))
    assert str(work) in read(main)
    assert 'Back up' in read(child(main, 36))
    assert send(child(main, 27), 0x1004, 0, 0) == 476
    if images: capture(main, images/'overview.png')
    def tab(index):
        send(child(main, 28), 0x1330, index, 0)  # TCM_SETCURFOCUS
        assert send(child(main, 28), 0x130b, 0, 0) == index
    write(child(main, 21), 'Bio_adv03')
    assert read(field(0)) == 'Bio_adv03'
    tab(1)
    assert read(field(0)) == 'Bio_adv00'
    if images: capture(main, images/'links.png')
    send(child(panel, 50), 0xf5, 0, 0)  # Follow base requirement
    assert read(field(0)) == 'Bio_bas00'
    command(18)
    assert read(field(0)) == 'Bio_adv00'
    tab(2)
    assert 'RATEOFFIRE' in read(field(0))
    if images: capture(main, images/'effects.png')
    tab(3)
    assert field(0)
    tab(4)
    assert 'reflexes' in read(field(2)).lower() or 'bio_adv03' in read(field(2)).lower()
    tab(0)
    assert not read(main).startswith('*')
    # Set a race option and check it survives rebuilding the inspector.
    send(field(8), 0x14e, 2, 0)
    send(panel, 0x111, 1008 | (1 << 16), field(8))
    tab(3)
    tab(0)
    assert read(field(8)) == 'AUTO'
    command(14)
    assert not read(main).startswith('*')
    write(child(main, 21), 'Genetic planning')
    assert read(field(0)) == 'Bio_bas02'
    assert read(field(4)) == '300'
    write(field(4), 'typo')
    user.PostMessageW(main, 0x111, 12, 0)
    dialog = await_window(proc, '#32770')
    assert not user.IsWindowEnabled(child(dialog, 1))
    send(child(dialog, 2), 0xF5, 0, 0)
    command(14)
    write(field(4), '333')
    assert read(main).startswith('*')
    command(14)
    assert read(field(4)) == '300'
    command(15)
    assert read(field(4)) == '333'
    command(19)
    assert read(field(0)) == 'Bio_bas02_copy'
    command(14)
    # Create in another table while the list is filtered. A rejected ID must
    # leave the dialog open and undo should remove the whole creation.
    user.PostMessageW(main, 0x111, 31, 0)
    dialog = await_window(proc, '#32770')
    assert read(dialog) == 'New invention'
    send(child(dialog, 201), 0x14e, 1, 0)
    write(child(dialog, 202), 'bio_bas02')
    send(child(dialog, 1), 0xf5, 0, 0)
    assert 'already used' in read(child(dialog, 204))
    write(child(dialog, 202), 'Rob_experimental')
    write(child(dialog, 203), 'Test invention')
    if images: capture(dialog, images/'new.png')
    send(child(dialog, 1), 0xf5, 0, 0)
    for _ in range(100):
        if read(field(0)) == 'Rob_experimental': break
        time.sleep(.02)
    assert read(field(0)) == 'Rob_experimental', read(field(0))
    command(14)
    assert send(child(main, 27), 0x1004, 0, 0) == 476
    command(15)
    assert read(field(1)) == 'Test invention'
    tab(4)
    # WM_SETTEXT doesn't send EN_CHANGE for multiline edits. Use the same
    # replace-selection path as a user paste.
    description = ct.create_unicode_buffer('Local test description')
    send(field(0), 0xc2, 1, ct.addressof(description))
    assert read(field(3)) == 'Local test description', [read(field(i)) for i in range(5)]
    if images: capture(main, images/'folder-text.png')
    tab(2)
    search, picker, add = [child(panel, i) for i in (32, 33, 34)]
    assert send(picker, 0x1004, 0, 0) == 272
    write(search, 'dummy_modifier')
    assert not user.IsWindowEnabled(add)
    write(search, 'population growth')
    assert send(picker, 0x1004, 0, 0) == 1
    send(add, 0xf5, 0, 0)
    assert read(field(0)) == 'POPULATION_GROWTH=0'
    amount = ct.create_unicode_buffer('15')
    send(field(0), 0xc2, 1, ct.addressof(amount))
    send(add, 0xf5, 0, 0)
    assert read(field(0)) == 'POPULATION_GROWTH=15'
    write(search, 'research capacity')
    assert send(picker, 0x1004, 0, 0) == 1
    # Exercise the real ListView drag threshold and panel drop target. Send
    # mouse messages only to our own test controls (no global input).
    user.SetWindowPos(main,0,0,0,0,0,3)  # The drop target must be visible to WindowFromPoint.
    rect = wt.RECT()
    user.GetClientRect(send(picker,0x101f,0,0), ct.byref(rect))  # LVM_GETHEADER
    start = ((rect.bottom+9)<<16) | 25
    user.PostMessageW(picker, 0x201, 1, start)
    user.PostMessageW(picker, 0x200, 1, start+25)
    time.sleep(.1)
    drop = wt.POINT(30, 15)
    user.ClientToScreen(field(0), ct.byref(drop))
    assert user.WindowFromPoint(drop)==field(0), 'Test editor covered by another window'
    drop = wt.POINT(30, 15)
    user.MapWindowPoints(field(0), panel, ct.byref(drop), 1)
    send(panel, 0x202, 0, (drop.y<<16) | drop.x)
    assert read(field(0)) == 'POPULATION_GROWTH=15; RESEARCH_CAPACITY=0', read(field(0))
    command(14)
    assert read(field(0)) == 'POPULATION_GROWTH=15'
    command(15)
    assert read(field(0)) == 'POPULATION_GROWTH=15; RESEARCH_CAPACITY=0'
    if images:
        user.MoveWindow(main, 10, 10, 930, 560, True)
        capture(main, images/'compact.png')
    user.PostMessageW(main, 0x111, 12, 0)
    dialog = await_window(proc, '#32770')
    assert 'Review changes' in read(dialog)
    assert '0 errors' in read(child(dialog, 101))
    assert 'Back up' in read(child(dialog, 105))
    if images: capture(dialog, images/'review.png')
    send(child(dialog, 1), 0xF5, 0, 0)
    assert not read(main).startswith('*')
    send(main, 0x10, 0, 0)
    assert proc.wait(5) == 0


def registration(editor, work, images=None):
    """Test the player's one-time link on a stock manifest in the sandbox."""
    root = Path(__file__).resolve().parents[3]
    sys.path.insert(0,str(root/'research'))
    from npc_data import inf
    installed = work.parent/'Game_Inf'/'Inventions'
    game_text = installed.parent/'GameText'
    game_text.mkdir(parents=True)
    work.rename(installed)
    manifest = game_text/'GameTexts.inf'
    subprocess.run([editor.with_name('inftool.exe'), 'encode', root/'decoded_gameinf/GameText/gametexts.inf', manifest],check=True)
    before = manifest.read_bytes()
    print('Test manifest:',hashlib.sha256(before).hexdigest())
    def lists():
        return {lang.name:lang.items for lang in inf(manifest).sub('GameTextsList').children}
    stock = lists()
    assert len(stock) == 9
    proc = subprocess.Popen([editor,installed])
    try:
        main = await_window(proc, 'HgInventionEditor')
        for enable in (True,False):
            if images:
                if not enable: user.MoveWindow(main, 10, 10, 930, 560, True)
                capture(main, images/('unregistered.png' if enable else 'registered.png'))
            user.PostMessageW(main, 0x111, 37, 0)
            dialog = await_window(proc, '#32770')
            assert read(dialog)=='Vanilla game text', (enable, read(dialog),read(child(dialog,65535)))
            user.PostMessageW(dialog, 0x111, 6, 0)  # Yes
            for _ in range(100):
                if not user.IsWindow(dialog): break
                time.sleep(.02)
            result=await_window(proc, '#32770')
            assert read(result)=='Haegemonia Invention Editor'
            # Let the stock message box finish creating its OK control before dismissal.
            time.sleep(.15)
            send(result,0x10,0,0)
            for _ in range(100):
                if not user.IsWindow(result): break
                time.sleep(.02)
            assert not user.IsWindow(result), (read(result), read(child(result,65535)))
            addition=[('GameText','game_inf/inventions/inventiontext.lng')] if enable else []
            assert lists()=={name:items+addition for name,items in stock.items()}
            assert read(child(main,38))==('Registered' if enable else 'Not registered')
            assert (game_text/'GameTexts.inf.invention.bak').read_bytes()==before
        assert manifest.read_bytes()==before
        send(main, 0x10, 0, 0)
        assert proc.wait(5)==0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    print('Passed: toolbar status followed all nine language lists and the exact manifest was restored.')


if __name__ == '__main__':
    source = Path(sys.argv[1])
    editor = Path(__file__).resolve().parents[2]/'bin'/'inventioneditor.exe'
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)/'Inventions'
        shutil.copytree(source, work)
        proc = subprocess.Popen([editor, work])
        try:
            exercise(proc, work, Path(sys.argv[2]) if len(sys.argv)>2 else None)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
        import re
        dictionary = (work/'InventionText.lng').read_bytes().decode('cp1252')
        local = {f'#i{k}#':v for k,v in re.findall(r'^\[(NXI_\w+)\]\r\n([^\r\n]+)',dictionary,re.M)}
        for path in source.glob('*.txt'):
            expected = path.read_bytes()
            actual = (work/path.name).read_bytes()
            if path.name == 'Planettech Biotechnologies.txt':
                expected = expected.replace(b'\t300\t300\t300\t', b'\t300\t300\t333\t', 1)
            if path.name == 'Planettech Robotics.txt':
                new, = [line for line in actual.splitlines(True) if line.startswith(b'Rob_experimental\t')]
                row = next(csv.reader([new.decode('ascii')], delimiter='\t'))
                assert local[row[4]] == local[row[2]] == local[row[1]] == 'Test invention'
                assert row[10] == 'POPULATION_GROWTH=15; RESEARCH_CAPACITY=0'
                assert local[row[3]] == local[row[6]] == 'Local test description'
                actual = actual.replace(new,b'')
            assert expected == actual, path.name
        print('Passed: search, editing, undo, redo, duplicate, new invention, picker, drag/drop, review and save.')
        registration(editor,work,Path(sys.argv[2]) if len(sys.argv)>2 else None)
