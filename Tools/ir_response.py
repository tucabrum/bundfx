"""Resposta em frequencia (media em 1/3 de oitava, relativa a 1 kHz) de IRs de gabinete."""
import glob
import os
import sys
import warnings
import numpy as np
from scipy.io import wavfile

warnings.filterwarnings("ignore")
FREQS = [80, 120, 250, 500, 1000, 2000, 3000, 4000, 6000, 8000]


def response(path):
    sr, d = wavfile.read(path)
    x = d.astype(float)
    if x.ndim > 1:
        x = x.mean(axis=1)
    n = 1 << 18
    power = np.abs(np.fft.rfft(x, n)) ** 2
    f = np.fft.rfftfreq(n, 1 / sr)

    def band(fc):
        m = (f >= fc * 2 ** (-1 / 6)) & (f <= fc * 2 ** (1 / 6))
        return 10 * np.log10(power[m].mean())

    ref = band(1000)
    return [band(fc) - ref for fc in FREQS]


def main(folder):
    print(f"{'IR':36}" + "".join(f"{fc:>7}" for fc in FREQS))
    for p in sorted(glob.glob(os.path.join(folder, "**", "*.wav"), recursive=True)):
        if "48 24" in p:
            continue
        print(f"{os.path.basename(p)[:35]:36}" + "".join(f"{v:7.1f}" for v in response(p)))


if __name__ == "__main__":
    main(sys.argv[1])
