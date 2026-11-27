"""Tests du prototype. Lancement : py -I -X utf8 test_zonematch.py (depuis ce dossier)."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
import zonematch as zm  # noqa: E402

rng = np.random.default_rng(42)
results = []


def check(name, cond, detail=""):
    results.append(cond)
    print(("OK   " if cond else "ECHEC"), name, detail)


# 1. CIEDE2000 : paires de test de Sharma et al. (2005), tableau 1, paires 1, 2, 3, 7
pairs = [((50, 2.6772, -79.7751), (50, 0, -82.7485), 2.0425),
         ((50, 3.1571, -77.2803), (50, 0, -82.7485), 2.8615),
         ((50, 2.8361, -74.0200), (50, 0, -82.7485), 3.4412),
         ((50, 0, 0), (50, -1, 2), 2.3669)]
for i, (l1, l2, exp) in enumerate(pairs):
    got = float(zm.delta_e2000(np.array(l1), np.array(l2)))
    check(f"dE2000 Sharma paire {i}", abs(got - exp) < 1e-4, f"{got:.4f} attendu {exp}")

# 2. Matrice connue retrouvee sans bruit (6 zones de teintes variees)
M_true = np.array([[1.10, -0.08, 0.02], [0.05, 0.95, 0.03], [-0.02, 0.10, 0.88]])
src = rng.uniform(0.05, 0.6, (6, 3))
ref = src @ M_true.T
name, T = zm.fit_auto(src, ref)
check("auto choisit la matrice (teintes variees)", name == "matrice", f"cond={zm.conditioning(src):.1f}")
check("matrice retrouvee", np.allclose(T[:, :3], M_true, atol=1e-9))
check("dE restant ~0", float(zm.report(T, src, ref).max()) < 1e-6)

# 3. Une seule zone -> gain par canal
k = np.array([1.2, 1.0, 0.8])
s1 = np.array([[0.3, 0.25, 0.2]])
name, T = zm.fit_auto(s1, s1 * k)
check("1 zone -> gain", name == "gain" and np.allclose(np.diag(T[:, :3]), k))

# 4. Teintes trop proches -> pas de matrice
base = np.array([0.40, 0.30, 0.22])
src = base * rng.uniform(0.5, 1.5, (5, 1)) + rng.normal(0, 0.002, (5, 3))
ref = src @ M_true.T
name, _ = zm.fit_auto(src, ref)
check("teintes proches -> repli (pas matrice)", name != "matrice", f"{name}, cond={zm.conditioning(src):.0f}")

# 5. Mesure de zone : pixels ecretes exclus, mediane robuste
img = np.full((100, 100, 3), 0.3)
img[:10] = 1.0                                    # 10 % de la zone ecretes
img[50, 50] = [0.9, 0.0001, 0.5]                  # pixel aberrant (canal bouche)
st = zm.zone_median(img, (0, 0, 1, 1))
check("pixels ecretes exclus", abs(st.excluded - 0.1001) < 1e-6, f"exclus={st.excluded:.4f}")
check("mediane = valeur de fond", np.allclose(st.median, 0.3))

# 6. Bruit realiste : la correction ramene les zones sous 1 dE
src = rng.uniform(0.05, 0.6, (6, 3))
ref = src @ M_true.T
noisy = src * (1 + rng.normal(0, 0.003, src.shape))
name, T = zm.fit_auto(noisy, ref)
de = zm.report(T, noisy, ref)
check("bruit 0,3 % -> dE max < 1", float(de.max()) < 1.0, f"{name}, dE max={de.max():.3f}")

print(f"\n{sum(results)}/{len(results)} reussis")
sys.exit(0 if all(results) else 1)
