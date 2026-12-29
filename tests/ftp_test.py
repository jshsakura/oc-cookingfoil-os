#!/usr/bin/env python3
"""Talks to the file server of a device as the programs people use do. ftp_test.py <address> [port]
Everything happens in a folder of its own, which is gone at the end."""
import ftplib, hashlib, io, os, socket, sys, threading, time

host, port = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2121
room = 'ftp-test-%d' % os.getpid()
bad = 0


def check(is_so, what):
    global bad
    bad += not is_so
    print('ok  ' if is_so else 'BAD ', what)


def come():
    f = ftplib.FTP()
    f.connect(host, port, 10)
    f.encoding = 'utf-8'
    f.login()
    return f


def fetch(f, name, rest=None):
    out = io.BytesIO()
    f.retrbinary('RETR ' + name, out.write, rest=rest)
    return out.getvalue()


f = come()
before = sorted(f.nlst())
check(not {'config', 'shell', 'cores'} & {n.lower() for n in before}, 'the settings and the key are not shown')
for way in ('CWD config', 'CWD /Config.', 'SIZE config/net.conf', 'CWD ../../config', 'CWD shell', 'RETR shell/key', 'RETR /SHELL./key'):
    try:
        f.sendcmd(way)
        check(False, way)
    except ftplib.error_perm:
        check(True, 'refused: ' + way)
f.mkd(room)
f.cwd(room)
check(f.pwd() == '/' + room, 'a folder is made and entered')
data = os.urandom(3_000_000)
t = time.time()
f.storbinary('STOR big.bin', io.BytesIO(data))
up = time.time() - t
check(f.size('big.bin') == len(data), 'its size is right')
t = time.time()
back = fetch(f, 'big.bin')
down = time.time() - t
check(hashlib.sha256(back).digest() == hashlib.sha256(data).digest(), '3 MB come back as they went (up %.0f KB/s, down %.0f KB/s)' % (3000 / up, 3000 / down))
f.storbinary('STOR 한글 이름.txt', io.BytesIO('안녕'.encode()))
check('한글 이름.txt' in f.nlst(), 'a Korean name with a space is listed')
check(fetch(f, '한글 이름.txt') == '안녕'.encode(), 'and read')
lines = []
f.retrlines('LIST -la', lines.append)
check(len(lines) == 2 and any('3000000' in l for l in lines), 'LIST -la')
check({n for n, _ in f.mlsd()} == {'big.bin', '한글 이름.txt'}, 'MLSD')
check(fetch(f, 'big.bin', rest=2_999_000) == data[-1000:], 'fetching goes on in the middle')
f.storbinary('STOR big.bin', io.BytesIO(data[1_000_000:]), rest=1_000_000)
check(f.size('big.bin') == len(data) and fetch(f, 'big.bin') == data, 'so does sending')

# FileZilla looks at folders with one connection and moves files with two more.
others, got = [come(), come()], []


def one(g, i):
    g.cwd('/' + room)
    g.storbinary('STOR side%d' % i, io.BytesIO(data[: 400_000 + i]))
    got.append(fetch(g, 'side%d' % i) == data[: 400_000 + i])


runs = [threading.Thread(target=one, args=(g, i)) for i, g in enumerate(others)]
[r.start() for r in runs]
t = time.time()
f.nlst()
check(time.time() - t < 5, 'the first is answered while two others move files (%.1f s)' % (time.time() - t))
[r.join(60) for r in runs]
check(got == [True, True], 'two files at once')
[g.quit() for g in others]

if '--no-port' not in sys.argv:  # ftp.exe of Windows is called back
    f.set_pasv(False)
    try:
        check(len(f.nlst()) == 4, 'PORT')
    except (OSError, ftplib.Error) as e:
        check(False, 'PORT: %s' % e)
    f.set_pasv(True)
f.sendcmd('EPSV')
f.rename('side0', 'moved')
check('moved' in f.nlst() and 'side0' not in f.nlst(), 'a new name')
try:
    f.rmd('/' + room)
    check(False, 'a full folder stays')
except ftplib.error_perm:
    check(True, 'a full folder stays')
# One that breaks off in the middle does not take the server with it.
s = socket.create_connection((host, port), 5)
s.sendall(b'USER x\r\nPASS x\r\nPASV\r\n')
time.sleep(.3)
s.close()
for n in f.nlst():
    f.delete(n)
f.cwd('/')
f.rmd(room)
check(sorted(f.nlst()) == before, 'nothing is left')
f.quit()
print('%d bad' % bad)
sys.exit(bad > 0)
