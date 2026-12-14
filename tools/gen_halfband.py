#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
gen_halfband.py — filtre demi-bande de la division par 2 de la fréquence de
l'ADC (88,2 kHz -> 44,1 kHz ; 96 kHz -> 48 kHz en option). Voir src/decim2.c.

Conception : méthode de Vaidyanathan et Nguyen (1987). L'algorithme de Remez
calcule un filtre G de longueur paire 2K sur la seule bande [0, 2 fp] ; le
filtre demi-bande vaut alors H(z) = (z^-(2K-1) + G(z^2)) / 2. Toutes ses
prises paires sont nulles, sauf la prise centrale qui vaut 1/2, et l'erreur
est la même dans la bande passante et dans la bande coupée.

On prend le plus petit K qui atteint l'atténuation visée APRÈS mise en
nombres entiers des coefficients (Q31), puis on écrit src/halfband_coefs.h.

Usage, depuis la racine du dépôt (numpy et scipy nécessaires) :
    python3 tools/gen_halfband.py
"""
import pathlib
import sys

import numpy as np
from scipy import signal

FS = 88200.0          # fréquence d'entrée la plus contraignante
F_PASS = 20000.0      # bande passante : 0 .. 20 kHz
F_STOP = FS / 2 - F_PASS   # 24,1 kHz : symétrique de F_PASS autour de FS/4
TARGET_DB = 110.0     # atténuation minimale au-delà de F_STOP
K_RANGE = range(16, 80)

OUT = pathlib.Path(__file__).resolve().parent.parent / "src" / "halfband_coefs.h"


def design(k):
    """Filtre demi-bande de 4k-1 prises (flottants)."""
    fp = F_PASS / FS
    g = signal.remez(2 * k, [0.0, 2.0 * fp], [1.0], fs=1.0, maxiter=500)
    g = (g + g[::-1]) / 2.0                     # symétrie exacte
    h = np.zeros(4 * k - 1)
    h[0::2] = 0.5 * g
    h[2 * k - 1] = 0.5
    return h


def quantize(h):
    return np.round(h * 2.0**31).astype(np.int64)


def response_db(q, freqs, fs):
    _, resp = signal.freqz(q / 2.0**31, worN=freqs, fs=fs)
    return 20.0 * np.log10(np.maximum(np.abs(resp), 1e-30))


def evaluate(q, fs=FS):
    """(ondulation min, max en bande passante, pire atténuation en bande coupée), en dB."""
    f_pass = F_PASS / FS * fs
    f_stop = fs / 2 - f_pass
    rp = response_db(q, np.linspace(0.0, f_pass, 8001), fs)
    rs = response_db(q, np.linspace(f_stop, fs / 2, 8001), fs)
    return rp.min(), rp.max(), rs.max()


def fr(x, nd):
    """Nombre au format français (virgule décimale)."""
    return f"{x:.{nd}f}".replace(".", ",")


def main():
    for k in K_RANGE:
        q = quantize(design(k))
        pmin, pmax, smax = evaluate(q)
        if smax <= -TARGET_DB:
            break
    else:
        sys.exit("aucun K ne convient")

    n = len(q)
    c = (n - 1) // 2
    assert q[c] == 2**30
    assert all(q[c + d] == 0 for d in range(2, c + 1, 2)), "prises paires non nulles"
    assert all(q[c - d] == q[c + d] for d in range(1, c + 1)), "filtre non symétrique"
    assert all(abs(v) < 2**31 for v in q)
    coefs = [int(q[c - (2 * j + 1)]) for j in range(k)]

    p96 = evaluate(q, 96000.0)
    print(f"K = {k}, {n} prises, {k} multiplications par voie et par échantillon de sortie")
    print(f"88,2 kHz : bande passante 0..{F_PASS / 1000:.1f} kHz {pmin:+.6f} / {pmax:+.6f} dB, "
          f"coupure dès {F_STOP / 1000:.1f} kHz : {smax:.1f} dB")
    print(f"96 kHz   : bande passante 0..{F_PASS / FS * 96:.2f} kHz {p96[0]:+.6f} / {p96[1]:+.6f} dB, "
          f"coupure dès {(48000 - F_PASS / FS * 96000) / 1000:.2f} kHz : {p96[2]:.1f} dB")

    ripple = max(abs(pmin), abs(pmax))
    lines = [
        "/* SPDX-License-Identifier: GPL-3.0-or-later */",
        "/*",
        " * halfband_coefs.h — coefficients du filtre demi-bande de decim2.c",
        " *",
        " * Généré par tools/gen_halfband.py : ne pas modifier à la main.",
        " *",
        f" * Filtre à phase linéaire de {n} prises, conçu pour une entrée à 88,2 kHz :",
        f" *   bande passante 0 à 20 kHz, ondulation inférieure à ±{fr(ripple, 6)} dB ;",
        f" *   au-delà de 24,1 kHz, atténuation d'au moins {-smax:.0f} dB.",
        f" * À 96 kHz : plat jusqu'à {fr(F_PASS / FS * 96, 1)} kHz, coupé dès"
        f" {fr((48000 - F_PASS / FS * 96000) / 1000, 1)} kHz.",
        " *",
        " * Prise centrale = 1/2, prises paires nulles. halfband_coefs[j] est la",
        " * prise située à ±(2j+1) échantillons du centre (filtre symétrique),",
        " * en Q31 (1.0 = 2^31).",
        " */",
        "#ifndef JBI_HALFBAND_COEFS_H",
        "#define JBI_HALFBAND_COEFS_H",
        "",
        "#include <stdint.h>",
        "",
        f"#define HALFBAND_K      {k}",
        "#define HALFBAND_TAPS   (4 * HALFBAND_K - 1)",
        "",
        "static const int32_t halfband_coefs[HALFBAND_K] = {",
    ]
    for i in range(0, k, 6):
        lines.append("    " + " ".join(f"{v:11d}," for v in coefs[i:i + 6]))
    lines += ["};", "", "#endif /* JBI_HALFBAND_COEFS_H */", ""]
    OUT.write_text("\n".join(lines), encoding="utf-8")
    print(f"écrit : {OUT}")


if __name__ == "__main__":
    main()
