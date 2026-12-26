# Whether tools/learn_vary.c moves people and what is true of them alike: their joints must lie as far behind their skin as before. Not kept.
import sys
sys.path.insert(0, "tools")
import time
import numpy as np, torch
import learn
records = learn.Samples([sys.argv[1]]).some(6000)
told = learn.Told(records)
def behind(title, planes, joint, known):
    column = torch.floor(joint[:, :, 0] / learn.CELL + learn.WIDE / 2).long()
    row = torch.floor(learn.WIDE / 2 - joint[:, :, 1] / learn.CELL).long()
    inside = (column >= 0) & (row >= 0) & (column < learn.WIDE) & (row < learn.WIDE)
    place = row.clamp(0, learn.WIDE - 1) * learn.WIDE + column.clamp(0, learn.WIDE - 1)
    flat = planes.reshape(len(planes), 3, -1)
    seen, near = flat[:, 0].gather(1, place) > 0, flat[:, 1].gather(1, place)
    line = "%-9s" % title
    for name, i in (("head", 3), ("chest", 2), ("hips", 0), ("shoulder l", 4), ("knee l", 12), ("knee r", 13), ("ankle r", 15), ("hand l", 8)):
        ok = inside[:, i] & seen[:, i] & (known[:, i] > 0)
        off = (near[:, i] - joint[:, i, 2])[ok]
        line += "  %s %2.0f%% %4.1f (%.1f)" % (name, 100 * ok.float().mean(), 100 * off.median(), 100 * (off.quantile(.84) - off.quantile(.16)) / 2)
    print(line)
print("how often skin is seen before a joint, how far before it, cm, and how much that varies")
behind("as it was", told.planes().contiguous(), told.joint, told.known)
vary = learn.Varied()
began = time.time()
made = vary(records, 5)
print("varied %.0f a second" % (len(records) / (time.time() - began)))
behind("varied", made[0].contiguous(), made[2], made[3])
def show(planes, joint):
    lines = [["9876543210"[int(min(9, max(0, 4.99 - 9 * float(planes[1, r, c]))))] if planes[0, r, c] > 0 else "#" if planes[2, r, c] > .75 else "~" if planes[2, r, c] > .25 else "."
        for c in range(learn.WIDE)] for r in range(learn.WIDE)]
    for i in range(18):
        c, r = int(joint[i, 0] / learn.CELL + learn.WIDE / 2), int(learn.WIDE / 2 - joint[i, 1] / learn.CELL)
        if 0 <= c < learn.WIDE and 0 <= r < learn.WIDE:
            lines[r][c] = chr(ord("A") + i)
    return ["".join(line) for line in lines]
for i in (3, 14, 25, 36):
    print("sample %d: what %d turned %.0f size %.2f extras %s" % (i, records["what"][i], np.degrees(records["turned"][i]), records["size"][i], " ".join("%.2f" % x for x in records["extra"][i])))
    print("  varied: turned %.0f size %.2f extras %s" % (np.degrees(float(made[4][i])), float(made[6][i]), " ".join("%.2f" % x for x in made[1][i])))
    for a, b in list(zip(show(told.planes()[i], told.joint[i]), show(made[0][i], made[2][i])))[::2]:
        print(a + "  " + b)
