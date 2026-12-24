"""Secure Simple Pairing cryptography (firmware/controller/frost_ssp.c): SHA-256, HMAC, f1/g/f2/f3, P-192, E1 and E3.

The C driver is built as a program with warnings as errors and, where the compiler has
them, AddressSanitizer and UndefinedBehaviorSanitizer. Official vectors come from FIPS 180-4,
RFC 4231, FIPS 186 (the P-192 curve) and the Bluetooth Core Specification sample data; the
random cases are checked against Python's hashlib/hmac and a plain big-integer reference.
The tests feed every number most significant octet first, except E1/E3, whose octet arrays
follow Part G 10 (octet 0 first)."""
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

# Core Specification v5.4, Vol 2 Part G 7.1.1: private A, private B, public A (x, y), DHKey. Most significant octet first.
P192_SETS = [
    ('07915f86918ddc27005df1d6cf0c142b625ed2eff4a518ff', '1e636ca790b50f68f15d8dbe86244e309211d635de00e16d', '15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', 'b09d42b81bc5bd009f79e4b59dbbaa857fca856fb9f7ea25', 'fb3ba2012c7e62466e486e229290175b4afebc13fdccee46'),
    ('52ec1ca6e0ec973c29065c3ca10be80057243002f09bb43e', '57231203533e9efe18cc622fd0e34c6a29c6e0fa3ab3bc53', '45571f027e0d690795d61560804da5de789a48f94ab4b07e', '0220016e8a6bce74b45ffec1e664aaa0273b7cbd907a8e2b', 'a20a34b5497332aa7a76ab135cc0c168333be309d463c0c0'),
    ('00a0df08eaf51e6e7be519d67c6749ea3f4517cdd2e9e821', '2bf5e0d1699d50ca5025e8e2d9b13244b4d322a328be1821', '2ed35b430fa45f9d329186d754eeeb0495f0f653127f613d', '27e08db74e424395052ddae7e3d5a8fecb52a8039b735b73', '3b3986ba70790762f282a12a6d3bcae7a2ca01e25b87724e'),
    ('030a4af66e1a4d590a83e0284fca5cdf83292b84f4c71168', '12448b5c69ecd10c0471060f2bf86345c5e83c03d16bae2c', 'f24a6899218fa912e7e4a8ba9357cb8182958f9fa42c968c', '7c0b8a9ebe6ea92e968c3a65f9f1a9716fe826ad88c97032', '4a78f83fba757c35f94abea43e92effdd2bc700723c61939'),
    ('604df406c649cb460be16244589a40895c0db7367dc11a2f', '526c2327303cd505b9cf0c012471902bb9e842ce32b0addc', 'cbe3c629aceb41b73d475a79fbfe8c08cdc80ceec00ee7c9', 'f9f70f7ae42abda4f33af56f7f6aa383354e453fa1a2bd18', '64d4fe35567e6ea0ca31f947e1533a635436d4870ce88c45'),
    ('1a2c582a09852979eb2cee18fb0befb9a55a6d06f6a8fad3', '243778916920d68df535955bc1a3cccd5811133a8205ae41', 'eca2d8d30bbef3ba8b7d591fdb98064a6c7b870cdcebe67c', '2e4163a44f3ae26e70dae86f1bf786e1a5db5562a8ed9fee', '6433b36a7e9341940e78a63e31b3cf023282f7f1e3bf83bd'),
    ('0f494dd08b493edb07228058a9f30797ff147a5a2adef9b3', '2da4cd46d9e06e81b1542503f2da89372e927877becec1be', '9f56a8aa27346d66652a546abacc7d69c17fd66e0853989f', 'd7234c1464882250df7bbe67e0fa22aae475dc58af0c4210', 'c67beda9baf3c96a30616bf87a7d0ae704bc969e5cad354b'),
    ('7381d2bc6ddecb65126564cb1af6ca1985d19fb57f0fff16', '18e276beff75adc3d520badb3806822e1c820f1064447848', '61c7f3c6f9e09f41423dce889de1973d346f2505a5a3b19b', '919972ff4cd6aed8a4821e3adc358b41f7be07ede20137df', '6931496eef2fcfb03e0b1eef515dd4e1b0115b8b241b0b84'),
    ('41c7b484ddc37ef6b7952c379f87593789dac6e4f3d8d8e6', '33e4eaa77f78216e0e99a9b200f81d2ca20dc74ad62d9b78', '9f09c773adb8e7b66b5d986cd15b143341a66d824113c15f', 'd2000a91738217ab8070a76c5f96c03de317dfab774f4837', 'a518f3826bb5fa3d5bc37da4217296d5b6af51e5445c6625'),
    ('703cf5ee9c075f7726d0bb36d131c664f5534a6e6305d631', '757291c620a0e7e9dd13ce09ceb729c0ce1980e64d569b5f', 'fa2b96d382cf894aeeb0bd985f3891e655a6315cd5060d03', 'f7e8206d05c7255300cc56c88448158c497f2df596add7a2', '12a3343bb453bb5408da42d20c2d0fcc18ff078f56d9c68c'),
]
# Vol 2 Part G 7.2.1.1: U, V, X, Z, f1
F1_SETS = [
    ('15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', '00', '1bdc955a9d542ffc9f9e670cdf665010'),
    ('15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', '80', '611325ebcb6e5269b868113306095fa6'),
    ('15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', '81', 'b68df39fd8a406b06a6c517d3666cf91'),
    ('356b31938421fbbf2fb331c89fd588a69367e9a833f56812', '15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', 'd5cb8454d177733effffb2ec712baeab', '00', 'f4e1ec4b88f305e81477627b1643a927'),
    ('356b31938421fbbf2fb331c89fd588a69367e9a833f56812', '15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', 'd5cb8454d177733effffb2ec712baeab', '80', 'ac6aa7cfa96ae99dd3a74225adb068ae'),
    ('356b31938421fbbf2fb331c89fd588a69367e9a833f56812', '15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', 'd5cb8454d177733effffb2ec712baeab', '81', '5ad4721258aa1fa06082edad980d0cc5'),
    ('15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', '15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', 'd5cb8454d177733effffb2ec712baeab', '00', '49125fc1e8cdc615826c15e5d23ede41'),
    ('356b31938421fbbf2fb331c89fd588a69367e9a833f56812', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', '80', '159f204c520565175c2b9c523acad2eb'),
    ('356b31938421fbbf2fb331c89fd588a69367e9a833f56812', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', '81', '9a162ff9a8235e5b12539ba0ff9179da'),
]
# Vol 2 Part G 7.2.2.1: U, V, X, Y, g
G_SETS = [
    ('15207009984421a6586f9fc3fe7e4329d2809ea51125f8ed', '356b31938421fbbf2fb331c89fd588a69367e9a833f56812', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '52146a1e'),
]
# Vol 2 Part G 7.2.3.1: W, N1, N2, keyID, A1, A2, f2
F2_SETS = [
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '62746c6b', '56123737bfce', 'a713702dcfc1', 'c234c1198f3b520186ab92a2f874934e'),
]
# Vol 2 Part G 7.2.4.1: W, N1, N2, R, IOcap, A1, A2, f3
F3_SETS = [
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000000', '56123737bfce', 'a713702dcfc1', '5e6a346b8add7ee80e7ec0c2461b1509'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000001', '56123737bfce', 'a713702dcfc1', '7840e5445a13e3ce6e48a2decbe51482'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000002', '56123737bfce', 'a713702dcfc1', 'da9afb5c6c9dbe0af4722b532520c4b3'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000003', '56123737bfce', 'a713702dcfc1', '2c0f220c50075285852e01bcee4b5f90'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000100', '56123737bfce', 'a713702dcfc1', '0a096af0fa61dce0933987febe95fc7d'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000101', '56123737bfce', 'a713702dcfc1', '49b8d74007888e770e1a49d6810069b9'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000102', '56123737bfce', 'a713702dcfc1', '309cd0327dec2514894a0c88b101a436'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '000103', '56123737bfce', 'a713702dcfc1', '4512274ba875b156c2187e2061b90434'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000000', 'a713702dcfc1', '56123737bfce', '8d56dc59e70855f563b5e85e42d5964e'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000001', 'a713702dcfc1', '56123737bfce', 'c92fdacbf0ce931e9c4087a9dfb7bc0b'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000002', 'a713702dcfc1', '56123737bfce', '52ac910200dc34285bbbf2144883c498'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000003', 'a713702dcfc1', '56123737bfce', 'c419d677e0d426e6bb36de5fa54c5041'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000100', 'a713702dcfc1', '56123737bfce', 'fb0e1f9f7c623c1bf2675fcff1551137'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000101', 'a713702dcfc1', '56123737bfce', '16c7be68184f1170fbbb2bef5a9c515d'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000102', 'a713702dcfc1', '56123737bfce', '24849f33d3ac05fef9034c18d9adb310'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '000103', 'a713702dcfc1', '56123737bfce', 'e0f484bb0b071483285903e85094046b'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010000', '56123737bfce', 'a713702dcfc1', '4bf22677415ed90aceb21873c71c1884'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010001', '56123737bfce', 'a713702dcfc1', '0d4b97992eb570efb369cfe45e1681b5'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010002', '56123737bfce', 'a713702dcfc1', '0f0906bbfa75e95c471e97c4211b2741'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010003', '56123737bfce', 'a713702dcfc1', '88f1f60ce1ff4bf8aa08a170dd061d4e'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010100', '56123737bfce', 'a713702dcfc1', '940f88f25317c358d9bd2f146778e36b'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010101', '56123737bfce', 'a713702dcfc1', '591396355ac4dc72be05a15e718ec945'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010102', '56123737bfce', 'a713702dcfc1', 'a3dc055f656abb1d6e11d3f37340189a'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'd5cb8454d177733effffb2ec712baeab', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', '12a3343bb453bb5408da42d20c2d0fc8', '010103', '56123737bfce', 'a713702dcfc1', 'fd5412a22ba5dd893852608f8ab0c934'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010000', 'a713702dcfc1', '56123737bfce', '2a742039c5fd6c6faafce17b619ac56f'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010001', 'a713702dcfc1', '56123737bfce', 'a60d89efb52db7905179a6c63b8f212a'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010002', 'a713702dcfc1', '56123737bfce', 'cb02f803d755fd936f0a832f4ee9fd4a'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010003', 'a713702dcfc1', '56123737bfce', '00786c04a24561485aaf22808871b874'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010100', 'a713702dcfc1', '56123737bfce', '2a58ef2d99281d472a88027423f8215f'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010101', 'a713702dcfc1', '56123737bfce', 'ff7ab3752a144232f2cbbcbf979f5517'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010102', 'a713702dcfc1', '56123737bfce', '9d7fccef23625b1cc684fbf3f8b0e182'),
    ('fb3ba2012c7e62466e486e229290175b4afebc13fdccee46', 'a6e8e7cc25a75f6e216583f7ff3dc4cf', 'd5cb8454d177733effffb2ec712baeab', '12a3343bb453bb5408da42d20c2d0fc8', '010103', 'a713702dcfc1', '56123737bfce', '864f87e26dece4dfdde30ade1e463d4f'),
]
# Vol 2 Part G 10.1: key, rand, address, SRES, ACO. Octet 0 first (least significant first), as Part G 10 writes them.
E1_SETS = [
    ('00000000000000000000000000000000', '00000000000000000000000000000000', '000000000000', '056c0fe6', '48afcdd4bd40fef76693b113'),
    ('159dd9f43fc3d328efba0cd8a861fa57', 'bc3f30689647c8d7c5a03ca80a91eceb', '7ca89b233c2d', '8d5205c5', '3ed75df4abd9af638d144e94'),
    ('45298d06e46bac21421ddfbed94c032b', '0891caee063f5da1809577ff94ccdcfb', 'c62f19f6ce98', '00507e5f', '2a5f19fbf60907e69f39ca9f'),
    ('35949a914225fabad91995d226de1d92', '0ecd61782b4128480c05dc45542b1b8c', 'f428f0e624b3', '80e5629c', 'a6fe4dcde3924611d3cc6ba1'),
]
# Vol 2 Part G 10.5: key, rand, COF (= ACO), Kc. Octet 0 first.
E3_SETS = [
    ('00000000000000000000000000000000', '00000000000000000000000000000000', '48afcdd4bd40fef76693b113', 'cc802aecc7312285912e90af6a1e1154'),
    ('34e86915d20c485090a6977931f96df5', '950e604e655ea3800fe3eb4a28918087', '68f4f472b5586ac5850f5f74', 'c1beafea6e747e304cf0bd7734b0a9e2'),
    ('35cf77b333c294671d426fa79993a133', '6a8ebcf5e6e471505be68d5eb8a3200c', '658d791a9554b77c0b2f7b9f', 'a3032b4df1cceba8adc1a04427224299'),
    ('b9f90c53206792b1826838b435b87d4d', '5ecd6d75db322c75b6afbd799cb18668', '63f701c7013238bbf88714ee', 'ea520cfc546b00eb7c3a6cea3ecb39ed'),
]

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

    def test_p192_specification_sample_data(self):
        lines = []
        for a, b, ax, ay, dh in P192_SETS:
            bx, by = point_mul(int(b, 16), G)
            lines += ['ecc %s %s %s 00000024' % (a, h24(G[0]), h24(G[1])), 'ecc %s %s %s 00000024' % (a, h24(bx), h24(by)),
                      'oncurve %s %s' % (ax, ay)]
        out = self.ask(*lines)
        for i, (a, b, ax, ay, dh) in enumerate(P192_SETS):
            self.assertEqual(out[3*i].split()[:2], [ax, ay], i)
            self.assertEqual(out[3*i+1].split()[0], dh, i)
            self.assertEqual(out[3*i+2], '1', i)

    def test_f1_g_f2_f3_specification_sample_data(self):
        lines = ['f1 '+' '.join(v[:4]) for v in F1_SETS]+['g '+' '.join(v[:4]) for v in G_SETS]
        lines += ['f2 '+' '.join(v[:6]) for v in F2_SETS]+['f3 '+' '.join(v[:7]) for v in F3_SETS]
        want = [v[-1] for v in F1_SETS+G_SETS+F2_SETS+F3_SETS]
        self.assertEqual(self.ask(*lines), want)

    def test_e1_e3_specification_sample_data(self):
        lines = ['e1 %s %s %s' % v[:3] for v in E1_SETS]+['e3 %s %s %s' % v[:3] for v in E3_SETS]
        want = ['%s %s' % v[3:] for v in E1_SETS]+[v[3] for v in E3_SETS]
        self.assertEqual(self.ask(*lines), want)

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
