"""Compara renders do Timbre com uma gravacao de amp real da mesma execucao.

Uso: python compare_reference.py <referencia.wav> <pasta_com_renders> [<pasta2> ...]

Para cada render mostra:
  - curva espectral media em bandas de 1/3 de oitava, relativa a 1 kHz, como desvio da referencia
  - erro espectral RMS entre 100 Hz e 6 kHz (quanto menor, mais parecido o timbre)
  - "sustain": quanto o sinal cai 0,5 s e 1 s depois de cada ataque (mede compressao/saturacao)
"""
import glob
import os
import sys
import warnings

import numpy as np
import soundfile as sf

warnings.filterwarnings("ignore")
BANDS = [100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300]


def mono(path):
    x, sr = sf.read(path, always_2d=True)
    return x.mean(axis=1), sr


def spectrum(x, sr):
    # media de Welch com janelas de 8192
    n = 8192
    w = np.hanning(n)
    frames = [x[i:i + n] * w for i in range(0, len(x) - n, n // 2)]
    frames = [f for f in frames if np.sqrt((f ** 2).mean()) > 1e-4]  # ignora silencio
    p = np.mean([np.abs(np.fft.rfft(f)) ** 2 for f in frames], axis=0)
    f = np.fft.rfftfreq(n, 1 / sr)

    def band(fc):
        m = (f >= fc * 2 ** (-1 / 6)) & (f <= fc * 2 ** (1 / 6))
        return 10 * np.log10(p[m].mean() + 1e-30)

    ref = band(1000)
    return np.array([band(fc) - ref for fc in BANDS])


def sustain(x, sr):
    # envelope em blocos de 50 ms; para cada ataque (subida > 12 dB), queda apos 0,5 s e 1 s
    b = int(0.05 * sr)
    env = np.array([20 * np.log10(np.abs(x[i:i + b]).max() + 1e-9) for i in range(0, len(x) - b, b)])
    drops05, drops1 = [], []
    i = 1
    while i < len(env) - 21:
        if env[i] - env[i - 1] > 12 and env[i] > env.max() - 20:
            pk = i + int(np.argmax(env[i:i + 3]))
            drops05.append(env[pk] - env[pk + 10])
            drops1.append(env[pk] - env[pk + 20])
            i = pk + 20
        else:
            i += 1
    if not drops05:
        return float("nan"), float("nan")
    return float(np.mean(drops05)), float(np.mean(drops1))


def main():
    ref_path = sys.argv[1]
    xr, sr = mono(ref_path)
    ref_spec = spectrum(xr, sr)
    s05, s1 = sustain(xr, sr)
    hdr = f"{'':40}" + "".join(f"{fc:>6}" for fc in BANDS) + "   erro  queda0.5s  queda1s"
    print(hdr)
    print(f"{'AMP REAL (curva absoluta)':40}" + "".join(f"{v:6.1f}" for v in ref_spec)
          + f"   {'':5}  {s05:7.1f}  {s1:7.1f}")
    print("-" * len(hdr))
    rows = []
    for folder in sys.argv[2:]:
        for p in sorted(glob.glob(os.path.join(folder, "*.wav"))):
            name = os.path.basename(p)
            if name.startswith("00"):
                continue
            x, _ = mono(p)
            d = spectrum(x, sr) - ref_spec
            mask = [(100 <= fc <= 6300) for fc in BANDS]
            err = float(np.sqrt(np.mean(d[mask] ** 2)))
            a, b = sustain(x, sr)
            label = (os.path.basename(folder.rstrip("\\/"))[:14] + " | " + name[:-4])[:39]
            rows.append((err, label, d, a, b))
            print(f"{label:40}" + "".join(f"{v:+6.1f}" for v in d) + f"   {err:5.1f}  {a:7.1f}  {b:7.1f}")
    print("\nValores dos renders = desvio (dB) em relacao ao amp real; + = mais energia que o real.")
    best = sorted(rows)[:3]
    print("Mais parecidos:", "; ".join(f"{r[1]} ({r[0]:.1f} dB)" for r in best))


if __name__ == "__main__":
    main()
