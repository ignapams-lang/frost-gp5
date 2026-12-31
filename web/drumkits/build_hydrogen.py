#!/usr/bin/env python3
"""Builds the kits Real GM rock (gmrock) and 808 style (ochocho) from two Hydrogen drum kits: GMRockKit and TR808EmulationKit.

The sounds, before and after, are GPL-3.0 or later (GPL-3.txt); authors and source commit are in README.md. This program is MIT, from
the OpenNexus project. It needs NumPy, ffmpeg (or sox) and, to fetch the sources, curl:

    python3 -I build_hydrogen.py SOURCES --bajar [--solo gmrock,ochocho] [--salida DIR]

--bajar fetches drumkit.xml and the sounds used, from the fixed commit, and stops unless drumkit.xml says GPL version 3 or later.
"""
import argparse, os, re, shutil, subprocess, sys
import xml.etree.ElementTree as ET
import numpy as np

AQUI = os.path.dirname(os.path.abspath(__file__))
SR = 48000
PIEZAS = ["bombo", "redoblante", "hihat", "abierto", "palmas", "crash", "tom_bajo", "tom_alto", "aro"]
HP = lambda f: ("hp", f, 0, 0.7)
LARGO = {"bombo": 0.8, "redoblante": 0.75, "hihat": 0.32, "abierto": 1.5, "palmas": 0.5, "crash": 3.0, "tom_bajo": 1.4, "tom_alto": 1.2, "aro": 0.35}
BAL = {"bombo": 0, "redoblante": 0, "hihat": -11, "abierto": -8.5, "palmas": -4, "crash": -4, "tom_bajo": -1, "tom_alto": -0.5, "aro": -4}
def leer(p):
    if shutil.which("sox"):
        c = int(subprocess.run(["soxi", "-c", p], capture_output=True, text=True, check=True).stdout)
        x = subprocess.run(["sox", "-V0", p, "-t", "f32", "-r", str(SR), "-", "rate", "-v"], capture_output=True, check=True).stdout
    else:                                                               # sin sox, ffmpeg da lo mismo
        c = int(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "stream=channels", "-of", "csv=p=0", p], capture_output=True, text=True, check=True).stdout)
        x = subprocess.run(["ffmpeg", "-v", "error", "-i", p, "-af", f"aresample={SR}:filter_size=128:phase_shift=16", "-f", "f32le", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(x, "f4").reshape(-1, c).astype("f8")
def biquad(t, f, db, q):
    a, w = 10 ** (db / 40), 2 * np.pi * f / SR
    al, c = np.sin(w) / (2 * q), np.cos(w)
    if t == "hp": return [(1 + c) / 2, -(1 + c), (1 + c) / 2], [1 + al, -2 * c, 1 - al]
    if t == "pk": return [1 + al * a, -2 * c, 1 - al * a], [1 + al / a, -2 * c, 1 - al / a]
    r = 2 * np.sqrt(a) * al                                             # hs: agudos en estante
    return ([a * ((a + 1) + (a - 1) * c + r), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - r)],
            [(a + 1) - (a - 1) * c + r, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - r])
def filtrar(x, filtros):
    n = 1 << int(np.ceil(np.log2(len(x) + SR // 2)))
    z = np.exp(-2j * np.pi * np.arange(n // 2 + 1) / n)
    h = np.ones(n // 2 + 1, complex)
    for b, a in filtros: h *= (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return np.fft.irfft(np.fft.rfft(x, n, axis=0) * h[:, None], n, axis=0)[:len(x)]
K = [([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585]), ([1, -2, 1], [1, -1.99004745483398, 0.99007225036621])]
def fuerte(x, s=0.12):
    y = filtrar(x, K)[:int(s * SR)]
    return 10 * np.log10((y ** 2).sum(1).mean() + 1e-12)
def ataque(x):
    a = np.abs(x).max(1)
    return int(np.argmax(a > a.max() * 0.08))
def cortar(y, largo):
    a = np.abs(y).max(1)
    fin = np.nonzero(a > a.max() * 10 ** (-58 / 20))[0][-1] + 1
    n = min(len(y), fin, int(largo * SR))
    y = y[:n].copy()
    k = min(n // 3, int(0.25 * SR))                                      # cola: se apaga suave
    y[n - k:] *= (np.cos(np.linspace(0, np.pi, k)) * 0.5 + 0.5)[:, None]
    y[:12] *= np.linspace(0, 1, 12)[:, None]
    return y

REPO = "https://raw.githubusercontent.com/hydrogen-music/hydrogen"
COMMIT = "37f04a83c27ea17f66bb5fbede012acb3dc74ba1"                     # main del 2026-12-31 (no hay rama master)
CAPAS5 = ["Softest", "Soft", "Med", "Hard", "Hardest"]

# por pieza: (instrumento en el drumkit.xml, ecualización). Una sola capa: se arman las de ESCALONES
KITS = {
    "gmrock": ("GMRockKit", {
        "bombo": ("Kick", [HP(30)]),
        "redoblante": ("Snare", [HP(60)]),
        "hihat": ("Hat Closed", [HP(250)]),
        "abierto": ("Hat Open", [HP(250)]),
        "palmas": ("Hand Clap", [HP(200)]),
        "crash": ("Crash", [HP(150)]),
        "tom_bajo": ("Floor Tom", [HP(40)]),
        "tom_alto": ("Tom 1", [HP(60)]),
        "aro": ("Stick", [HP(120)]),
    }),
    "ochocho": ("TR808EmulationKit", {
        "bombo": ("Kick Long", [HP(25)]),
        "redoblante": ("Snare 1", [HP(80)]),
        "hihat": ("Closed Hat", [HP(300)]),
        "abierto": ("Open Hat", [HP(300)]),
        "palmas": ("Clap", [HP(200)]),
        "crash": ("Cymbal", [HP(250)]),
        "tom_bajo": ("Tom Low", [HP(40)]),
        "tom_alto": ("Tom Hi", [HP(60)]),
        "aro": ("Clave", [HP(300)]),             # no trae rimshot: la clave hace de aro
    }),
}
LARGO_KIT = {"ochocho": {"bombo": 1.2}}                                 # la cola larga del bombo es lo que lo hace 808
# una sola grabación: capas más bajas y un poco más opacas (escalarla sola no sirve: el .kit la deja pareja con la ganancia)
ESCALONES = [(0, 0), (-6, -1.5), (-12, -3), (-18, -4.5)]                # (dB, dB de agudos sobre 3 kHz)
# mono: el hi-hat a la derecha, el crash a la izquierda, los toms abiertos, como en armar_kits.py
PANEO = {"hihat": 0.35, "abierto": 0.35, "crash": -0.35, "tom_bajo": 0.35, "tom_alto": -0.25}

def hijo(e, n):
    for c in e:
        if c.tag.split("}")[-1] == n: return c
def nodos(e, n): return [c for c in e.iter() if c.tag.split("}")[-1] == n]

def leer_xml(d):
    """{instrumento: [archivos de la capa más suave a la más fuerte]}, autor; para si la licencia no es GPL 3 o posterior."""
    texto = open(f"{d}/drumkit.xml", encoding="utf-8").read()
    if not (re.search(r"version 3 of the License", texto) and re.search(r"any later version", texto)) or "<license>GPL</license>" not in texto:
        sys.exit(f"{d}/drumkit.xml no dice GPL versión 3 o posterior: no se usa")
    raiz = ET.fromstring(texto)
    inst = {}
    for i in nodos(raiz, "instrument"):
        capas = sorted(nodos(i, "layer"), key=lambda l: float(hijo(l, "min").text))
        inst[hijo(i, "name").text] = [hijo(l, "filename").text for l in capas]
    return inst, re.sub(r"\s*\[.*?\]", "", hijo(raiz, "author").text)

def bajar(base):
    for kit, (carpeta, rec) in KITS.items():
        d = f"{base}/{carpeta}"
        os.makedirs(d, exist_ok=True)
        url = lambda f: f"{REPO}/{COMMIT}/data/drumkits/{carpeta}/{f}"
        subprocess.run(["curl", "-sSfL", "--retry", "3", "-o", f"{d}/drumkit.xml", url("drumkit.xml")], check=True)
        inst, _ = leer_xml(d)
        for nombre, _ in rec.values():
            for f in inst[nombre]:
                if not os.path.exists(f"{d}/{f}"): subprocess.run(["curl", "-sSfL", "--retry", "3", "-o", f"{d}/{f}", url(f)], check=True)
        print("bajado", carpeta, flush=True)

def golpes(d, archivos, nombre, eq):
    """[(nivel, sonoridad, audio estéreo)], del más fuerte al más suave."""
    out = []
    for f in archivos:
        x = leer(f"{d}/{f}")
        x = x[max(0, ataque(x) - 24):]                                  # medio milisegundo antes del ataque
        if x.shape[1] == 1:
            p = PANEO.get(nombre, 0)
            x = x * [min(1, 1 - p), min(1, 1 + p)]
        out.append(filtrar(x[:, :2], [biquad(*e) for e in eq]))
    if len(out) == 1:
        out = [filtrar(out[0], [biquad("hs", 3000, ag, 0.7)]) * 10 ** (db / 20) if db else out[0] for db, ag in ESCALONES]
        niveles = [db for db, _ in ESCALONES]
    else:
        v = [fuerte(y) for y in out]
        niveles = [x - max(v) for x in v]
    lista = [(min(0.0, n), fuerte(y), y) for n, y in zip(niveles, out)]
    return sorted(lista, key=lambda t: -t[0])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("fuentes"); ap.add_argument("--bajar", action="store_true"); ap.add_argument("--solo", default=""); ap.add_argument("--salida", default=AQUI)
    a = ap.parse_args()
    if a.bajar: bajar(a.fuentes)
    for kit, (carpeta, rec) in KITS.items():
        if a.solo and kit not in a.solo.split(","): continue
        d = f"{a.fuentes}/{carpeta}"
        inst, autor = leer_xml(d)
        todo, lineas, at = [], [], 0
        for i, nombre in enumerate(PIEZAS):
            fuente, eq = rec[nombre]
            lista = golpes(d, inst[fuente], nombre, eq)
            e = sum((y[:SR // 5] ** 2).sum(0) for _, _, y in lista)
            lado = PANEO.get(nombre, 0)
            if lado and 10 * np.log10(e[1] / e[0]) * lado < -0.5:     # estéreo del lado equivocado: se da vuelta
                lista = [(n, v, y[:, ::-1]) for n, v, y in lista]
            largos = []
            for nivel, v, y in lista:
                y = cortar(y, LARGO_KIT.get(kit, {}).get(nombre, LARGO[nombre]))
                norma = 0.92 / np.abs(y).max()
                gan = 10 ** ((BAL[nombre] - 12 - v) / 20) / norma      # igual que armar_kits.py: el más fuerte suena a BAL dB
                todo.append(np.round(y * norma * 32767).astype("<i2"))
                lineas.append(f"{i}\t{nivel:.1f}\t{gan:.5f}\t{at}\t{len(y)}")
                at += len(y); largos.append(len(y) / SR)
            print(f"{kit:8s} {nombre:11s} {len(lista):2d} golpes ({fuente}), {lista[-1][0]:6.1f} a {lista[0][0]:4.1f} dB, {np.mean(largos):.2f} s", flush=True)
        datos = np.concatenate(todo)
        salida = f"{a.salida}/{kit}.flac"
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "s16le", "-ar", str(SR), "-ac", "2", "-i", "-", "-compression_level", "12",
                        "-fflags", "+bitexact", "-flags:a", "+bitexact", salida], input=datos.tobytes(), check=True)
        with open(f"{a.salida}/{kit}.kit", "w") as f:
            f.write(f"# pieza, nivel dB, ganancia, comienzo y largo en muestras; hecho por armar_hydrogen.py desde {carpeta} de Hydrogen ({autor}), GPL-3.0 o posterior\n"
                    + "\n".join(lineas) + "\n")
        print(f"{kit}: {len(datos) / SR:.0f} s, {datos.nbytes / 2**20:.1f} MiB en memoria, {os.path.getsize(salida) / 2**20:.1f} MiB en disco", flush=True)

if __name__ == "__main__":
    main()
