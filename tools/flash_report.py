"""Free DSP flash and RAM from a firmware build log. Reads text only; never builds or flashes.

    python tools/build.py release 2>&1 | tee build.log
    python tools/flash_report.py build.log [--min-free 256]

OpenGP5's DSP builder prints "DSP <src>: N bytes @0x..., section 0x63 len 0xL" (the resident
image in a section of L bytes, 0x400 of them header) and "DSP RAM: variables V of 19968 bytes,
GP5_LARGE G of 124928 bytes". The report lists used and free bytes for each, writes a table to
GITHUB_STEP_SUMMARY when it is set, and exits 1 when resident flash has under --min-free bytes."""
import argparse
import os
from pathlib import Path
import re
import sys

HEADER = 0x400
IMAGE = re.compile(r'^DSP (\S+): (\d+) bytes @0x[0-9a-f]+, reset=0x[0-9a-f]+, section 0x63 len 0x([0-9a-f]+)', re.M | re.I)
RAM = re.compile(r'^DSP RAM: variables (\d+) of (\d+) bytes, GP5_LARGE (\d+) of (\d+) bytes', re.M)


def report(text):
    image, ram = IMAGE.findall(text), RAM.findall(text)
    if not image or not ram:
        raise ValueError('No DSP size lines in the log: is it the output of tools/build.py or build_gp5.sh?')
    _, used, section = image[-1]
    variables, variables_max, large, large_max = (int(x) for x in ram[-1])
    resident_max = int(section, 16) - HEADER
    return [('DSP resident flash', int(used), resident_max), ('DSP variables (RAM)', variables, variables_max),
            ('GP5_LARGE (code and data)', large, large_max)]


def table(rows):
    lines = ['| Region | Used | Size | Free |', '|---|---:|---:|---:|']
    lines += [f'| {name} | {used:,} | {size:,} | {size - used:,} |' for name, used, size in rows]
    return '\n'.join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('log', type=Path)
    parser.add_argument('--min-free', type=int, default=256, help='Fail under this many free resident bytes (default 256)')
    args = parser.parse_args(argv)
    rows = report(args.log.read_text(encoding='utf-8', errors='replace'))
    text = table(rows)
    print(text)
    summary = os.environ.get('GITHUB_STEP_SUMMARY')
    if summary:
        with open(summary, 'a', encoding='utf-8') as out:
            out.write('### Firmware size\n\n' + text + '\n')
    free = rows[0][2] - rows[0][1]
    if free < args.min_free:
        print(f'DSP resident flash has {free} bytes free, under {args.min_free}: move cold code to .lcode (FROST_LARGE_ONLY).', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
