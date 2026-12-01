"""Each base gun's render pose in the game's convention (from the four handguns' icons): the left side to the camera, the
muzzle turned away from it and the top toward it. A fit that reads the other way takes its silhouette twin (D R M, same
outline). Fits that do not hold (another model than the picture's, or the right side) take the handguns' average turn with
the picture's own slope (its outline's main axis).

  python scripts/gun_pictures/poses.py      (in the work folder fit_pose.py and game_picture.py wrote: fits/, cuts/)

Writes poses/<base>.json there; copy the ones wanted into scripts/gun_pictures/poses. The table below names the base guns
fitted on 2026-12-01 and the fits that did not hold."""
import json
import os
import numpy as np
from PIL import Image
from scipy.spatial.transform import Rotation as Rot
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fit_pose.py')).read().split('class Model')[0])
D = np.diag([1.0, 1.0, -1.0]); M = np.diag([1.0, 1.0, -1.0]); S = np.diag([1.0, -1.0, -1.0])
f0, u0, l0 = np.array([-1.0, 0, 0]), np.array([0, -1.0, 0]), np.array([0, 0, -1.0])
items = {'m92f': '0x0102', 'sig_p226': '0x0111', 'h_and_k_p8': '0x0110', 'm29': '0x010B', 'ithaca_m37': '0x0104',
         'h_and_k_mp5': '0x0113', 'psg1': '0x011C', 'dragunov': '0x0120', 'grenade_launcher': '0x0125',
         'jail_breaker': '0x0117', 'l_hawk': '0x011A', 'm93r': '0x011E', 'ak74': '0x011D', 'hydra': '0x0119',
         'm500': '0x011B', 's75': '0x0105'}
BAD = {'ithaca_m37', 'grenade_launcher', 'm93r', 'm500', 'dragunov'}


def conventional(R):
    if (R @ f0)[2] > 0:      # muzzle toward the camera: take the twin
        R = D @ R @ M
    return R


def angles(R):
    f, u = R @ f0, R @ u0
    return np.degrees(np.arctan2(f[1], -f[0])), np.degrees(np.arcsin(-f[2])), np.degrees(np.arcsin(u[2]))


def from_angles(elev, away, top):
    """The rotation whose muzzle rises `elev` degrees in the picture and turns `away` degrees from the camera, its top
    turned `top` degrees toward the camera (columns: where -X, -Y, -Z go are the muzzle, the top, the left side)."""
    e, a, t = np.radians([elev, away, top])
    f = np.array([-np.cos(a) * np.cos(e), np.cos(a) * np.sin(e), -np.sin(a)])
    u = np.array([np.sin(e) * np.cos(t), np.cos(e) * np.cos(t), np.sin(t)])
    u -= f * (u @ f)
    u /= np.linalg.norm(u)
    l = np.cross(u, f)
    return np.column_stack([-f, -u, -l])


good = {}
os.makedirs('poses', exist_ok=True)
for t in items:
    p = json.load(open(f'fits/{t}.json'))
    R = conventional(rot(p['yaw'], p['pitch'], p['roll']))
    if (R @ l0)[2] > 0 and t not in BAD:
        good[t] = R
        print(f'{t:16s} elev/away/top {np.round(angles(R), 1)}')
hand = [good[t] for t in ('m92f', 'sig_p226', 'h_and_k_p8', 'l_hawk')]
avg = np.mean([angles(R) for R in hand], axis=0)
print('handguns average elev/away/top', avg.round(1))
for t, it in items.items():
    p = json.load(open(f'fits/{t}.json'))
    if t in good:
        R = good[t]
        how = 'fit'
    else:
        a = np.array(Image.open(f'cuts/{it}_game.png').convert('RGBA'))[..., 3] > 128
        ys, xs = np.nonzero(a)
        pts = np.stack([xs - xs.mean(), -(ys - ys.mean())], 1)
        w, v = np.linalg.eigh(pts.T @ pts)
        axis = v[:, 1] if v[0, 1] < 0 else -v[:, 1]   # pointing left
        elev = np.degrees(np.arctan2(axis[1], -axis[0]))
        # the outline's slope is the projected muzzle's; search the in-plane turn that gives it with the average turn
        R = from_angles(elev, avg[1], avg[2])
        assert abs(np.linalg.det(R) - 1) < 1e-6
        how = f'average turn, slope {elev:.1f}'
    q = dict(p)
    q['matrix'] = R.tolist()
    json.dump(q, open(f'poses/{t}.json', 'w'), indent=1)
    print(f'{t:16s} {how:28s} elev/away/top {np.round(angles(R), 1)}  left-to-camera {round(float((R @ l0)[2]), 2)}')
