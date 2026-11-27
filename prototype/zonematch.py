"""Prototype Python du coeur de calcul (reference pour le portage C++).

Toutes les images sont en RGB lineaire, float, forme (H, W, 3).
Une correction est une matrice 3x4 T = [M | b] : sortie = M @ rgb + b.
"""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np

# --- Mesure d'une zone -------------------------------------------------------


@dataclass
class ZoneStats:
    median: np.ndarray      # (3,) mediane par canal des pixels valides
    excluded: float         # part des pixels exclus (0..1)
    count: int              # pixels valides


def zone_median(img: np.ndarray, rect: tuple[float, float, float, float],
                lo: float = 0.0005, hi: float = 0.98) -> ZoneStats:
    """Mediane par canal dans rect = (x0, y0, x1, y1) en fractions de l'image.

    Un pixel est exclu si un de ses canaux est <= lo (bouche) ou >= hi (ecrete).
    Les seuils s'appliquent aux valeurs telles que recues (a regler selon l'espace d'entree).
    """
    h, w, _ = img.shape
    x0, y0, x1, y1 = rect
    c0, c1 = int(round(x0 * w)), max(int(round(x1 * w)), int(round(x0 * w)) + 1)
    r0, r1 = int(round(y0 * h)), max(int(round(y1 * h)), int(round(y0 * h)) + 1)
    px = img[r0:r1, c0:c1].reshape(-1, 3)
    ok = np.all((px > lo) & (px < hi), axis=1)
    total = px.shape[0]
    valid = px[ok]
    if valid.shape[0] == 0:
        raise ValueError("zone sans pixel valide (tout est ecrete ou bouche)")
    return ZoneStats(np.median(valid, axis=0), 1.0 - valid.shape[0] / total, int(valid.shape[0]))


# --- Solveurs ----------------------------------------------------------------

def _w(weights, n):
    return np.ones(n) if weights is None else np.asarray(weights, float)


def fit_gain(src: np.ndarray, ref: np.ndarray, weights=None) -> np.ndarray:
    """Gain par canal (moindres carres passant par l'origine). src, ref : (n, 3)."""
    w = _w(weights, len(src))[:, None]
    k = (w * src * ref).sum(0) / (w * src * src).sum(0)
    return np.hstack([np.diag(k), np.zeros((3, 1))])


def fit_gain_offset(src: np.ndarray, ref: np.ndarray, weights=None) -> np.ndarray:
    """Gain + decalage par canal (regression ponderee par canal). Il faut >= 2 zones."""
    w = _w(weights, len(src))
    T = np.zeros((3, 4))
    for c in range(3):
        A = np.stack([src[:, c], np.ones(len(src))], axis=1) * np.sqrt(w)[:, None]
        sol, *_ = np.linalg.lstsq(A, ref[:, c] * np.sqrt(w), rcond=None)
        T[c, c], T[c, 3] = sol
    return T


def fit_matrix(src: np.ndarray, ref: np.ndarray, weights=None) -> np.ndarray:
    """Matrice 3x3 sans decalage : ref ~ M @ src (moindres carres ponderes). Il faut >= 3 zones."""
    sw = np.sqrt(_w(weights, len(src)))[:, None]
    Mt, *_ = np.linalg.lstsq(src * sw, ref * sw, rcond=None)
    return np.hstack([Mt.T, np.zeros((3, 1))])


def conditioning(src: np.ndarray) -> float:
    """Conditionnement des couleurs sources normalisees en luminance.

    On divise chaque couleur par sa somme : seule compte la diversite de teinte.
    Une grande valeur = teintes trop proches pour estimer une matrice fiable.
    """
    chroma = src / src.sum(1, keepdims=True)
    return float(np.linalg.cond(chroma)) if len(src) >= 3 else float("inf")


MATRIX_MAX_COND = 30.0  # seuil provisoire, a regler sur de vrais plans


def fit_auto(src: np.ndarray, ref: np.ndarray, weights=None) -> tuple[str, np.ndarray]:
    """Choisit le modele selon le nombre de zones et leur diversite de teinte."""
    n = len(src)
    if n >= 4 and conditioning(src) <= MATRIX_MAX_COND:
        return "matrice", fit_matrix(src, ref, weights)
    if n >= 2 and np.all(np.ptp(src, axis=0) > 1e-3):
        return "gain+decalage", fit_gain_offset(src, ref, weights)
    return "gain", fit_gain(src, ref, weights)


def apply(T: np.ndarray, rgb: np.ndarray) -> np.ndarray:
    """Applique T (3x4) a des couleurs (..., 3)."""
    return rgb @ T[:, :3].T + T[:, 3]


# --- Delta E 2000 ------------------------------------------------------------

# RGB lineaire Rec.709 / sRGB -> XYZ (D65). A remplacer par les primaires de travail (DWG...).
RGB709_TO_XYZ = np.array([[0.4124564, 0.3575761, 0.1804375],
                          [0.2126729, 0.7151522, 0.0721750],
                          [0.0193339, 0.1191920, 0.9503041]])
WHITE_D65 = np.array([0.95047, 1.0, 1.08883])


def rgb_to_lab(rgb: np.ndarray, to_xyz: np.ndarray = RGB709_TO_XYZ) -> np.ndarray:
    xyz = np.asarray(rgb, float) @ to_xyz.T / WHITE_D65
    d = 6 / 29
    f = np.where(xyz > d ** 3, np.cbrt(xyz), xyz / (3 * d * d) + 4 / 29)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def delta_e2000(lab1: np.ndarray, lab2: np.ndarray) -> np.ndarray:
    """CIEDE2000 (Sharma, Wu, Dalal 2005), kL = kC = kH = 1."""
    L1, a1, b1 = np.moveaxis(np.asarray(lab1, float), -1, 0)
    L2, a2, b2 = np.moveaxis(np.asarray(lab2, float), -1, 0)
    C1, C2 = np.hypot(a1, b1), np.hypot(a2, b2)
    Cm = (C1 + C2) / 2
    G = 0.5 * (1 - np.sqrt(Cm ** 7 / (Cm ** 7 + 25.0 ** 7)))
    a1p, a2p = (1 + G) * a1, (1 + G) * a2
    C1p, C2p = np.hypot(a1p, b1), np.hypot(a2p, b2)
    h1p = np.degrees(np.arctan2(b1, a1p)) % 360
    h2p = np.degrees(np.arctan2(b2, a2p)) % 360
    dLp = L2 - L1
    dCp = C2p - C1p
    dh = h2p - h1p
    dh = np.where(C1p * C2p == 0, 0, np.where(dh > 180, dh - 360, np.where(dh < -180, dh + 360, dh)))
    dHp = 2 * np.sqrt(C1p * C2p) * np.sin(np.radians(dh / 2))
    Lpm = (L1 + L2) / 2
    Cpm = (C1p + C2p) / 2
    hs = h1p + h2p
    hpm = np.where(C1p * C2p == 0, hs,
                   np.where(np.abs(h1p - h2p) <= 180, hs / 2,
                            np.where(hs < 360, (hs + 360) / 2, (hs - 360) / 2)))
    T = (1 - 0.17 * np.cos(np.radians(hpm - 30)) + 0.24 * np.cos(np.radians(2 * hpm))
         + 0.32 * np.cos(np.radians(3 * hpm + 6)) - 0.20 * np.cos(np.radians(4 * hpm - 63)))
    dtheta = 30 * np.exp(-(((hpm - 275) / 25) ** 2))
    Rc = 2 * np.sqrt(Cpm ** 7 / (Cpm ** 7 + 25.0 ** 7))
    Sl = 1 + 0.015 * (Lpm - 50) ** 2 / np.sqrt(20 + (Lpm - 50) ** 2)
    Sc = 1 + 0.045 * Cpm
    Sh = 1 + 0.015 * Cpm * T
    Rt = -np.sin(np.radians(2 * dtheta)) * Rc
    return np.sqrt((dLp / Sl) ** 2 + (dCp / Sc) ** 2 + (dHp / Sh) ** 2 + Rt * (dCp / Sc) * (dHp / Sh))


def report(T: np.ndarray, src: np.ndarray, ref: np.ndarray) -> np.ndarray:
    """Delta E 2000 restant par zone apres correction."""
    return delta_e2000(rgb_to_lab(apply(T, src)), rgb_to_lab(ref))
