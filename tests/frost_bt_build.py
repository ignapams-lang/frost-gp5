"""Builds the C drivers of the pedal's own Bluetooth audio layers (tests/frost_audio_host.c) as
programs, with warnings as errors and, where the compiler has them, AddressSanitizer and
UndefinedBehaviorSanitizer, and runs their scenarios."""
import os
from pathlib import Path
import subprocess
import sys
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
    """Builds tests/<source> as build/<name>; returns (path, sanitized)."""
    out = ROOT/'build'/(name+'_'+Path(sys.argv[0]).stem+('.exe' if os.name == 'nt' else ''))     # each test file its own: they run side by side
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

def run(testcase, program, name, *args, env=None):
    e = dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1', **(env or {}))
    r = subprocess.run([str(program), name, *map(str, args)], capture_output=True, text=True, env=e, timeout=600)
    testcase.assertEqual(r.returncode, 0, r.stdout+r.stderr[-3000:])
    testcase.assertFalse(r.stderr, r.stderr[-3000:])
    testcase.assertTrue(r.stdout.startswith('ok'), r.stdout)
    return r.stdout

def every_compiler(testcase, scenarios, extra=('-O2',)):
    """Optimizers differ: build with each Clang/GCC found, warnings as errors, and run the scenarios."""
    import tempfile
    flags = [f for f in STRICT if f not in ('-O1', '-g')]+list(extra)
    for cc in candidates():
        with testcase.subTest(cc=cc), tempfile.TemporaryDirectory() as d:
            exe = Path(d)/'audio'
            try: r = subprocess.run([cc, *flags, '-I'+str(ROOT), str(ROOT/'tests/frost_audio_host.c'), '-o', str(exe)], capture_output=True, text=True)
            except OSError: continue
            testcase.assertEqual(r.returncode, 0, r.stderr[-3000:])
            for name in scenarios:
                out = subprocess.run([str(exe), name, '9'], capture_output=True, text=True, timeout=600)
                testcase.assertTrue(out.stdout.startswith('ok'), (cc, name, out.stdout))

def option_off_adds_no_code(testcase, sources):
    """Without FROST_BT_OWN or FROST_LMP_HOST the files compile to nothing."""
    import tempfile
    cc = candidates()[0]
    with tempfile.TemporaryDirectory() as d:
        for src in sources:
            obj = Path(d)/(src+'.o')
            subprocess.run([cc, '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror', '-Wpedantic', '-c',
                            str(ROOT/'firmware/controller'/src), '-o', str(obj)], check=True, capture_output=True)
            nm = subprocess.run(['nm', str(obj)], capture_output=True, text=True)
            if nm.returncode == 0: testcase.assertEqual(nm.stdout.strip(), '', src)
