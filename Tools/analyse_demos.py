"""Analisa os WAVs gerados pelo TimbreRender: envelope de volume por trecho e conteudo espectral."""
import sys
import glob
import os
import numpy as np
from scipy.io import wavfile


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-9))


def main(folder):
    sections = [("acordes", 0.0, 4.6), ("riff", 4.7, 9.9), ("solo", 10.1, 14.0), ("final", 14.0, 15.6),
                ("cauda 0-1s", 15.6, 16.6), ("cauda 1-2s", 16.6, 17.5)]
    print(f"{'arquivo':24}" + "".join(f"{s[0]:>12}" for s in sections) + f"{'centroide':>11}{'<150Hz':>8}{'>5kHz':>8}")
    for path in sorted(glob.glob(os.path.join(folder, "*.wav"))):
        sr, data = wavfile.read(path)
        x = data.astype(np.float64)
        if data.dtype == np.int32:
            x /= 2 ** 31
        elif data.dtype == np.int16:
            x /= 2 ** 15
        if x.ndim > 1:
            x = x.mean(axis=1)
        row = f"{os.path.basename(path)[:23]:24}"
        for _, a, b in sections:
            seg = x[int(a * sr):int(b * sr)]
            row += f"{db(np.sqrt(np.mean(seg ** 2))):12.1f}"
        # espectro medio do trecho tocado
        seg = x[: int(15.6 * sr)]
        spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
        freqs = np.fft.rfftfreq(len(seg), 1 / sr)
        total = spec.sum()
        centroid = (freqs * spec).sum() / total
        low = spec[freqs < 150].sum() / total
        high = spec[freqs > 5000].sum() / total
        row += f"{centroid:11.0f}{100 * low:7.1f}%{100 * high:7.1f}%"
        print(row)


if __name__ == "__main__":
    main(sys.argv[1])
