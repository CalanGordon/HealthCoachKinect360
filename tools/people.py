#!/usr/bin/env python3
"""Real people for the tracker and the net: the ITOP pictures (Haque, Peng, Luo, Alahi, Yeung and Fei-Fei, "Towards Viewpoint Invariant 3D
Human Pose Estimation", ECCV 2016; zenodo.org/records/3932973, CC BY 4.0), made into films that tools/people.c can read, and what comes of
those.

  people.py films <folder with ITOP_side_*.h5.gz> <folder for the films>
  people.py score <folder of films> <folder of rows> <folder for pictures> [net]
  people.py counts <folder of films> <folder of rows> <exercise that these are for> <folder for pictures>
  people.py level <file of samples>...
  people.py samples <file of samples> <picture.png>
  people.py bodies <file of samples>...

A film is all pictures of one person in order, <set>-<person>.film: records of Taken (tools/people.c), the lowest byte first. In them
everything is as src/depth.h has it: x to the sensor's left, which is to the right of somebody who faces it, y up and z away from it, and the
pictures 160 by 120 places of whole millimetres, each the middle one of the four that the set has there. Beside it lies its stance: which way
is up, how high the lens stands and how big the person is.

What the set is like, as its files have it: 320 by 240 places of distances in metres, in the Kinect's own steps, 26 mm at 3 m, 15 pictures a second
by how people fall who jump in them; one room and one lens for all, 1.2 m above the floor, everybody about 3 m off, their feet right at the
picture's lower edge. It shows them as a looking-glass does: its first three columns never say anything, where the Kinect's last eight do. Its
joints are those of a figure that a program has fitted (every bone in the same share of the others), and 45 of 100 pictures are ones in which
people found them right (is_valid) and marked who is there: all of them but in the test people's pictures, whose masks mostly leave out the legs.
The numbers of the mask's parts mean another part in every film. The sensor's distances are off by a share that grows with the height: the wall
behind and the floor aren't square to each other in it, and all who stand or fall lean by six degrees. BENT puts all three right.
"""

import gzip
import os
import shutil
import struct
import sys
import warnings
import zlib
from concurrent.futures import ProcessPoolExecutor

import numpy as np

WIDE, HIGH = 320, 240
COLUMNS, ROWS = 160, 120
TOLD = 15
# How wide a place of the set's is, metres for each metre that it is off, and where its lens looks: between two places.
CELL, MIDDLE_X, MIDDLE_Y = 0.003506, 160.0, 120.0
# By what share too short a distance is for each metre that a place lies higher than the lens.
BENT = 0.035
# The app's own lens (src/depth.h).
FOCAL, MIDDLE_COLUMN, MIDDLE_ROW = 575.8 / 4, (COLUMNS - 1) / 2, (ROWS - 1) / 2

# Where the set's figure has lost somebody who turns, and pictures are marked as checked all the same: they face another way than it says, and
# their left is its right. A net that had never seen the set said so, and by the pictures it is right: in them people turn on evenly, while the
# set's figure springs round at both ends and has its knees bend backwards.
WRONG_WAY = {"test-00": [(660, 671), (711, 720)], "train-10": [(313, 336)], "train-11": [(967, 1017)], "train-15": [(2731, 2854)],
             "train-17": [(283, 308), (354, 370)], "train-18": [(743, 750), (2157, 2238)]}
# Bits of `valid` (tools/people.c).
CHECKED, TURNED_WRONG = 1, 2

TAKEN = np.dtype([("person", "<u4"), ("number", "<u4"), ("valid", "<u4"), ("marked", "<u4"), ("told", "<f4", (TOLD, 3)),
                  ("visible", "u1", 16), ("mm", "<u2", (ROWS * COLUMNS,)), ("part", "u1", (ROWS * COLUMNS,))])


# The films ---------------------------------------------------------------------------------------------------------------------------


def unpacked(folder, name, to):
    """The .h5 of a .h5.gz."""
    path = os.path.join(to, name)
    with gzip.open(os.path.join(folder, name + ".gz"), "rb") as packed, open(path, "wb") as out:
        shutil.copyfileobj(packed, out, 1 << 22)
    return path


def ids_of(data):
    """Who is in each picture, and which one of theirs it is: '05_00012'."""
    return np.array([[int(part) for part in name.decode().split("_")] for name in np.asarray(data)], np.uint32)


def places_of():
    """For each place of the app's small picture the four of the set's that lie there, the looking-glass turned round."""
    x = MIDDLE_X + (MIDDLE_COLUMN - np.arange(COLUMNS)) / FOCAL / CELL
    y = MIDDLE_Y - (MIDDLE_ROW - np.arange(ROWS)) / FOCAL / CELL
    two = lambda at, count: np.clip(np.floor(at - 0.5).astype(int), 0, count - 2)[:, None] + np.arange(2)
    four = two(y, HIGH)[:, None, :, None] * WIDE + two(x, WIDE)[None, :, None, :]
    return four.reshape(ROWS * COLUMNS, 4)


def shrink(metres, marks, four):
    """As src/depth.c does it: the middle one of those that say something, if two of the four do; and the mark of that very place."""
    mm = np.rint(metres.reshape(len(metres), -1).astype(np.float32) * 1000.0)
    mm = np.where((mm >= 500) & (mm <= 6000), mm, 0).astype(np.uint16)[:, four]
    order = np.argsort(mm, axis=2, kind="stable")
    says = np.count_nonzero(mm, axis=2)
    middle = np.take_along_axis(order, (4 - says + says // 2).clip(0, 3)[:, :, None], 2)
    small = np.where(says >= 2, np.take_along_axis(mm, middle, 2)[:, :, 0], 0)
    part = np.take_along_axis(marks.reshape(len(marks), -1)[:, four], middle, 2)[:, :, 0]
    return small, np.where(small > 0, part + 1, 0).astype(np.uint8)


def mended(at):
    """Where something is that the sensor has there."""
    return at / (1.0 - BENT * at[..., 1:2])


BONES_TOLD = [(0, 1), (1, 8), (8, 9), (8, 10), (1, 2), (1, 3), (2, 4), (3, 5), (4, 6), (5, 7), (9, 11), (10, 12), (11, 13), (12, 14)]


def from_bones(at, told):
    """How far places are from the nearest bone, metres."""
    a, b = told[[bone[0] for bone in BONES_TOLD]], told[[bone[1] for bone in BONES_TOLD]]
    along = b - a
    share = np.clip(((at[:, None] - a) * along).sum(-1) / np.maximum((along * along).sum(-1), 1e-6), 0, 1)
    return np.linalg.norm(at[:, None] - a - share[..., None] * along, axis=-1).min(1)


def clean_mask(taken):
    """Takes off what is marked but far from every bone, as a door behind them, and says whether the rest is all of them: both knees are on it."""
    at = in_lens(taken["mm"]).reshape(-1, 3)
    marked = np.flatnonzero(taken["part"])
    taken["part"][marked[from_bones(at[marked], taken["told"]) > 0.4]] = 0
    part = taken["part"].reshape(ROWS, COLUMNS) > 0
    knees = taken["told"][11:13]
    column = np.rint(MIDDLE_COLUMN - knees[:, 0] * FOCAL / knees[:, 2]).astype(int).clip(3, COLUMNS - 4)
    row = np.rint(MIDDLE_ROW - knees[:, 1] * FOCAL / knees[:, 2]).astype(int).clip(3, ROWS - 4)
    return all(part[y - 3:y + 4, x - 3:x + 4].any() for x, y in zip(column, row))


def write_film(job):
    import h5py
    pictures, labels, first, last, to = job
    four = places_of()
    higher = np.repeat((MIDDLE_ROW - np.arange(ROWS)) / FOCAL, COLUMNS)
    with h5py.File(pictures, "r") as seen, h5py.File(labels, "r") as told, open(to, "wb") as out:
        for begin in range(first, last, 256):
            pick = slice(begin, min(begin + 256, last))
            taken = np.zeros(pick.stop - pick.start, TAKEN)
            taken["person"], taken["number"] = ids_of(seen["id"][pick]).T
            number = taken["number"].astype(int)
            wrong = [(number >= a) & (number <= b) for a, b in WRONG_WAY.get(os.path.basename(to)[:-5], [])]
            taken["valid"] = CHECKED * (told["is_valid"][pick] == 1) + TURNED_WRONG * np.any(wrong + [number < 0], 0)
            taken["told"] = mended(told["real_world_coordinates"][pick].astype(np.float32))
            taken["visible"][:, :TOLD] = told["visible_joints"][pick] == 1
            # The masks of the others are 0 everywhere.
            marks = np.where(taken["valid"][:, None, None] & CHECKED, told["segmentation"][pick], -1)
            mm, taken["part"] = shrink(seen["data"][pick], marks, four)
            taken["mm"] = np.rint(mm / (1.0 - BENT * higher * mm / 1000.0))
            for i in np.flatnonzero(taken["valid"] & CHECKED):
                taken["marked"][i] = clean_mask(taken[i])
            taken.tofile(out)
    return stance_of(to)


def film_at(path):
    return np.memmap(path, TAKEN, "r")


def in_lens(mm):
    """Where places of the app's picture are, as src/depth.h has it: metres."""
    z = mm.reshape(-1, ROWS, COLUMNS).astype(np.float32) / 1000.0
    x = (MIDDLE_COLUMN - np.arange(COLUMNS)) / FOCAL * z
    y = (MIDDLE_ROW - np.arange(ROWS))[:, None] / FOCAL * z
    return np.stack([x, y, z], -1)


def room_of(mm):
    """The room behind whoever moves about in it: at each place what lies far off there as a rule."""
    said = np.where(mm > 0, mm.astype(np.float32), np.nan)
    enough = np.count_nonzero(mm, axis=0) * 3 > len(mm)
    said[:, ~enough] = 0.0
    behind = np.nanpercentile(said, 70, axis=0)
    near = np.abs(said - behind) < 60.0
    return np.where(enough, np.where(near, said, 0.0).sum(0) / np.maximum(near.sum(0), 1), 0.0)


def floor_of(points):
    """The plane that most of the points below the lens lie in, more or less level: its way up, and how high the lens is above it."""
    dice = np.random.default_rng(1)
    low = points[(points[:, 1] < -0.4) & (points[:, 2] > 0.5)]
    best, most = None, 0
    for _ in range(4000):
        a, b, c = low[dice.integers(len(low), size=3)]
        up = np.cross(b - a, c - a)
        length = np.linalg.norm(up)
        if length < 0.02 or abs(up[1]) < 0.9 * length:
            continue
        up = up / length * np.sign(up[1])
        off = (low - a) @ up
        # What has much below it is a table.
        on = np.count_nonzero(np.abs(off) < 0.02) - 4 * np.count_nonzero(off < -0.08)
        if on > most:
            best, most = (up, -a @ up), on
    up, high = best
    for _ in range(8):
        near = low[np.abs(low @ up + high) < 0.025]
        middle = near.mean(0)
        up = np.linalg.svd(near - middle, full_matrices=False)[2][2]
        up *= np.sign(up[1])
        high = -middle @ up
    return up, high, len(near), np.abs(near @ up + high).mean(), np.count_nonzero(low @ up + high < -0.06)


def basis_of(up):
    """The room's directions as src/outline.c has them, in rows: the player's right, up, and towards the sensor."""
    away = np.array([0.0, 0.0, 1.0]) - up * up[2]
    away /= np.linalg.norm(away)
    return np.stack([np.cross(up, away), up, -away])


def stance_of(path):
    film = film_at(path)
    room = room_of(np.asarray(film["mm"][:: max(len(film) // 250, 1)]))
    up, high, near, off, under = floor_of(in_lens(room).reshape(-1, 3))
    basis = basis_of(up)
    # How tall they are, by the highest of them about their head while they stand and hold their hands below it.
    some = film[np.flatnonzero(film["valid"] == 1)[::5]]
    told = some["told"] @ basis.T + [0.0, high, 0.0]
    places = in_lens(some["mm"]) @ basis.T + [0.0, high, 0.0]
    about = np.linalg.norm(places[..., [0, 2]] - told[:, None, None, 0, [0, 2]], axis=-1) < 0.17
    tops = np.where(about & (some["part"].reshape(about.shape) > 0), places[..., 1], 0.0).max((1, 2))
    upright = (told[:, 6:8, 1].max(1) < told[:, 1, 1]) & (told[:, 1, 1] - told[:, 9:11, 1].mean(1) > 0.93 * np.linalg.norm(told[:, 1] - told[:, 9:11].mean(1), axis=1))
    tall = np.median(tops[upright])
    with open(path + ".stance", "w") as out:
        print(*up, high, (tall + 0.01) / 1.757, file=out)
    feet = np.percentile(told[:, 13:15, 1], (5, 50, 95))
    return (f"{os.path.basename(path)}: {len(film)} pictures, {np.count_nonzero(film['valid'])} checked; the lens {high:.3f} m up, looks down by "
            f"{np.degrees(np.arcsin(-up[2])):.2f} and leans by {np.degrees(np.arcsin(up[0])):.2f} degrees ({near} places of the floor, {1000 * off:.0f} mm off, "
            f"{under} under it); {tall:.2f} m tall; their feet {feet[0]:.2f} {feet[1]:.2f} {feet[2]:.2f} m up")


def films(folder, to):
    import h5py
    os.makedirs(to, exist_ok=True)
    room = os.path.join(to, "unpacked")
    os.makedirs(room, exist_ok=True)
    jobs = []
    for part in ("test", "train"):
        pictures = unpacked(folder, f"ITOP_side_{part}_depth_map.h5", room)
        labels = unpacked(folder, f"ITOP_side_{part}_labels.h5", room)
        with h5py.File(pictures, "r") as seen, h5py.File(labels, "r") as told:
            ids = ids_of(seen["id"])
            assert (ids == ids_of(told["id"])).all(), "the labels are the pictures'"
        for person in np.unique(ids[:, 0]):
            which = np.flatnonzero(ids[:, 0] == person)
            assert (np.diff(which) == 1).all() and (np.diff(ids[which, 1].astype(int)) == 1).all(), "a person's pictures lie in order, none left out"
            jobs.append((pictures, labels, which[0], which[-1] + 1, os.path.join(to, f"{part}-{person:02d}.film")))
    with ProcessPoolExecutor() as pool:
        for made in pool.map(write_film, jobs):
            print(made, flush=True)
    shutil.rmtree(room)




# What the tracker makes of them ----------------------------------------------------------------------------------------------------

# The app's joints (src/joints.h).
HIPS, WAIST, CHEST, HEAD, SHOULDER, ELBOW, HAND, HIP, KNEE, ANKLE, TOE = 0, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16
JOINTS = 18
ROW = np.dtype([("person", "<u4"), ("number", "<u4"), ("valid", "<u4"), ("marked", "<u4"), ("told", "<f4", (TOLD, 3)), ("visible", "<u4"),
                ("seen", "<u4"), ("found", "<u4"), ("off", "<f4"), ("size", "<f4"), ("joint", "<f4", (JOINTS, 3)), ("sure", "<f4", JOINTS),
                ("high", "<f4"), ("floor", "<u4"), ("lean", "<f4"), ("places", "<u4"), ("marks", "<u4"), ("both", "<u4"), ("area", "<f4"),
                ("cut", "<u4"), ("bare", "<u4", 2), ("count", "<u4"), ("misses", "<u4"), ("held", "<f4"), ("player", "u1", ROWS * COLUMNS // 8)])
# Which of the set's joints each of ours is, -1 for none. What it calls the right is at the picture's left before it is turned round, so it is
# our left: people's knees bend, their hands reach and their feet point the way that this says they face.
OF_SET = np.array([-1, 8, 1, 0, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, -1, -1])
TOLD_OF = [i for i in range(JOINTS) if OF_SET[i] >= 0] + [HIPS]
NAMES = ["hips", "waist", "chest", "head", "shoulder left", "shoulder right", "elbow left", "elbow right", "hand left", "hand right",
         "hip left", "hip right", "knee left", "knee right", "ankle left", "ankle right", "toe left", "toe right"]
NEAR = 0.10
# With more places than that which no bone of the labels explains, an arm or a leg is elsewhere (tools/people.c).
BARE_MOST = 12


def unit(way):
    return way / np.maximum(np.linalg.norm(way, axis=-1, keepdims=True), 1e-6)


def dot(a, b):
    return (a * b).sum(-1)


def square(way, to):
    """What of a way stands square to another, 1 long."""
    return unit(way - to * dot(way, to)[..., None])


def truth_of(rows):
    """The set's joints as those of ours that they are; the hips are the middle between the two."""
    joint = np.where(OF_SET[:, None] >= 0, rows["told"][:, OF_SET], np.nan)
    joint[:, HIPS] = joint[:, HIP:HIP + 2].mean(1)
    return joint


def later(rows):
    """The same with the set's joints of half a picture later: they are so late, held against a net that sees each picture by itself."""
    made = rows.copy()
    here = np.flatnonzero((rows["person"][1:] == rows["person"][:-1]) & (rows["number"][1:] == rows["number"][:-1] + 1) & (rows["valid"][1:] == rows["valid"][:-1]))
    one, other = rows["told"][here], rows["told"][here + 1]
    made["told"][here] = np.where(np.linalg.norm(one - other, axis=2, keepdims=True) < 0.40, (one + other) / 2, one)
    return made


def faces(joint):
    """Which way they face by their joints, as glance_facing has it: radians to their own right, 0 to the sensor."""
    right = joint[:, HIP + 1] + joint[:, SHOULDER + 1] - joint[:, HIP] - joint[:, SHOULDER]
    ahead = np.cross(right, joint[:, CHEST] - joint[:, HIPS])
    level = np.hypot(right[:, 0], right[:, 2]) >= 0.5 * np.linalg.norm(right, axis=1)
    return np.where(level, np.arctan2(-right[:, 2], right[:, 0]), np.arctan2(ahead[:, 0], ahead[:, 2]))


def turn_between(a, b):
    return np.abs((a - b + np.pi) % (2 * np.pi) - np.pi)


def bases_of(joint):
    """For each joint the directions that belong to it, in which it may lie elsewhere for the set than for us: for the trunk's, outward, up and
    ahead; for the arms' and the legs', along the lower half, outward, and square to both."""
    right = joint[:, HIP + 1] + joint[:, SHOULDER + 1] - joint[:, HIP] - joint[:, SHOULDER]
    up = unit(joint[:, CHEST] - joint[:, HIPS])
    right = square(right, up)
    trunk = np.stack([right, up, np.cross(right, up)], 1)
    bases = np.repeat(trunk[:, None], JOINTS, 1)
    for first, last in ((ELBOW, HAND), (KNEE, ANKLE)):
        for side in (0, 1):
            along = unit(joint[:, last + side] - joint[:, first + side])
            out = square(right, along)
            bases[:, first + side] = bases[:, last + side] = np.stack([along, out, np.cross(out, along)], 1)
    outward = np.where(np.isin(np.arange(JOINTS), (ELBOW, HAND, KNEE, ANKLE, ELBOW + 1, HAND + 1, KNEE + 1, ANKLE + 1)), 1, 0)
    for i in range(SHOULDER, JOINTS):
        bases[:, i, outward[i]] *= 1 if i % 2 else -1
    return bases


def crossed(joint):
    """Whose legs go over to each other's side though both thighs hang down (tools/people.c)."""
    turned = faces(joint)
    right = np.stack([np.cos(turned), 0 * turned, -np.sin(turned)], 1)
    hang = (joint[:, HIP:KNEE, 1] - joint[:, KNEE:ANKLE, 1] > 0.25).all(1)
    return hang & ((dot(joint[:, KNEE + 1] - joint[:, KNEE], right) < -0.03) | (dot(joint[:, ANKLE + 1] - joint[:, ANKLE], right) < -0.03))


def fits_of(rows):
    """Which joints' labels lie on the person by the set's own word, and have no arm or leg of theirs elsewhere (tools/people.c)."""
    fits = ((rows["visible"][:, None] >> np.maximum(OF_SET, 0)) & 1 == 1) & (OF_SET >= 0)
    fits[:, HIPS] = fits[:, HIP] & fits[:, HIP + 1]
    fits[:, ELBOW:HIP] &= rows["bare"][:, :1] <= BARE_MOST
    fits[:, KNEE:TOE] &= (rows["bare"][:, 1:] <= BARE_MOST) & ~crossed(truth_of(rows))[:, None]
    return fits


VIEWS = ("before", "half", "side", "behind")


def view_of(truth):
    return np.digitize(np.degrees(np.abs(faces(truth))), (45, 75, 105))


def views_of(truth):
    return [("all", np.ones(len(truth), bool))] + [(name, view_of(truth) == v) for v, name in enumerate(VIEWS)]


def apart_of(rows):
    """Where our joints lie from the set's as a rule, metres: for each joint so far in the directions that belong to it (bases_of), both sides
    alike, and so far towards the sensor from wherever that looks, as whoever marked them put them nearer the skin that it saw. All the ways in
    which people are seen count alike, and what is somewhere else altogether doesn't."""
    truth, ours = truth_of(rows), rows["joint"].astype(np.float64)
    good = fits_of(rows) & ((rows["found"] == 1) & (rows["valid"] == 1) & (turn_between(faces(ours), faces(truth)) < np.pi / 4))[:, None]
    bases, view, off = bases_of(truth), view_of(truth), ours - truth
    made = np.zeros((JOINTS, 4))
    for i in TOLD_OF:
        both = [i] if i < SHOULDER else [i & ~1, i | 1]
        ways = np.concatenate([np.concatenate([bases[good[:, k], k], np.tile([[0.0, 0.0, 1.0]], (np.count_nonzero(good[:, k]), 1))[:, None]], 1) for k in both])
        some, seen = np.concatenate([off[good[:, k], k] for k in both]), np.concatenate([view[good[:, k]] for k in both])
        middle = np.median(np.einsum("nij,nj->ni", ways[:, :3], some), 0)
        by = np.append(middle, 0.0)
        for _ in range(12):
            left = np.linalg.norm(some - np.einsum("nij,i->nj", ways, by), axis=1)
            near = left < 0.12
            many = np.bincount(seen[near], minlength=4)
            weight = np.sqrt(near / np.maximum(many[seen], 300) / np.maximum(left, 0.02))
            # A little against what the pictures don't tell apart, as ahead and towards the sensor of those who all face that.
            keep = 0.03 * np.eye(4)
            by = np.linalg.lstsq(np.concatenate([(ways * weight[:, None, None]).transpose(0, 2, 1).reshape(-1, 4), keep]),
                                 np.concatenate([(some * weight[:, None]).reshape(-1), np.zeros(4)]), rcond=None)[0]
        made[i] = by
    return made


def aim_of(rows, by):
    """Where our joints would be if the set were right."""
    truth = truth_of(rows)
    return truth + np.einsum("nijk,ij->nik", bases_of(truth), by[:, :3]) + by[:, 3:] * [0.0, 0.0, 1.0]


def show_apart(rows, by):
    """And what is left of that, the middle one for each way in which they are seen, and for each person."""
    rows = rows[(rows["valid"] == 1) & (rows["found"] == 1)]
    truth, ours = truth_of(rows), rows["joint"].astype(np.float64)
    good = fits_of(rows) & (turn_between(faces(ours), faces(truth)) < np.pi / 4)[:, None] & (np.linalg.norm(ours - aim_of(rows, by), axis=2) < 0.15)
    off, view = ours - aim_of(rows, by), view_of(truth)
    middle = lambda pick, i: 100 * np.linalg.norm(np.median(np.concatenate([(off[:, k] * ([-1, 1, 1] if k != i else 1))[good[:, k] & pick] for k in ([i] if i < SHOULDER else [i - 1, i])]), 0))
    print("where our joints lie from the set's as a rule, by the training people, cm: outward, up and ahead for the head, the trunk, shoulders and hips, for elbows and "
          "hands, knees and ankles along the lower half of the limb, outward, and square to both; and towards the sensor. Then how far the middle one is from that")
    print(f"{'':10s}{'':32s}" + "".join(f"{name:>8s}" for name in VIEWS) + "   a person")
    for i in TOLD_OF:
        if i < SHOULDER or i % 2:
            each = [middle(rows["person"] == person, i) for person in np.unique(rows["person"])]
            print(f"{NAMES[i].replace(' right', 's'):10s}" + "".join(f"{100 * v:8.1f}" for v in by[i]) +
                  "".join(f"{middle(view == v, i) if good[view == v][:, i].sum() > 20 else np.nan:8.1f}" for v in range(4)) + f"{np.nanmean(each):11.1f}")


def lag(rows, by):
    """How many pictures late the joints are that move: how far they are behind on their way, against how far they get from one picture to the next."""
    aim, ours, fits = aim_of(rows, by), rows["joint"].astype(np.float64), fits_of(rows) & ((rows["found"] == 1) & (rows["valid"] == 1))[:, None]
    ends = (rows["person"][2:] == rows["person"][:-2]) & (rows["number"][2:] == rows["number"][:-2] + 2)
    way, off = (aim[2:] - aim[:-2]) / 2, ours[1:-1] - aim[1:-1]
    far = np.linalg.norm(way, axis=2)
    use = ends[:, None] & fits[2:] & fits[1:-1] & fits[:-2] & (far > 0.04) & (far < 0.25) & (np.linalg.norm(off, axis=2) < 0.4)
    late = lambda which: -dot(off, way)[:, which][use[:, which]].sum() / (far[:, which][use[:, which]] ** 2).sum()
    print("late by, pictures: " + ", ".join(f"{name} {late(which):.2f} ({np.count_nonzero(use[:, which])})" for name, which in
        (("hands", [HAND, HAND + 1]), ("elbows", [ELBOW, ELBOW + 1]), ("knees", [KNEE, KNEE + 1]), ("ankles", [ANKLE, ANKLE + 1]), ("head", [HEAD]))))


def share(of):
    return 100.0 * np.mean(of) if len(of) else np.nan


def slope(joint, side):
    """How far a thigh is from hanging straight down, degrees."""
    way = unit(joint[:, KNEE + side] - joint[:, HIP + side])
    return np.degrees(np.arccos(np.clip(-way[:, 1], -1, 1)))


def lean(joint):
    return np.degrees(np.arccos(np.clip(unit(joint[:, CHEST] - joint[:, HIPS])[:, 1], -1, 1)))


def score_joints(off, use, views):
    print(f"{'':15s}" + "".join(f"{view:>14s}" for view, _ in views) + f"{'95 of 100':>11s}")
    upper = [HEAD, CHEST] + list(range(SHOULDER, HIP))
    lower = [WAIST] + list(range(HIP, TOE))
    for which, what in [([HIPS], "hips")] + [([i], NAMES[i]) for i in TOLD_OF[:-1]] + [(upper, "upper"), (lower, "lower"), (upper + lower, "all 15")]:
        line = f"{what:15s}"
        for _, pick in views:
            some = off[pick][:, which][use[pick][:, which]]
            line += f"{100 * np.nanmean(some) if np.isfinite(some).any() else np.nan:8.1f}{share(some < NEAR):6.1f}"
        some = off[:, which][use[:, which]]
        print(line + f"{100 * min(np.percentile(np.where(np.isfinite(some), some, 9.0), 95), 9.99):11.0f}")


def jumps(rows):
    """How far each joint is from the middle between where it was a picture before and where it is a picture later."""
    ends = (rows["person"][2:] == rows["person"][:-2]) & (rows["number"][2:] == rows["number"][:-2] + 2) & (rows["found"][2:] & rows["found"][1:-1] & rows["found"][:-2] == 1)
    joint = rows["joint"].astype(np.float64)
    off = np.linalg.norm(joint[1:-1] - (joint[2:] + joint[:-2]) / 2, axis=2)[ends][:, TOLD_OF[:-1]]
    print(f"jumps from one picture to the next: {100 * np.mean(off):.1f} cm on average, over 10 cm {share(off > 0.10):.1f} of 100, over 25 cm {share(off > 0.25):.2f}")


def certain(rows, by):
    """How far off a joint is where the net says that it is so far off."""
    rows = rows[(rows["valid"] == 1) & (rows["found"] == 1)]
    off, fits = np.linalg.norm(rows["joint"] - aim_of(rows, by), axis=2), fits_of(rows)
    edges = [0, 0.02, 0.03, 0.045, 0.07, 0.1, 0.15, 0.25, 99]
    print("said to be off, cm | of 100 | are off on average | within 10 cm")
    for low, high in zip(edges[:-1], edges[1:]):
        pick = fits & (rows["sure"] >= low) & (rows["sure"] < high)
        if pick.any():
            print(f"  {100 * low:5.1f} to {min(100 * high, 99):5.1f} {100 * np.count_nonzero(pick) / np.count_nonzero(fits):6.1f} {100 * off[pick].mean():8.1f} {share(off[pick] < NEAR):8.1f}")


def score(rows, by, right, by_right, name):
    """The numbers for some people's checked pictures; `by` is where our joints lie from the set's; and `right` the same with its legs put right."""
    off_from = lambda rows, to: np.where(rows["found"][:, None] == 1, np.linalg.norm(rows["joint"].astype(np.float64) - to, axis=2), np.nan)
    as_told, all_rows = rows[rows["valid"] & CHECKED > 0], later(rows)
    print(f"\n== {name}: {len(as_told)} checked pictures")
    print("all labels, as others report this set: how far off a joint is on average, cm, and in how many of 100 it is within 10 cm")
    score_joints(off_from(as_told, aim_of(as_told, by)), np.ones((len(as_told), JOINTS), bool), views_of(truth_of(as_told)))
    rows = all_rows[all_rows["valid"] == CHECKED]
    truth, aim = truth_of(rows), aim_of(rows, by)
    ours = rows["joint"].astype(np.float64)
    found, fits, views = rows["found"] == 1, fits_of(rows), views_of(truth)
    print(f"from here on by the labels of half a picture later, as they are so late, and without {len(as_told) - len(rows)} that have the person the wrong way round: " +
          ", ".join(f"{view} {np.count_nonzero(pick)}" for view, pick in views[1:]) + f"; of the joints {share(fits[:, TOLD_OF[:-1]].ravel()):.0f} of 100 fit the picture")
    score_joints(off_from(rows, aim), fits, views)
    lean_true, lean_ours = lean(aim), lean(ours)
    cross = lambda i: (np.linalg.norm(ours[:, i] - aim[:, i + 1], axis=1) + np.linalg.norm(ours[:, i + 1] - aim[:, i], axis=1)) - (
        np.linalg.norm(ours[:, i] - aim[:, i], axis=1) + np.linalg.norm(ours[:, i + 1] - aim[:, i + 1], axis=1))
    between = turn_between(faces(ours), faces(truth))
    for what, of, among in [("isn't found, %", ~found, None), ("trunk leans over 60 degrees, not truly, %", (lean_ours > 60) & (lean_true < 60), found),
                            ("  upside down, %", (lean_ours > 90) & (lean_true < 60), found), ("faces the other way, %", between > np.pi / 2, found),
                            ("legs taken for each other, %", cross(KNEE) + cross(ANKLE) < -0.20, found), ("arms, %", cross(ELBOW) + cross(HAND) < -0.20, found)]:
        print(f"{what:44s}" + "".join(f"{share(of[pick if among is None else pick & among]):9.1f}" for _, pick in views))
    steep_true, steep_ours = (np.maximum(slope(joint, 0), slope(joint, 1)) for joint in (aim, ours))
    legs = found & fits[:, KNEE:TOE].all(1)
    for what, of, among in [("trunk's lean off, degrees", np.abs(lean_ours - lean_true), found), ("facing off, degrees", np.degrees(between), found),
                            ("thighs' slope off, degrees", (np.abs(slope(ours, 0) - slope(aim, 0)) + np.abs(slope(ours, 1) - slope(aim, 1))) / 2, legs),
                            ("  too little, where the steeper is over 35", steep_true - steep_ours, legs & (steep_true > 35)),
                            ("hips' height off, cm", 100 * np.abs(ours[:, HIPS, 1] - aim[:, HIPS, 1]), found)]:
        some = [of[pick & among] for _, pick in views]
        print(f"{what:44s}" + "".join(f"{np.mean(s) if len(s) else np.nan:9.1f}" for s in some) + "   95 of 100: " + " ".join(f"{np.percentile(s, 95) if len(s) else np.nan:.0f}" for s in some))
    whole = rows["marked"] == 1
    print(f"{'the outline: of the mask missed, taken beside':44s}" + "".join(
        f"{share_of(rows['marks'] - rows['both'], rows['marks'], pick & whole):5.1f}{share_of(rows['places'] - rows['both'], rows['marks'], pick & whole):4.1f}" for _, pick in views))
    jumps(all_rows)
    lag(all_rows, by)
    aim, fits = aim_of(right, by_right), fits_of(right)
    ours, found, views = right["joint"].astype(np.float64), right["found"] == 1, views_of(aim)
    print("and with the set's hips, knees and ankles at the height at which people have them (levelled)")
    score_joints(off_from(right, aim), fits, views)
    legs = found & fits[:, HIP:TOE].all(1)
    steep = lambda joint: np.stack([slope(joint, 0), slope(joint, 1)], 1)
    for what, of, among in [("thighs' slope off, degrees", np.abs(steep(ours) - steep(aim)).mean(1), legs), ("hips' height off, cm", 100 * np.abs(ours[:, HIPS, 1] - aim[:, HIPS, 1]), found & fits[:, HIPS])]:
        some = [of[pick & among] for _, pick in views]
        print(f"{what:44s}" + "".join(f"{np.mean(s) if len(s) else np.nan:9.1f}" for s in some) + "   95 of 100: " + " ".join(f"{np.percentile(s, 95) if len(s) else np.nan:.0f}" for s in some))


def share_of(some, all_of, pick):
    return 100.0 * some[pick].astype(float).sum() / max(all_of[pick].astype(float).sum(), 1.0)


def read_rows(folder, part):
    names = sorted(name for name in os.listdir(folder) if name.startswith(part) and name.endswith(".rows"))
    return np.concatenate([np.fromfile(os.path.join(folder, name), ROW) for name in names])




# Pictures to look at ---------------------------------------------------------------------------------------------------------------

DIGITS = {"0": (7, 5, 5, 5, 7), "1": (2, 6, 2, 2, 7), "2": (7, 1, 7, 4, 7), "3": (7, 1, 7, 1, 7), "4": (5, 5, 7, 1, 1), "5": (7, 4, 7, 1, 7),
          "6": (7, 4, 7, 5, 7), "7": (7, 1, 1, 1, 1), "8": (7, 5, 7, 5, 7), "9": (7, 5, 7, 1, 7), " ": (0, 0, 0, 0, 0), "-": (0, 0, 7, 0, 0)}
BONES = [(HEAD, CHEST), (CHEST, WAIST), (WAIST, HIPS)] + [(a + side, b + side) for side in (0, 1) for a, b in (
    (SHOULDER, ELBOW), (ELBOW, HAND), (HIP, KNEE), (KNEE, ANKLE), (ANKLE, TOE))] + [(CHEST, SHOULDER), (CHEST, SHOULDER + 1), (HIPS, HIP), (HIPS, HIP + 1)]


def write_png(path, rgb):
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    lines = b"".join(b"\0" + line.tobytes() for line in rgb)
    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", rgb.shape[1], rgb.shape[0], 8, 2, 0, 0, 0)) +
                  chunk(b"IDAT", zlib.compress(lines, 9)) + chunk(b"IEND", b""))


def write_number(rgb, x, y, text, colour):
    for letter in text:
        for row, bits in enumerate(DIGITS[letter]):
            for column in range(3):
                if bits >> (2 - column) & 1:
                    rgb[y + 2 * row:y + 2 * row + 2, x + 2 * column:x + 2 * column + 2] = colour
        x += 8


def draw_figure(rgb, at, colour_of, wide):
    """Lines from joint to joint, each in the colour of the one it ends at."""
    for a, b in BONES:
        if not np.isfinite(at[[a, b]]).all():
            continue
        many = int(np.abs(at[b] - at[a]).max()) + 1
        for x, y in np.rint(at[a] + (at[b] - at[a]) * np.linspace(0, 1, many)[:, None]).astype(int):
            if 0 <= y < rgb.shape[0] - wide and 0 <= x < rgb.shape[1] - wide:
                rgb[y:y + wide, x:x + wide] = colour_of[b]


def in_picture(joint, stance):
    """Where joints in the room are in the app's picture: columns and rows."""
    lens = (joint - [0.0, stance[3], 0.0]) @ basis_of(stance[:3])
    return np.stack([MIDDLE_COLUMN - lens[..., 0] * FOCAL / lens[..., 2], MIDDLE_ROW - lens[..., 1] * FOCAL / lens[..., 2]], -1)


def tile_of(taken, stance, player=None, white=None, ours=None, near=None, larger=2):
    """A picture: what is taken for the player lighter, the set's joints white, ours green or, where they are far off, red."""
    mm = taken["mm"].astype(np.float32)
    middle = np.median(mm[player]) if player is not None and player.any() else 3000.0
    grey = np.where(mm > 0, 150 - 90 * np.clip((mm - middle) / 700.0, -1, 1), 0)
    rgb = np.stack([grey] * 3, -1)
    rgb[mm == 0] = (50, 0, 70)
    if player is not None:
        rgb = np.where(player[:, None], rgb * [0.75, 1.0, 1.25] + [0, 0, 20], rgb * 0.55)
    rgb = rgb.clip(0, 255).astype(np.uint8).reshape(ROWS, COLUMNS, 3).repeat(larger, 0).repeat(larger, 1)
    to_tile = lambda joint: (in_picture(joint, stance) + 0.5) * larger
    if ours is not None:
        draw_figure(rgb, to_tile(ours), [(60, 240, 80) if good else (255, 60, 50) for good in near], 2)
    if white is not None:
        draw_figure(rgb, to_tile(white), [(255, 255, 255) if i % 2 or i < SHOULDER else (255, 225, 90) for i in range(JOINTS)], 1)
    write_number(rgb, 3, 3, str(taken["number"]), (255, 255, 120) if taken["valid"] else (150, 200, 255))
    return rgb


def write_sheet(path, tiles, across):
    while len(tiles) % across:
        tiles.append(np.zeros_like(tiles[0]))
    lines = [np.concatenate([np.pad(tile, ((0, 2), (0, 2), (0, 0))) for tile in tiles[i:i + across]], 1) for i in range(0, len(tiles), across)]
    write_png(path, np.concatenate(lines, 0))


def sheet_of(folder, name, rows, which, path, by=None, across=6):
    """Some pictures of a film with what the tracker made of them."""
    film = film_at(os.path.join(folder, name + ".film"))
    stance = np.loadtxt(os.path.join(folder, name + ".film.stance"))
    truth = truth_of(rows)
    aim = aim_of(rows, by) if by is not None else truth
    tiles = []
    for i in which:
        ours = rows["joint"][i]
        off = np.linalg.norm(ours - aim[i], axis=1)
        tiles.append(tile_of(film[i], stance, np.unpackbits(rows["player"][i], bitorder="little") > 0, aim[i] if rows["valid"][i] & CHECKED else None,
                             ours if rows["found"][i] else None, ~(off >= NEAR)))
    write_sheet(path, tiles, across)


def score_all(folder, made, to, by_net):
    os.makedirs(to, exist_ok=True)
    learnt, tried = read_rows(made, "train"), read_rows(made, "test")
    by = apart_of(later(learnt))
    show_apart(later(learnt), by)
    checked = lambda rows: later(rows)[rows["valid"] == CHECKED]
    learnt_right, shares = righted(checked(learnt), folder, None)
    tried_right, _ = righted(checked(tried), folder, shares)
    by_right = apart_of(learnt_right)
    score(tried, by, tried_right, by_right, "the 4 test people")
    score(learnt, by, learnt_right, by_right, "the 16 training people")
    if by_net:
        print("\nthe test people")
        certain(later(tried), by)
        print("the training people")
        certain(later(learnt), by)
    print("\nby person: checked pictures, of them half turned, from the side, from behind; joints within 10 cm of 100, upper, lower, all, and all whose "
          "labels fit; not found; faces the other way; the outline missed and beside")
    for rows in (later(tried), later(learnt)):
        for person in np.unique(rows["person"]):
            own = rows[(rows["person"] == person) & (rows["valid"] == 1)]
            truth = truth_of(own)
            off = np.where(own["found"][:, None] == 1, np.linalg.norm(own["joint"] - aim_of(own, by), axis=2), 9.0)
            near, whole = off < NEAR, own["marked"] == 1
            upper, lower = [HEAD, CHEST] + list(range(SHOULDER, HIP)), [WAIST] + list(range(HIP, TOE))
            print(f"  {person:02d} {len(own):5d}" + "".join(f"{np.count_nonzero(pick):5d}" for _, pick in views_of(truth)[2:]) +
                  "".join(f"{share(near[:, which].ravel()):6.0f}" for which in (upper, lower, upper + lower)) + f"{share(near[:, upper + lower][fits_of(own)[:, upper + lower]]):6.0f}  "
                  f"{share(own['found'] == 0):5.1f} {share(turn_between(faces(own['joint']), faces(truth)) > np.pi / 2):5.1f}  {share_of(own['marks'] - own['both'], own['marks'], whole):5.1f} "
                  f"{share_of(own['places'] - own['both'], own['marks'], whole):5.1f}")
    # What went worst, and some as they come.
    for name in sorted(n[:-5] for n in os.listdir(made) if n.endswith(".rows")):
        rows = later(np.fromfile(os.path.join(made, name + ".rows"), ROW))
        off = np.linalg.norm(rows["joint"] - aim_of(rows, by), axis=2)
        off = np.where(fits_of(rows), np.minimum(np.where(rows["found"][:, None] == 1, off, 0.6), 0.6), 0.0)
        bad = np.where(rows["valid"] == 1, off[:, TOLD_OF].mean(1), 0.0)
        worst = []
        for i in np.argsort(-bad):
            if len(worst) < 12 and all(abs(int(i) - k) > 15 for k in worst):
                worst.append(int(i))
        sheet_of(folder, name, rows, sorted(worst), os.path.join(to, f"{name}-worst.png"), by, 4)
        if name.startswith("test"):
            sheet_of(folder, name, rows, np.linspace(5, len(rows) - 1, 48).astype(int), os.path.join(to, f"{name}.png"), by, 8)


# Legs at the right height ----------------------------------------------------------------------------------------------------------


def levelled(joint, known, who, size, floor, shares, name):
    """Puts the set's legs at the right height. Its figure is fitted anew now and then, and is too long or too short from then on: of people who
    stand it has the ankles anywhere from 6 to 21 cm above the floor. But whoever stands has hips, knees and ankles at about the same share of how
    tall they are as others have, less what they bend their legs: so the pictures around each in which they stand tell how much too high the set
    has them. What lies far from that even so, or has nobody standing around it, isn't known. `floor` is what to add to a joint's height to have
    it above the floor. Returns the joints, which are known, and those shares, which are found if they are None."""
    AROUND, FAR_OFF, LEAST = 80, 0.05, 30
    parts, names = [HIP, KNEE, ANKLE], ("hips", "knees", "ankles")
    both = lambda one, other: known[:, one] & known[:, other]
    steep = lambda one, other: np.where(both(one, other), np.degrees(np.arccos(np.clip(unit(joint[:, one] - joint[:, other])[:, 1], -1, 1))), np.nan)
    thigh, shin = (np.stack([steep(a + side, b + side) for side in (0, 1)], 1) for a, b in ((HIP, KNEE), (KNEE, ANKLE)))
    upright = (steep(CHEST, HIPS) < 15) & (thigh < 24).all(1) & ~(shin > 24).any(1)
    high = (np.stack([np.where(known[:, i:i + 2], joint[:, i:i + 2, 1], np.nan) for i in parts], 1) + floor[:, None, None]) / size[:, None, None]
    # As high as they would be on straight legs of somebody whose thighs are 44 cm long, and the shins 40.
    shorter = np.stack([0.40 * (1 - np.cos(np.radians(np.nan_to_num(shin)))), 0.44 * (1 - np.cos(np.radians(np.nan_to_num(thigh))))], 1)
    high[:, 1] += shorter[:, 0]
    high[:, 0] += shorter.sum(1)
    with np.errstate(all="ignore"), warnings.catch_warnings():
        warnings.simplefilter("ignore")
        high = np.nanmean(high, 2)
    people = np.unique(who)
    stands = {(person, i): np.flatnonzero((who == person) & upright & np.isfinite(high[:, i])) for person in people for i in range(3)}
    if shares is None:
        shares = np.array([np.median([np.median(high[stands[person, i], i]) for person in people if len(stands[person, i]) > 50]) for i in range(3)])
        print("somebody of 1.757 m who stands has hips, knees and ankles so high, cm: " + ", ".join(f"{100 * v:.1f}" for v in shares))
    too_high = np.full((len(joint), 3), np.nan)
    for person in people:
        own, line = np.flatnonzero(who == person), f"  {name} {person:02d}: too high, cm, at 5, 50 and 95 of 100, and the spread of those who stand, before and then:"
        for i in range(3):
            stand = stands[person, i]
            if len(stand) < LEAST:
                line += f"  {names[i]} nobody knows"
                continue
            around, off = min(AROUND, (len(stand) - 1) // 2), high[stand, i] - shares[i]
            middle = np.median(np.lib.stride_tricks.sliding_window_view(np.pad(off, around, "edge"), 2 * around + 1), 1)
            after = np.searchsorted(stand, own).clip(0, len(stand) - 1)
            before = (after - 1).clip(0)
            too_high[own, i] = middle[np.where(own - stand[before] < stand[after] - own, before, after)] * size[own]
            line += f"  {names[i]} " + " ".join(f"{100 * v:.1f}" for v in np.percentile(too_high[own, i], (5, 50, 95))) + f", {100 * off.std():.1f} {100 * (off - middle).std():.1f}"
        print(line)
    # Each bone is too long or too short, so that every joint is off along those above it; straight down where one of its ends isn't known.
    way = lambda one, other: np.where(both(one, other)[:, None], unit(joint[:, one] - joint[:, other]), [0.0, 1.0, 0.0])
    by = way(CHEST, HIPS) * too_high[:, :1]
    moved, still = joint.copy(), known.copy()
    for i in (HIPS, HIP, HIP + 1):
        moved[:, i] -= by
    for side in (0, 1):
        to_knee = by + way(HIP + side, KNEE + side) * (too_high[:, 1:2] - too_high[:, :1])
        moved[:, KNEE + side] -= to_knee
        moved[:, ANKLE + side] -= to_knee + way(KNEE + side, ANKLE + side) * (too_high[:, 2:] - too_high[:, 1:2])
    with np.errstate(invalid="ignore"):
        wrong = upright[:, None] & (np.abs((high - shares) * size[:, None] - too_high) > FAR_OFF)
    for i, joints in enumerate(([HIPS, HIP, HIP + 1], [KNEE, KNEE + 1], [ANKLE, ANKLE + 1])):
        for k in joints:
            still[:, k] &= ~wrong[:, i] & np.isfinite(moved[:, k, 1])
    return moved, still, shares


def level(paths):
    """The same for files of samples (tools/sample.h), the first of which tells the shares."""
    shares = None
    for path in paths:
        samples = np.memmap(path, SAMPLE, "r+")
        moved, still, shares = levelled(samples["joint"].astype(np.float64), samples["known"] > 0, samples["who"], samples["size"].astype(np.float64),
                                        samples["extra"][:, 0].astype(np.float64), shares, os.path.basename(path))
        print(f"  {os.path.basename(path)}: known before and now, of 100: hips, knees, ankles " +
              ", ".join(f"{share(samples['known'][:, k:k + 2].ravel() > 0):.0f} {share(still[:, k:k + 2].ravel()):.0f}" for k in (HIP, KNEE, ANKLE)))
        samples["joint"] = np.where(still[..., None], moved, 0.0)
        samples["known"] = still
        samples.flush()


def righted(rows, folder, shares):
    """And for rows, checked ones; returns the shares, too."""
    size = np.zeros(len(rows))
    for person in np.unique(rows["person"]):
        size[rows["person"] == person] = np.loadtxt(os.path.join(folder, f"{'test' if person < 4 else 'train'}-{person:02d}.film.stance"))[4]
    known = fits_of(rows)
    moved, still, shares = levelled(np.nan_to_num(truth_of(rows).astype(np.float64)), known, rows["person"], size, np.zeros(len(rows)), shares, "")
    made = rows.copy()
    for i in range(HIP, TOE):
        made["told"][:, OF_SET[i]] = np.where(np.isfinite(moved[:, i]), moved[:, i], made["told"][:, OF_SET[i]])
        made["visible"] &= ~np.where(known[:, i] & ~still[:, i], np.uint32(1 << OF_SET[i]), np.uint32(0))
    return made, shares


# What is counted ------------------------------------------------------------------------------------------------------------------


def deep_of(rows):
    """The pictures in the middle of each stretch in which both thighs lie flatter than halfway and the hips are low, as in a squat, by the labels."""
    truth = truth_of(rows).astype(np.float64)
    high = truth[:, HIPS, 1]
    deep = (np.minimum(slope(truth, 0), slope(truth, 1)) > 45) & (high < 0.80 * np.median(high)) & (lean(truth) < 60) & (rows["valid"] & TURNED_WRONG == 0)
    at = np.flatnonzero(deep)
    parts = np.split(at, np.flatnonzero(np.diff(at) > 10) + 1) if len(at) else []
    return [int(part[np.argmin(high[part])]) for part in parts if len(part) > 2]


def strip_of(film, stance, rows, which, mark):
    """Pictures of a film beside each other, cut out about the player, with the tracker's joints and those that people have checked."""
    truth, tiles = truth_of(rows), []
    for i in np.clip(which, 0, len(rows) - 1):
        player = np.unpackbits(rows["player"][i], bitorder="little") > 0
        tile = tile_of(film[i], stance, player, truth[i] if rows["valid"][i] == CHECKED else None, rows["joint"][i] if rows["found"][i] else None, np.ones(JOINTS, bool))
        middle = int(np.median(np.flatnonzero(player) % COLUMNS)) if player.any() else COLUMNS // 2
        left = 2 * int(np.clip(middle - 32, 0, COLUMNS - 64))
        cut = tile[:, left:left + 128].copy()
        write_number(cut, 3, 3, str(rows["number"][i]), mark)
        tiles.append(cut)
    return np.concatenate(tiles, 1)


def counts(folder, made, exercise, to):
    """What the app counted of an exercise while people did whatever they did; for squats, how many by the labels, too, and which of those it counted.
    With pictures of some: the two seconds before each that was counted, and the second before and after each squat that wasn't."""
    os.makedirs(to, exist_ok=True)
    counted, missed, seconds, held, longest, strips, squats, right = 0, 0, 0.0, 0.0, 0.0, [], 0, 0
    for name in sorted(n[:-5] for n in os.listdir(made) if n.endswith(".rows")):
        rows = np.fromfile(os.path.join(made, name + ".rows"), ROW)
        film, stance = film_at(os.path.join(folder, name + ".film")), np.loadtxt(os.path.join(folder, name + ".film.stance"))
        more = np.flatnonzero(np.diff(rows["count"].astype(int), prepend=0) > 0)
        rises = np.diff(rows["held"].astype(np.float64), prepend=0.0)
        counted, missed, seconds = counted + int(rows["count"][-1]), missed + int(rows["misses"][-1]), seconds + len(rows) / 15.0
        held, longest = held + rises[rises > 0].sum(), max(longest, float(rows["held"].max()))
        for i in more:
            strips.append((name, int(i), strip_of(film, stance, rows, i + np.arange(-30, 1, 5), (120, 255, 120))))
        if exercise == "squat":
            for i in deep_of(rows):
                near = more[np.abs(more - i) <= 30]
                squats, right = squats + 1, right + (len(near) > 0)
                print(f"  {name} {rows['number'][i]}: a squat by the labels ({'checked' if rows['valid'][i] & CHECKED else 'not checked'}), " +
                      ("counted" if len(near) else "not counted"))
                if len(near) == 0:
                    strips.append((name, i, strip_of(film, stance, rows, i + np.arange(-15, 16, 5), (255, 120, 120))))
    print(f"{exercise:14s} {counted:4d} counted, {60 * counted / seconds:5.2f} a minute; {missed:4d} tries that weren't one; held for {held:6.1f} s, {longest:5.1f} at the most" +
          (f"; {squats} squats by the labels, {right} of them counted" if exercise == "squat" else ""))
    some = [strips[i] for i in np.unique(np.linspace(0, len(strips) - 1, 16).astype(int))] if strips else []
    if some:
        for name, i, _ in some:
            print(f"    on the sheet: {name} {i}")
        write_sheet(os.path.join(to, f"{exercise}.png"), [strip for _, _, strip in some], 2)


# Samples (tools/sample.h) ----------------------------------------------------------------------------------------------------------


SAMPLE = np.dtype([("seen", "u1", (64, 64)), ("nearer", "i1", (64, 64)), ("unsaid", "u1", (64, 64)), ("extra", "<f4", 8), ("joint", "<f4", (JOINTS, 3)),
                   ("known", "<f4", JOINTS), ("turned", "<f4"), ("turned_known", "<f4"), ("size", "<f4"), ("source", "<u4"), ("who", "<u4"), ("what", "<u4")])


def show_samples(path, to):
    """Some of a file of samples (tools/sample.h) with their joints, and what there is in it."""
    samples = np.memmap(path, SAMPLE, "r")
    turned = np.degrees(np.abs(samples["turned"]))
    print(f"{path}: {len(samples)} samples of {np.unique(samples['who']).tolist()}; from before {np.count_nonzero(turned < 45)}, half turned "
          f"{np.count_nonzero((turned >= 45) & (turned < 75))}, from the side {np.count_nonzero((turned >= 75) & (turned <= 105))}, from behind {np.count_nonzero(turned > 105)}; "
          f"sizes {samples['size'].min():.2f} to {samples['size'].max():.2f}; the floor is known in {share(samples['extra'][:, 1] > 0):.1f} of 100")
    dice = np.random.default_rng(3)
    pick = np.sort(np.concatenate([dice.choice(np.flatnonzero(which), min(12, np.count_nonzero(which)), False) for which in (turned < 45, (turned >= 45) & (turned <= 105), turned > 105)]))
    tiles = []
    for one in samples[pick]:
        grey = np.where(one["seen"] > 0, 130 + 0.9 * one["nearer"], 0.0) + 40.0 * (one["unsaid"] / 255.0)
        rgb = np.stack([grey, grey, np.where(one["unsaid"] > 0, grey + 40, grey)], -1).clip(0, 255).astype(np.uint8).repeat(4, 0).repeat(4, 1)
        at = np.where(one["known"][:, None] > 0, np.stack([one["joint"][:, 0], -one["joint"][:, 1]], 1) / 0.0375 + 32.0, np.nan) * 4.0
        draw_figure(rgb, at, [(255, 255, 255) if i % 2 or i < SHOULDER else (255, 225, 90) for i in range(JOINTS)], 2)
        write_number(rgb, 3, 3, f"{one['who']} {int(np.degrees(one['turned']))}", (150, 200, 255))
        tiles.append(rgb)
    write_sheet(to, tiles, 9)


def bodies(paths):
    """What people are like as the net sees them, for real ones and drawn ones alike: how wide they are at some heights, how far before the
    joints the skin is, how rough it is."""
    cell = 0.0375
    middle_of = lambda of: " ".join(f"{100 * v:5.1f}" for v in np.percentile(of, (10, 50, 90))) + f" ({len(of):5d})" if len(of) >= 20 else f"{'-':>17s} ({len(of):5d})"
    lines = {}
    for path in paths:
        one = np.fromfile(path, SAMPLE)
        known, joint = one["known"] > 0, one["joint"].astype(np.float64)
        size = np.where(one["size"] > 0, one["size"], 1.0)[:, None]
        seen, nearer = one["seen"] / 255.0, one["nearer"] / 127.0
        turned = np.degrees(np.abs(one["turned"]))
        trunk = known[:, [HIPS, CHEST, HIP, HIP + 1]].all(1)
        legs = known[:, KNEE:TOE].all(1)
        thighs, shins = (unit(joint[:, a:a + 2] - joint[:, b:b + 2])[..., 1].min(1) > np.cos(np.radians(15)) for a, b in ((HIP, KNEE), (KNEE, ANKLE)))
        upright = trunk & legs & thighs & shins & (unit(joint[:, CHEST] - joint[:, HIPS])[:, 1] > np.cos(np.radians(12)))
        away = joint[:, ELBOW:HAND] - joint[:, SHOULDER:ELBOW]
        clear = known[:, SHOULDER:HIP].all(1) & (np.abs(away[..., 0]) > 0.15).all(1) & (np.abs(joint[:, HAND:HIP, 0] - joint[:, HIPS:HIPS + 1, 0]) > 0.35).all(1)
        rows = np.arange(len(one))

        def width(at, height, half):
            """How wide what is seen is at a height, metres: all of it, and only what hangs together with the middle."""
            row = np.clip((32 - height / cell).astype(int), 1, 62)
            line = (seen[rows, row - 1] + seen[rows, row] + seen[rows, row + 1]) / 3
            column = np.clip((32 + at / cell).astype(int), half, 63 - half)
            strip = np.stack([line[rows, column + k] for k in range(-half, half + 1)], 1)
            on = strip > 0.15
            to_right = np.cumprod(on[:, half:], 1)
            to_left = np.cumprod(on[:, half::-1], 1)
            joined = (strip[:, half:] * to_right).sum(1) + (strip[:, half::-1] * to_left).sum(1) - strip[:, half] * on[:, half]
            return strip.sum(1) * cell, joined * cell

        made = {}
        hips, chest = joint[:, HIPS], joint[:, CHEST]
        for view, pick, half in (("from before", upright & clear & (turned < 25), 9), ("from the side", upright & (turned > 70) & (turned < 110), 9), ("from behind", upright & (turned > 150), 9)):
            for what, share_down in (("below the armpits", 0.3), ("waist", 0.65), ("hips", 1.0)):
                at = chest + (hips - chest) * share_down
                made[f"{view}: wide at {what}"] = (width(at[:, 0], at[:, 1], half)[1] / size[:, 0])[pick]
            for what, a, b, share_down in (("thigh, a third down", HIP, KNEE, 0.35), ("thigh, two thirds", HIP, KNEE, 0.7), ("knee", KNEE, ANKLE, 0.0), ("calf", KNEE, ANKLE, 0.4), ("shin", KNEE, ANKLE, 0.75)):
                at = joint[:, a:a + 2] * (1 - share_down) + joint[:, b:b + 2] * share_down
                both = width(at[..., 0].mean(1), at[..., 1].mean(1), half)[0]
                made[f"{view}: both legs at {what}"] = (both / size[:, 0])[pick]
        apart = np.abs(joint[:, ANKLE, 0] - joint[:, ANKLE + 1, 0]) / size[:, 0]
        for low, high in ((0.0, 0.15), (0.15, 0.25), (0.25, 0.4)):
            at = joint[:, KNEE:ANKLE].mean(1)
            row = np.clip((32 - at[:, 1] / cell).astype(int), 0, 63)
            column = np.clip((32 + at[:, 0] / cell).astype(int), 3, 60)
            gap = np.stack([seen[rows, row, column + k] for k in range(-2, 3)], 1).min(1) < 0.3
            made[f"a gap between the knees, ankles {low:.2f} to {high:.2f} apart, share"] = gap[upright & (turned < 25) & (apart >= low) & (apart < high)].astype(float).mean(keepdims=True).repeat(20) \
                if np.count_nonzero(upright & (turned < 25) & (apart >= low) & (apart < high)) > 20 else np.zeros(0)
        column, row = np.clip((32 + joint[..., 0] / cell).astype(int), 0, 63), np.clip((32 - joint[..., 1] / cell).astype(int), 0, 63)
        there = seen[rows[:, None], row, column] > 0.5
        before = nearer[rows[:, None], row, column] - joint[..., 2]
        for what, some in (("head", [HEAD]), ("chest", [CHEST]), ("hips", [HIPS]), ("shoulders", [SHOULDER, SHOULDER + 1]), ("elbows", [ELBOW, ELBOW + 1]), ("hands", [HAND, HAND + 1]),
                           ("hip joints", [HIP, HIP + 1]), ("knees", [KNEE, KNEE + 1]), ("ankles", [ANKLE, ANKLE + 1])):
            for view, pick in (("from before", turned < 25), ("from behind", turned > 150)):
                use = (known & there)[:, some] & pick[:, None]
                made[f"{view}: skin before the {what}"] = before[:, some][use]
        # The relief down their middle: how much nearer the skin is than the trunk's as a whole.
        straight = legs & thighs & shins & trunk & known[:, HEAD]

        def skin(x, y):
            """How near the skin is at a place, the middle one of some cells, or nothing."""
            row, column = np.clip((32 - y / cell).astype(int), 0, 63), np.clip((32 + x / cell).astype(int), 1, 62)
            some = np.stack([np.where(seen[rows, row, column + k] > 0.5, nearer[rows, row, column + k], np.nan) for k in (-1, 0, 1)], 1)
            return np.where(np.isfinite(some).any(1), np.nanmedian(np.where(np.isfinite(some).any(1, keepdims=True), some, 0.0), 1), np.nan)

        spots = {"brow": (joint[:, HEAD, 0], joint[:, HEAD, 1] + 0.07), "face or back of the head": (joint[:, HEAD, 0], joint[:, HEAD, 1]),
                 "neck": tuple((0.4 * joint[:, HEAD] + 0.6 * chest)[:, :2].T)}
        for share_down in (0.12, 0.25, 0.4, 0.55, 0.7, 0.85, 1.0, 1.12):
            spots[f"trunk, {100 * share_down:.0f} of 100 down"] = tuple((chest + (hips - chest) * share_down)[:, :2].T)
        level = np.nanmean([skin(*at) for what, at in spots.items() if "trunk" in what and "112" not in what], 0)
        for what, a, b, share_down in (("middle of the thigh", HIP, KNEE, 0.5), ("knee", HIP, KNEE, 1.0), ("middle of the shin", KNEE, ANKLE, 0.5), ("ankle", KNEE, ANKLE, 0.95), ("foot", KNEE, ANKLE, 1.12)):
            for side in (0, 1):
                spots[f"{what}, {'left' if side == 0 else 'right'}"] = tuple((joint[:, a + side] * (1 - share_down) + joint[:, b + side] * share_down)[:, :2].T)
        for view, pick in (("from before", straight & (turned < 25)), ("from behind", straight & (turned > 150))):
            for what, at in spots.items():
                some = (skin(*at) - level)[pick]
                made[f"{view}: nearer than the trunk, {what}"] = some[np.isfinite(some)]
        top = 32 - np.argmax(seen.max(2) > 0.3, 1)
        made["top of the outline above the head's joint"] = (top * cell - joint[:, HEAD, 1])[upright & known[:, HEAD] & (joint[:, HAND:HIP, 1].max(1) < joint[:, CHEST, 1]) & known[:, HAND:HIP].all(1)]
        # On the trunk, from one cell to the next and the one after.
        bend, holes = [], []
        for i in np.flatnonzero(trunk & (turned < 25))[:: max(np.count_nonzero(trunk & (turned < 25)) // 3000, 1)]:
            r = slice(max(int(32 - chest[i, 1] / cell) + 2, 0), max(int(32 - hips[i, 1] / cell), 1))
            c = int(np.clip(32 + chest[i, 0] / cell, 5, 58))
            patch, full = nearer[i, r, c - 4:c + 5], seen[i, r, c - 4:c + 5] > 0.5
            ok = full[:, :-2] & full[:, 1:-1] & full[:, 2:]
            bend.append(np.abs(patch[:, :-2] - 2 * patch[:, 1:-1] + patch[:, 2:])[ok])
            holes.append(np.mean(~full))
        if bend:
            made["how much the trunk's skin bends from cell to cell"] = np.concatenate(bend)
            made["  cells of the trunk without skin, share"] = np.repeat(np.mean(holes), 20)
        for what, of in made.items():
            lines.setdefault(what, []).append(middle_of(of))
    print("cm for somebody of 1.75 m (shares: of 100), at 10, 50 and 90 of 100, and how many: " + " | ".join(os.path.basename(path) for path in paths))
    for what, of in lines.items():
        print(f"{what:62s} " + " | ".join(of))


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "films":
        films(sys.argv[2], sys.argv[3])
    elif len(sys.argv) in (5, 6) and sys.argv[1] == "score":
        score_all(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:] == ["net"])
    elif len(sys.argv) == 6 and sys.argv[1] == "counts":
        counts(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5])
    elif len(sys.argv) > 2 and sys.argv[1] == "level":
        level(sys.argv[2:])
    elif len(sys.argv) == 4 and sys.argv[1] == "samples":
        show_samples(sys.argv[2], sys.argv[3])
    elif len(sys.argv) > 2 and sys.argv[1] == "bodies":
        bodies(sys.argv[2:])
    else:
        sys.exit(__doc__)
