#!/usr/bin/env python3
import os, wave, glob, numpy as np

AKWF_ROOT = "/tmp/wt_src/AKWF-FREE/AKWF"
WE_ROOT = "/tmp/wt_src/wavedit-online"
OUT = "/home/Atlin/expander/src/modules/strata/StrataBuiltinTables.h"

def read_wav(path):
    with wave.open(path, 'rb') as w:
        n = w.getnframes()
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        raw = w.readframes(n)
        if sw == 2:
            data = np.frombuffer(raw, dtype='<i2').astype(np.float64) / 32768.0
        elif sw == 4:
            data = np.frombuffer(raw, dtype='<i4').astype(np.float64) / 2147483648.0
        elif sw == 1:
            data = (np.frombuffer(raw, dtype=np.uint8).astype(np.float64) - 128.0) / 128.0
        else:
            raise ValueError("unsupported bit depth")
        if ch > 1:
            data = data.reshape(-1, ch).mean(axis=1)
        return data, sr, sw*8, ch

def find_file(root, target_name):
    for r,_,fs in os.walk(root):
        for f in fs:
            if f == target_name:
                return os.path.join(r,f)
    raise FileNotFoundError(target_name)

def akwf_bank(folder_name, bank_name):
    d = os.path.join(AKWF_ROOT, folder_name)
    wavs = []
    for r,_,fs in os.walk(d):
        for f in fs:
            if f.lower().endswith(".wav"):
                wavs.append(os.path.join(r,f))
    wavs.sort()
    waves = []
    for p in wavs:
        data,sr,bits,ch = read_wav(p)
        if data.shape[0] != 600:
            continue
        # rfft
        spec = np.fft.rfft(data)
        # zero DC
        spec[0] = 0.0+0.0j
        # keep harmonics 1..96 with raised-cosine taper 80..96
        n = len(spec)
        mask = np.zeros(n, dtype=np.float64)
        for k in range(1, min(97, n)):
            if k <= 80:
                mask[k] = 1.0
            elif k <= 96:
                mask[k] = 0.5*(1+np.cos(np.pi*(k-80)/16.0))
            else:
                mask[k] = 0.0
        spec = spec * mask
        # align fundamental phase (bin 1)
        if abs(spec[1]) > 1e-12:
            ph = np.angle(spec[1])
            data_filt = np.fft.irfft(spec, n=256)
            # rotate phase: shift so fundamental phase 0
            # apply phase correction by multiplying bin1.. by exp(-i ph)? simpler: time shift
            # We'll just use irfft and then normalize; phase alignment across waves handled by zeroing imaginary? 
            # Instead: force fundamental bin to real positive
            spec[1] = abs(spec[1]) + 0.0j
            # also adjust conjugate handled by rfft real input; irfft ok
        frame = np.fft.irfft(spec, n=256)
        # normalize peak
        pk = np.max(np.abs(frame))
        if pk > 1e-9:
            frame = frame / pk * 0.95
        waves.append(frame)
    waves = np.array(waves)  # (N,256)
    # sort by spectral centroid
    centroids = []
    for fr in waves:
        mag = np.abs(np.fft.rfft(fr))
        freqs = np.arange(len(mag))
        c = np.sum(freqs*mag)/(np.sum(mag)+1e-12)
        centroids.append(c)
    order = np.argsort(centroids)
    waves = waves[order]
    # pick up to 16 evenly spaced keyframes
    nkey = min(16, len(waves))
    idx = np.linspace(0, len(waves)-1, nkey).astype(int)
    keyframes = waves[idx]
    # morph into 64 frames
    out_frames = np.zeros((64,256), dtype=np.float64)
    for i in range(64):
        pos = i / 63.0 * (nkey-1)
        i0 = int(np.floor(pos))
        i1 = min(i0+1, nkey-1)
        frac = pos - i0
        out_frames[i] = (1-frac)*keyframes[i0] + frac*keyframes[i1]
        pk = np.max(np.abs(out_frames[i]))
        if pk > 1e-9:
            out_frames[i] = out_frames[i]/pk*0.95
    return bank_name, out_frames

def we_bank(target_name, bank_name):
    path = find_file(WE_ROOT, target_name)
    data,sr,bits,ch = read_wav(path)
    assert data.shape[0] == 16384, (target_name, data.shape)
    frames = data.reshape(64,256).copy()
    out = np.zeros((64,256), dtype=np.float64)
    for f in range(64):
        fr = frames[f]
        fr = fr - np.mean(fr)
        pk = np.max(np.abs(fr))
        if pk < 0.02:
            out[f] = fr  # preserve quiet
        else:
            out[f] = fr / pk * 0.95
    return bank_name, out

# Build banks
banks = []
banks.append(akwf_bank("AKWF_cello", "AK CELLO"))
banks.append(akwf_bank("AKWF_epiano", "AK EPIANO"))
banks.append(akwf_bank("AKWF_hvoice", "AK VOICE"))
banks.append(akwf_bank("AKWF_c604", "AK CHIP"))
banks.append(we_bank("RESO_PD_.WAV", "WE RESO"))
banks.append(we_bank("SAW_BEND.WAV", "WE SAW"))
banks.append(we_bank("JUNOX_HO.WAV", "WE JUNO"))
banks.append(we_bank("SYNLP35.WAV", "WE LP"))

# Generate header
lines = []
lines.append("#pragma once")
lines.append("#include <cstdint>")
lines.append("")
lines.append("namespace expander {")
lines.append("namespace strata {")
lines.append("")
lines.append("struct CuratedBankData {")
lines.append("    const char* name;")
lines.append("    int16_t data[64][256];")
lines.append("};")
lines.append("")
lines.append("inline constexpr int kNumCuratedBanks = 8;")
lines.append("")
lines.append("inline const CuratedBankData kCuratedBanks[kNumCuratedBanks] = {")
for name, frames in banks:
    lines.append(f"    {{ \"{name}\", {{")
    for f in range(64):
        vals = ", ".join(str(int(np.clip(frames[f,i]*32767.0, -32767, 32767))) for i in range(256))
        lines.append(f"        {{ {vals} }},")
    lines.append("    } },")
lines.append("};")
lines.append("")
lines.append("}  // namespace strata")
lines.append("}  // namespace expander")
lines.append("")

os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, "w") as fh:
    fh.write("\n".join(lines))
