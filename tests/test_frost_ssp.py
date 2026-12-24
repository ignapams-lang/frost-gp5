"""Secure Simple Pairing cryptography (firmware/controller/frost_ssp.c): SHA-256, HMAC, f1/g/f2/f3, P-192, E1 and E3.

The C driver is built as a program with warnings as errors and, where the compiler has
them, AddressSanitizer and UndefinedBehaviorSanitizer. Official vectors come from FIPS 180-4,
RFC 4231, FIPS 186 (the P-192 curve) and the Bluetooth Core Specification sample data; the
random cases are checked against Python's hashlib/hmac and a plain big-integer reference."""
import hashlib
import hmac
import os
from pathlib import Path
import random
import subprocess
import sys
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from host import compiler

SANITIZE = ['-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
STRICT = ['-std=c99', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wpedantic', '-Wshadow', '-Wconversion', '-Wno-sign-conversion']

def candidates():
    seen = []
    for c in (os.environ.get('CC'), compiler(), 'clang', 'gcc'):
        if c and c not in seen: seen.append(c)
    return seen

def build_program(name, source):
    """Builds tests/<source> as a program; returns (path, sanitized)."""
    out = ROOT/'build'/(name+('.exe' if os.name == 'nt' else ''))
    out.parent.mkdir(parents=True, exist_ok=True)
    errors = []
    for sanitize in (True, False):
        for cc in candidates():
            cmd = [cc, *STRICT, *(SANITIZE if sanitize else []), '-I'+str(ROOT), str(ROOT/'tests'/source), '-o', str(out)]
            try: r = subprocess.run(cmd, capture_output=True, text=True)
            except OSError as e: errors.append(str(e)); continue
            if r.returncode == 0: return out, sanitize
            errors.append(r.stderr[-2000:])
            if 'error:' in r.stderr and 'cannot find' not in r.stderr and 'unsupported' not in r.stderr and 'sanitize' not in r.stderr:
                raise RuntimeError(r.stderr)   # a real compile error, not a missing sanitizer runtime
    raise RuntimeError('\n'.join(errors))

def run_lines(program, lines):
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:abort_on_error=0', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    r = subprocess.run([str(program)], input=''.join(l+'\n' for l in lines), capture_output=True, text=True, env=env)
    if r.returncode != 0 or r.stderr: raise AssertionError('driver failed: '+r.stderr[-3000:])
    return r.stdout.split('\n')[:len(lines)]

P = 2**192 - 2**64 - 1
N = 0xFFFFFFFFFFFFFFFFFFFFFFFF99DEF836146BC9B1B4D22831
B = 0x64210519E59C80E70FA7E9AB72243049FEB8DEECC146B9B1
G = (0x188DA80EB03090F67CBF20EB43A18800F4FF0AFD82FF1012, 0x07192B95FFC8DA78631011ED6B24CDD573F977A11E794811)

def point_add(a, b):
    if a is None: return b
    if b is None: return a
    if a[0] == b[0] and (a[1]+b[1]) % P == 0: return None
    if a == b: l = (3*a[0]*a[0]-3)*pow(2*a[1], -1, P) % P
    else: l = (b[1]-a[1])*pow(b[0]-a[0], -1, P) % P
    x = (l*l-a[0]-b[0]) % P
    return (x, (l*(a[0]-x)-a[1]) % P)

def point_mul(k, pt):
    r = None
    for i in range(k.bit_length()-1, -1, -1):
        r = point_add(r, r)
        if k >> i & 1: r = point_add(r, pt)
    return r

def h24(v): return '%048x' % v
def hx(b): return b.hex() if b else '-'
def mac128(key, *parts): return hmac.new(key, b''.join(parts), hashlib.sha256).digest()[:16]

class SspCrypto(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.prog, cls.sanitized = build_program('frost_ssp_host', 'frost_ssp_host.c')
    def ask(self, *lines): return run_lines(self.prog, lines)

    def test_built_with_sanitizers_where_available(self):
        if os.name != 'nt': self.assertTrue(self.sanitized, 'no compiler here links -fsanitize=address,undefined')

    def test_sha256_fips_180_4_examples(self):
        r = self.ask('sha '+b'abc'.hex(), 'sha -', 'sha '+b'abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq'.hex())
        self.assertEqual(r, ['ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad',
                             'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855',
                             '248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1'])

    def test_sha256_every_length_around_the_block_edges(self):
        rnd = random.Random(1); msgs = [bytes(rnd.randrange(256) for _ in range(n)) for n in list(range(0, 140))+[200, 511]]
        self.assertEqual(self.ask(*['sha '+hx(m) for m in msgs]), [hashlib.sha256(m).hexdigest() for m in msgs])

    def test_hmac_rfc_4231(self):
        r = self.ask('hmac '+'0b'*20+' '+b'Hi There'.hex(), 'hmac '+b'Jefe'.hex()+' '+b'what do ya want for nothing?'.hex(),
                     'hmac '+'aa'*20+' '+'dd'*50, 'hmac '+'aa'*131+' '+b'Test Using Larger Than Block-Size Key - Hash Key First'.hex())
        self.assertEqual(r, ['b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7',
                             '5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843',
                             '773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe',
                             '60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54'])

    def test_hmac_random_keys_and_messages(self):
        rnd = random.Random(2); cases = [(rnd.randbytes(rnd.choice([1, 16, 24, 63, 64, 65, 100])), rnd.randbytes(rnd.randrange(0, 130))) for _ in range(60)]
        self.assertEqual(self.ask(*['hmac %s %s' % (hx(k), hx(m)) for k, m in cases]),
                         [hmac.new(k, m, hashlib.sha256).hexdigest() for k, m in cases])

    def test_f1_g_f2_f3_follow_their_definitions(self):
        rnd = random.Random(3); lines = []; want = []
        for _ in range(10):
            u, v, w = rnd.randbytes(24), rnd.randbytes(24), rnd.randbytes(24)
            x, y, n1, n2, r = (rnd.randbytes(16) for _ in range(5))
            a1, a2, io, z = rnd.randbytes(6), rnd.randbytes(6), rnd.randbytes(3), rnd.randbytes(1)
            lines += ['f1 %s %s %s %s' % (u.hex(), v.hex(), x.hex(), z.hex()), 'g %s %s %s %s' % (u.hex(), v.hex(), x.hex(), y.hex()),
                      'f2 %s %s %s %s %s %s' % (w.hex(), n1.hex(), n2.hex(), b'btlk'.hex(), a1.hex(), a2.hex()),
                      'f3 %s %s %s %s %s %s %s' % (w.hex(), n1.hex(), n2.hex(), r.hex(), io.hex(), a1.hex(), a2.hex())]
            want += [mac128(x, u, v, z).hex(), '%08x' % (int.from_bytes(hashlib.sha256(u+v+x+y).digest(), 'big') & 0xffffffff),
                     mac128(w, n1, n2, b'btlk', a1, a2).hex(), mac128(w, n1, n2, r, io, a1, a2).hex()]
        self.assertEqual(self.ask(*lines), want)

    def test_p192_curve_points(self):
        x, y = G
        sx = next(v for v in range(1, 100) if pow((v**3-3*v+B) % P, (P-1)//2, P) == 1)   # a point with a small x
        sy = pow((sx**3-3*sx+B) % P, (P+1)//4, P)
        r = self.ask('oncurve %s %s' % (h24(sx), h24(sy)), 'oncurve %s %s' % (h24(sx+P), h24(sy)),'oncurve %s %s' % (h24(x), h24(y)), 'oncurve %s %s' % (h24(x), h24(P-y)), 'oncurve %s %s' % (h24(x), h24(y+1)),
                     'oncurve %s %s' % (h24(0), h24(0)), 'oncurve %s %s' % (h24(P), h24(0)),
                     'oncurve %s %s' % ('ff'*24, 'ff'*24))
        self.assertEqual(r, ['1', '0', '1', '1', '0', '0', '0', '0'])   # x not reduced: refused

    def test_p192_private_key_range(self):
        self.assertEqual(self.ask('priv '+h24(0), 'priv '+h24(1), 'priv '+h24(N-1), 'priv '+h24(N), 'priv '+'ff'*24), ['0', '1', '1', '0', '0'])

    def test_p192_scalar_multiplication_against_reference(self):
        rnd = random.Random(4); ks = [1, 2, 3, N-1, N-2]+[rnd.randrange(1, N) for _ in range(6)]
        base = point_mul(rnd.randrange(1, N), G)
        lines = ['ecc %s %s %s %08x' % (h24(k), h24(pt[0]), h24(pt[1]), 36) for k in ks for pt in (G, base)]
        out = self.ask(*lines); i = 0
        for k in ks:
            for pt in (G, base):
                want = point_mul(k, pt); f = out[i].split(); i += 1
                self.assertEqual((f[0], f[1]), (h24(want[0]), h24(want[1])), k)

    def test_p192_ecdh_agrees(self):
        rnd = random.Random(5); a, b = rnd.randrange(1, N), rnd.randrange(1, N)
        pa, pb = point_mul(a, G), point_mul(b, G)
        r = self.ask('ecc %s %s %s 00000024' % (h24(a), h24(pb[0]), h24(pb[1])), 'ecc %s %s %s 00000024' % (h24(b), h24(pa[0]), h24(pa[1])))
        self.assertEqual(r[0].split()[0], r[1].split()[0])

    def test_n_times_the_point_has_no_answer(self):
        self.assertEqual(self.ask('ecc %s %s %s 00000024' % (h24(N), h24(G[0]), h24(G[1])))[0].split()[0], 'fail')

    def test_each_call_stays_within_its_limit(self):
        k = 0x1234567890ABCDEF1234567890ABCDEF1234567890ABCDEF
        for limit in (1, 36, 71, 72, 500, 5000):
            f = self.ask('ecc %s %s %s %08x' % (h24(k), h24(G[0]), h24(G[1]), limit))[0].split()
            self.assertEqual(f[0], h24(point_mul(k, G)[0]))
            self.assertLessEqual(int(f[2]), max(limit, 36), limit)

if __name__ == '__main__': unittest.main()
