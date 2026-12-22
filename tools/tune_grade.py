"""Offline grade tuner: exact model of col_filter v1 PS + inverse of Grade B captures.

Shader math (mg_setup__dmapack_col_filter__v1__PS.asm):
  luma = 0.59*R + 0.30*G + 0.11*B
  c1   = c + desat*(luma - c)                       (matrix M = (1-d)I + d*1*w^T)
  t    = (c1*gain - 0.5)*contrast + (bright + 0.5)
  t    = min(max(t, clampMin), clampMax)
  r    = saturate(|v3.xy|*vigX + vigY); v = 1 - r^1.4; out = t*v*(1-fadeW) + fadeColor*fadeW
  (fade + vignette untouched by plugin, so simulate with v=1, fadeW=0)

CURRENT is the deployed grade (Grade C + v3.2.1 saturation restore, desat = 0.10 - 0.10 = 0.0).
BASE_B is the previously deployed grade B,
used to reconstruct pre-filter scenes from captures taken while B was active.
"""
import sys
import numpy as np
from PIL import Image

W = np.array([0.59, 0.30, 0.11], dtype=np.float32)
CURRENT = dict(gain=(0.81, 0.895, 1.52), desat=0.10 - 0.10, contrast=1.0, bright=0.0,
               cmin=(0.0, 0.0, 0.0), cmax=(1.0, 1.0, 1.0))
BASE_B = dict(gain=(0.88, 0.94, 1.15), desat=0.25, contrast=1.0, bright=0.0,
              cmin=(0.0, 0.0, 0.0), cmax=(1.0, 1.0, 1.0))

def grade(c, gain, desat=0.0, contrast=1.0, bright=0.0, cmin=(0, 0, 0), cmax=(1, 1, 1)):
    luma = (c * W).sum(2, keepdims=True)
    c1 = c + desat * (luma - c)
    t = (c1 * np.array(gain, dtype=np.float32) - 0.5) * contrast + (bright + 0.5)
    t = np.maximum(t, np.array(cmin, dtype=np.float32))
    t = np.minimum(t, np.array(cmax, dtype=np.float32))
    return np.clip(t, 0.0, 1.0)

def inv_grade(out, gain, desat=0.0, contrast=1.0, bright=0.0):
    """Invert the forward grade (ignoring clamps/clip). Returns pre-filter estimate."""
    c1 = ((out - (bright + 0.5)) / contrast + 0.5) / np.array(gain, dtype=np.float32)
    # invert c1 = (1-d)c + d*w.(c) * 1  =>  M = (1-d)I + d*1*w^T
    M = (1.0 - desat) * np.eye(3) + desat * np.outer(np.ones(3), W)
    Minv = np.linalg.inv(M).astype(np.float32)
    return c1 @ Minv.T

def load(path):
    return np.asarray(Image.open(path).convert('RGB'), dtype=np.float32) / 255.0

def stats(img, name=""):
    m = img.reshape(-1, 3).mean(0)
    lum = (img * W).sum(2)
    thr = np.quantile(lum, 0.99)
    hi = img[lum >= thr].mean(0)
    sat = (img.max(2) - img.min(2)).mean()
    clip = (img >= 0.995).any(2).mean()
    print(f"{name:34s} mean=({m[0]:.3f},{m[1]:.3f},{m[2]:.3f}) B/R={m[2]/max(m[0],1e-6):.3f} "
          f"G/R={m[1]/max(m[0],1e-6):.3f} sat={sat:.3f} top1%luma=({hi[0]:.3f},{hi[1]:.3f},{hi[2]:.3f}) "
          f"B/R={hi[2]/max(hi[0],1e-6):.3f} clipAny={clip*100:.1f}%")
    return m, hi

CANDS = [
    ("B  g(.88,.94,1.15) d.25  [old]", (0.88, 0.94, 1.15), 0.25, (0, 0, 0), (1, 1, 1)),
    ("F  g(.82,.90,1.45) d.10", (0.82, 0.90, 1.45), 0.10, (0, 0, 0), (1, 1, 1)),
    ("C  g(.81,.895,1.52) d.10 [current]", (0.81, 0.895, 1.52), 0.10, (0, 0, 0), (1, 1, 1)),
    ("G  g(.80,.89,1.60) d.10", (0.80, 0.89, 1.60), 0.10, (0, 0, 0), (1, 1, 1)),
]

def strip(images, path, tile=(640, 400)):
    tiles = [Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).resize(tile, Image.LANCZOS) for a in images]
    Wd = sum(t.width for t in tiles)
    out = Image.new('RGB', (Wd, tile[1]))
    x = 0
    for t in tiles:
        out.paste(t, (x, 0)); x += t.width
    out.save(path)

if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "stats"
    if mode == "stats":
        for f, tag in [("ab_title_e_neutral.png", "title_neutral"),
                       ("ab_title_f_originalCB.png", "title_origCB"),
                       ("ab_noise_a_unpatched.png", "title_noise_unpatched"),
                       ("steam_01.png", "steam_01(title,B)"),
                       ("steam_02.png", "steam_02(menu,B)"),
                       ("steam_07.png", "steam_07(gameplay,B)"),
                       ("verify_10.png", "verify_10(menu,B)"),
                       ("verify_12.png", "verify_12(load,B)"),
                       ("verify_20.png", "verify_20(gameplay,B)"),
                       ("live_hi.png", "live_hi")]:
            try:
                im = load(f)
            except FileNotFoundError:
                print("missing", f); continue
            stats(im, tag)
            if tag.startswith(("steam_07", "verify_20", "steam_02")):
                pre = inv_grade(im, **{k: BASE_B[k] for k in ("gain", "desat", "contrast", "bright")})
                stats(np.clip(pre, 0, 1), tag + " pre-B est")
