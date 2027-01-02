#!/usr/bin/env python3
"""core/hello.c against a real TLS library: a greeting cut in two must still end in a whole handshake, and no piece of it
may hold the name. Then every shorter and every damaged greeting, under the address sanitizer's eyes.
hello_test.py LIBRARY CERT KEY  (or no CERT: one is made with openssl)"""
import ctypes, os, random, ssl, subprocess, sys, tempfile

lib = ctypes.CDLL(sys.argv[1]); lib.hello_cut.restype = ctypes.c_size_t
lib.hello_cut.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p]
def cut(b):
    out = ctypes.create_string_buffer(b'\xaa' * (len(b) + 5), len(b) + 5)
    n = lib.hello_cut(b, len(b), out)
    return n, out.raw

d = tempfile.mkdtemp()
subprocess.run(['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes', '-days', '2', '-subj', '/CN=t',
                '-keyout', d + '/k', '-out', d + '/c'], check=True, capture_output=True)
bad = 0
def check(what, good):
    global bad
    print('ok  ' if good else 'FAIL', what); bad += not good

hello = None
for version in (ssl.TLSVersion.TLSv1_2, ssl.TLSVersion.TLSv1_3):
    for name in ('ab', 'example.org', 'a' * 60 + '.' + 'b' * 60 + '.example.org'):
        c = ssl.create_default_context(); c.check_hostname = False; c.verify_mode = ssl.CERT_NONE
        c.minimum_version = c.maximum_version = version
        s = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); s.load_cert_chain(d + '/c', d + '/k')
        heard = []; s.sni_callback = lambda o, n, x: heard.append(n)
        ci, co, si, so = (ssl.MemoryBIO() for _ in range(4))
        client = c.wrap_bio(ci, co, server_hostname=name); server = s.wrap_bio(si, so, server_side=True)
        first = True; done = [False, False]
        for _ in range(8):
            for i, side in enumerate((client, server)):
                if not done[i]:
                    try: side.do_handshake(); done[i] = True
                    except ssl.SSLWantReadError: pass
                if i == 0:
                    b = co.read()
                    if first:
                        first = False; hello = b; n, out = cut(b)
                        whole = n and name.encode() not in out[:n] and name.encode() not in out[n:]
                    si.write(out if b is hello else b)
                else: ci.write(so.read())
        check('%s, a name of %d' % (version.name, len(name)), whole and all(done) and heard == [name] and client.version() == server.version())

nameless = ssl.create_default_context(); nameless.check_hostname = False
i, o = ssl.MemoryBIO(), ssl.MemoryBIO(); q = nameless.wrap_bio(i, o)
try: q.do_handshake()
except ssl.SSLWantReadError: pass
b = o.read(); n, out = cut(b); check('one that names nobody stays as it is', n == 0 and out == b'\xaa' * len(out))
n, _ = cut(b'\x17' + hello[1:]); check('another kind of record stays as it is', n == 0)
check('none that is cut short is taken', not any(cut(hello[:k])[0] for k in range(len(hello))))
random.seed(5); fine = True
for _ in range(60000):
    m = bytearray(hello)
    for _ in range(random.randint(1, 4)): m[random.randrange(5, len(m))] = random.choice((0, 1, 255, random.randrange(256)))
    n, out = cut(bytes(m))
    if n: fine = fine and out[5:n] + out[n + 5:] == bytes(m)[5:]
check('60000 damaged ones: nothing read or written outside, nothing lost', fine)
sys.exit(bad != 0)
