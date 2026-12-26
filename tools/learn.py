#!/usr/bin/env python3
# Teaches the net that src/glance.c works out: where somebody's joints are, by one depth picture.

import argparse
import copy
import ctypes
import glob
import math
import os
import queue
import re
import struct
import subprocess
import tempfile
import threading
import time

import numpy as np
import torch
import torch.nn.functional as F
from torch import nn

HERE = os.path.dirname(os.path.abspath(__file__))


def number_of(name):
    """A number as src/glance.h has it, so that there is one place to change it."""
    with open(os.path.join(HERE, "../src/glance.h")) as file:
        return int(re.search(r"\b" + name + r" = (\d+)", file.read()).group(1))


WIDE = number_of("GLANCE_WIDE")
CELL = number_of("GLANCE_MM") / 1000 / WIDE
CELLS = WIDE * WIDE
PLANES = number_of("GLANCE_PLANES")
EXTRAS = number_of("GLANCE_EXTRAS")
TURNS = number_of("GLANCE_TURNS")
SIDES = number_of("GLANCE_SIDES")
# src/joints.h's; those of the limbs are the left one's, then the right one's.
NAMES = ["hips", "waist", "chest", "head"] + [name + side for name in ("shoulder", "elbow", "hand", "hip", "knee", "ankle", "toe")
    for side in (" l", " r")]
JOINTS = len(NAMES)
HIPS, WAIST, CHEST, HEAD, SHOULDER, ELBOW, HAND, HIP, KNEE, ANKLE, TOE = 0, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16
MIRRORED = [0, 1, 2, 3] + [i ^ 1 for i in range(4, JOINTS)]
NUMBERS = TURNS + 1 + SIDES * JOINTS * 4
# Which extra is which (GlanceView).
MIDDLE_HIGH, FLOOR_KNOWN, AWAY, LENS_HIGH, TOP, LOW, TOP_CUT, LOW_CUT = range(EXTRAS)

# tools/sample.h's Sample.
SAMPLE = np.dtype([("seen", "u1", CELLS), ("nearer", "i1", CELLS), ("unsaid", "u1", CELLS), ("extra", "<f4", EXTRAS),
    ("joint", "<f4", (JOINTS, 3)), ("known", "<f4", JOINTS), ("turned", "<f4"), ("turned_known", "<f4"), ("size", "<f4"),
    ("source", "<u4"), ("who", "<u4"), ("what", "<u4")])


# What is learnt from ---------------------------------------------------------------------------------------------------


class Samples:
    """Files of samples as one long row of them, left on the disk."""

    def __init__(self, paths):
        self.parts = [np.memmap(path, SAMPLE, "r") for path in paths if os.path.getsize(path) >= SAMPLE.itemsize]
        self.firsts = np.cumsum([0] + [len(part) for part in self.parts])

    def __len__(self):
        return int(self.firsts[-1])

    def take(self, places):
        made = np.empty(len(places), SAMPLE)
        part_of = np.searchsorted(self.firsts, places, "right") - 1
        for part in np.unique(part_of):
            mine = part_of == part
            made[mine] = self.parts[part][places[mine] - self.firsts[part]]
        return made

    def all_of(self, field):
        return np.concatenate([part[field] for part in self.parts])

    def some(self, most):
        """So many, evenly spread."""
        return self.take(np.unique(np.linspace(0, len(self) - 1, min(most, len(self))).astype(np.int64)))


class Told:
    """Some samples: what is looked at, and what is true of them."""

    def __init__(self, records):
        records = np.ascontiguousarray(records)
        raw = torch.from_numpy(records.view(np.uint8).reshape(len(records), SAMPLE.itemsize))
        self.seen = raw[:, :CELLS]
        self.nearer = raw[:, CELLS:2 * CELLS].view(torch.int8)
        self.unsaid = raw[:, 2 * CELLS:3 * CELLS]
        numbers = raw[:, 3 * CELLS:].contiguous().view(torch.float32)
        ends = np.cumsum([EXTRAS, 3 * JOINTS, JOINTS, 1, 1, 1])
        self.extra = numbers[:, :ends[0]]
        self.joint = numbers[:, ends[0]:ends[1]].reshape(-1, JOINTS, 3)
        self.known = numbers[:, ends[1]:ends[2]]
        self.turned, self.turned_known, self.size = numbers[:, ends[2]], numbers[:, ends[3]], numbers[:, ends[4]]
        self.real = torch.from_numpy(records["source"] == 1)

    def planes(self):
        flat = torch.stack([self.seen.float() / 255, self.nearer.float() / 127, self.unsaid.float() / 255], 1)
        return flat.reshape(-1, PLANES, WIDE, WIDE).contiguous(memory_format=torch.channels_last)


class Varied:
    """Samples once more, each a little otherwise: tools/learn_vary.c, built for this machine."""

    NUMBERS = EXTRAS + 4 * JOINTS + 4

    def __init__(self):
        library = os.path.join(tempfile.mkdtemp(), "learn_vary.so")
        subprocess.run(["cc", "-std=gnu17", "-O3", "-march=native", "-fno-math-errno", "-ffinite-math-only", "-fno-signed-zeros",
            "-fno-trapping-math", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-o", library, os.path.join(HERE, "learn_vary.c"), "-lm"],
            check=True)
        self.vary = ctypes.CDLL(library).learn_vary

    def __call__(self, records, seed):
        n = len(records)
        planes = torch.empty(n, WIDE, WIDE, PLANES)
        numbers = torch.empty(n, self.NUMBERS)
        self.vary(ctypes.c_void_p(records.ctypes.data), ctypes.c_uint32(n), ctypes.c_uint32(seed), ctypes.c_void_p(planes.data_ptr()),
            ctypes.c_void_p(numbers.data_ptr()))
        extra, joint, known, rest = numbers.split([EXTRAS, 3 * JOINTS, JOINTS, 4], 1)
        return planes.permute(0, 3, 1, 2), extra, joint.reshape(n, JOINTS, 3), known, *rest.unbind(1)


# The net ---------------------------------------------------------------------------------------------------------------

EVERY, EACH, FULL = 1, 2, 3


class Layer(nn.Module):
    """A convolution or a full layer; then its numbers are brought to a common measure, and what is less than 0 becomes 0. Where as
    many planes come out as went in, those can go round it while it learns, which it learns more easily by."""

    def __init__(self, kind, into, out, size, step, skips):
        super().__init__()
        self.kind, self.into, self.out, self.size, self.step = kind, into, out, size, step
        if kind == FULL:
            self.sum = nn.Linear(into, out, bias=False)
            self.norm = nn.BatchNorm1d(out)
        else:
            self.sum = nn.Conv2d(into, out, size, step, size // 2, groups=into if kind == EACH else 1, bias=False)
            self.norm = nn.BatchNorm2d(out)
        nn.init.kaiming_normal_(self.sum.weight, nonlinearity="relu")
        self.skip = type(self.norm)(out) if skips and into == out and step == 1 and kind != FULL else None

    def forward(self, x):
        made = self.norm(self.sum(x))
        if self.skip is not None:
            made = made + self.skip(x)
        return F.relu(made)

    def folded(self):
        """The weights and what is added at the end that do the same as all of it."""
        gain = self.norm.weight / (self.norm.running_var + self.norm.eps).sqrt()
        weight = self.sum.weight * gain.reshape(-1, *[1] * (self.sum.weight.dim() - 1))
        more = self.norm.bias - self.norm.running_mean * gain
        if self.skip is not None:
            again = self.skip.weight / (self.skip.running_var + self.skip.eps).sqrt()
            i, middle = torch.arange(self.out), self.size // 2
            weight[i, 0 if self.kind == EACH else i, middle, middle] += again
            more = more + self.skip.bias - self.skip.running_mean * again
        return weight, more


class Net(nn.Module):
    """`shape` names its layers: "16k5s2" is a convolution to 16 planes with a kernel of 5 cells in steps of 2, "each3" one of each
    plane by itself with a kernel of 3, "full256" a full layer to 256 numbers. The last one, which says it all, isn't named."""

    def __init__(self, shape, skips=False):
        super().__init__()
        self.shape, self.skips = shape, skips
        looks, thinks = [], []
        planes, wide = PLANES, WIDE
        for word in shape.split():
            full = re.fullmatch(r"full(\d+)", word)
            if full:
                into = planes if thinks else planes * wide * wide + EXTRAS
                planes = int(full.group(1))
                thinks.append(Layer(FULL, into, planes, 1, 1, skips))
                continue
            each = re.fullmatch(r"each(\d)(s2)?", word)
            every = re.fullmatch(r"(\d+)k(\d)(s2)?", word)
            out = planes if each else int(every.group(1))
            size, step = int((each or every).groups()[-2]), 2 if word.endswith("s2") else 1
            looks.append(Layer(EACH if each else EVERY, planes, out, size, step, skips))
            planes, wide = out, wide // step
        self.looks, self.thinks = nn.ModuleList(looks), nn.ModuleList(thinks)
        self.last = nn.Linear(planes, NUMBERS)

    def forward(self, planes, extra):
        x = planes
        for layer in self.looks:
            x = layer(x)
        x = torch.cat([x.permute(0, 2, 3, 1).flatten(1), extra], 1)
        for layer in self.thinks:
            x = layer(x)
        return self.last(x)

    def begin(self, told):
        """Has it say of everybody what is so on average, before it has learnt anything."""
        with torch.no_grad():
            self.last.weight.mul_(0.1)
            counts = side_counts(told.turned) * told.turned_known[:, None]
            counts = counts[:, :, None] * told.known[:, None]
            middle = (counts[..., None] * told.joint[:, None]).sum(0) / counts.sum(0)[..., None].clamp(min=1)
            off = torch.full((SIDES, JOINTS, 1), math.log(0.25))
            self.last.bias.copy_(torch.cat([torch.zeros(TURNS), torch.ones(1), torch.cat([middle, off], 2).flatten()]))


def cost(shape):
    """The multiply-adds and the weights of a net."""
    net, wide, sums, weights = Net(shape), WIDE, 0, 0
    for layer in [*net.looks, *net.thinks]:
        wide = 1 if layer.kind == FULL else wide // layer.step
        many = layer.sum.weight.numel()
        sums += many * wide * wide
        weights += many
    return sums + net.last.weight.numel(), weights + net.last.weight.numel()


def parted(out):
    """What it says: how likely each turn is, before a softmax; the size; and for each side and joint x, y, z and the logarithm of how far
    off."""
    return out[:, :TURNS], out[:, TURNS], out[:, TURNS + 1:].view(-1, SIDES, JOINTS, 4)


# How wrong it is -------------------------------------------------------------------------------------------------------

EDGE_FROM, EDGE_TO = math.radians(55), math.radians(100)


def side_counts(turned):
    """For which of the sides somebody counts who is turned so, 0 to 1: a side is to know those up to a little past the next one."""
    far = turned[:, None] - torch.arange(SIDES) * (2 * math.pi / SIDES)
    far = (torch.remainder(far + math.pi, 2 * math.pi) - math.pi).abs()
    return ((EDGE_TO - far) / (EDGE_TO - EDGE_FROM)).clamp(0, 1)


def turn_shares(turned):
    """Which way they face as shares of the two nearest turns."""
    at = torch.remainder(turned / (2 * math.pi / TURNS), TURNS)
    first = at.floor()
    share = (at - first)[:, None]
    first = first.long() % TURNS
    return F.one_hot(first, TURNS) * (1 - share) + F.one_hot((first + 1) % TURNS, TURNS) * share


def unit(way):
    return way / way.norm(dim=-1, keepdim=True).clamp(min=1e-6)


class Apart(nn.Module):
    """Whoever marked the joints of the real people marked them elsewhere than src/figure.c has them: always as far to the same side, as the
    body itself has it, as far along the bone that leads there, and as much nearer the sensor, wherever that stands (they lie close under the
    skin that it sees). By the joints that a net says of real people when it has seen only drawn ones, that can be found."""

    BONES = [(ELBOW, SHOULDER), (HAND, ELBOW), (KNEE, HIP), (ANKLE, KNEE), (TOE, ANKLE)]

    def __init__(self):
        super().__init__()
        self.middles = nn.Parameter(torch.zeros(4, 3))
        self.pairs = nn.Parameter(torch.zeros(7, 3))
        self.along = nn.Parameter(torch.zeros(len(self.BONES)))
        self.nearer = nn.Parameter(torch.zeros(4 + 7))

    def forward(self, joint, known, turned):
        """How far from ours theirs are, in the room, for people whose joints are theirs. They stand upright, more or less."""
        flip = torch.tensor([-1.0, 1.0, 1.0])
        by_body = torch.cat([self.middles * torch.tensor([0.0, 1.0, 1.0]),
            torch.stack([self.pairs * flip, self.pairs], 1).flatten(0, 1)])
        sin, cos, none = torch.sin(turned), torch.cos(turned), torch.zeros_like(turned)
        body = torch.stack([cos, none, -sin, none, none + 1, none, sin, none, cos], 1).reshape(-1, 3, 3)
        made = by_body @ body
        bones = torch.zeros_like(made)
        for i, (to, start) in enumerate(self.BONES):
            both = (known[:, to:to + 2] * known[:, start:start + 2])[..., None]
            bones[:, to:to + 2] = self.along[i] * unit(joint[:, to:to + 2] - joint[:, start:start + 2]) * both
        nearer = torch.cat([self.nearer[:4], self.nearer[4:].repeat_interleave(2)])[:, None]
        return made + bones + nearer * torch.tensor([0.0, 0.0, 1.0])


# Each joint and the one that it hangs from; thighs and trunk count twice.
BONES = [(to + side, start + side) for to, start in ((KNEE, HIP), (KNEE, HIP), (ANKLE, KNEE), (ELBOW, SHOULDER), (HAND, ELBOW)) for side in (0, 1)] + [
    (CHEST, HIPS), (CHEST, HIPS), (HEAD, CHEST), (HIP + 1, HIP), (SHOULDER + 1, SHOULDER)]


def wrongness(out, batch, apart, even, bones):
    """What is to become as little as can be. For a joint d off that is said to be `off` off: 3 log(off) + 3 d/off, which is least where
    `off` is what d is on average. Divided by `off` alone, the joints that are hard to find would hardly be learnt: `even` 0 is so, at 1
    all count alike. And `bones` for each metre that a joint is elsewhere from the next one than it should be: by how thighs and
    trunk slope an exercise is judged, and two joints that are wrong together don't change that."""
    planes, extra, joint, known, turned, turned_known, size, real = batch
    turn, big, sides = parted(out)
    if real.any():
        joint = joint - apart(joint, known, turned) * real[:, None, None]
    d = ((sides[..., :3] - joint[:, None]).square().sum(-1) + 1e-5).sqrt()
    off = sides[..., 3].clamp(-6, 3)
    counts = side_counts(turned)[:, :, None] * turned_known[:, None, None] * known[:, None]
    weight = torch.exp(even * (off.detach().clamp(-4, 0) - math.log(0.07)))
    joints = (counts * weight * 3 * (off + d * torch.exp(-off))).sum() / counts.sum().clamp(min=1)
    with torch.no_grad():
        plain = (counts * d).sum() / counts.sum().clamp(min=1)
    if bones > 0:
        ends, starts = [bone[0] for bone in BONES], [bone[1] for bone in BONES]
        lies, should = sides[:, :, ends, :3] - sides[:, :, starts, :3], (joint[:, ends] - joint[:, starts])[:, None]
        counts = side_counts(turned)[:, :, None] * (turned_known[:, None] * known[:, ends] * known[:, starts])[:, None]
        joints = joints + bones * (((lies - should).square().sum(-1) + 1e-5).sqrt() * counts).sum() / counts.sum().clamp(min=1)
    facing = -(turn_shares(turned) * F.log_softmax(turn, 1)).sum(1)
    facing = (facing * turned_known).sum() / turned_known.sum().clamp(min=1)
    sized = (size > 0).float()
    bigness = ((big - size).abs() * sized).sum() / sized.sum().clamp(min=1)
    return joints + 0.5 * facing + 2 * bigness, (plain, facing.detach(), bigness.detach())


# Learning --------------------------------------------------------------------------------------------------------------


class Mean:
    """The net's numbers, averaged over the last while: they are better than those of any one moment."""

    def __init__(self, net, slow):
        self.net, self.slow, self.taken = copy.deepcopy(net).eval().requires_grad_(False), slow, 0

    def take(self, net):
        self.taken += 1
        share = max(1 - self.slow, 9 / (10 + self.taken))
        with torch.no_grad():
            torch._foreach_lerp_(list(self.net.parameters()), list(net.parameters()), share)
            ours = [b for b in self.net.buffers() if b.is_floating_point()]
            torch._foreach_lerp_(ours, [b for b in net.buffers() if b.is_floating_point()], share)


class Whole:
    """Learns by steps that go as far in each of the ways that a layer's weights can go together, instead of nearly all in a few of them (Keller
    Jordan and others, "Muon", 2024). As the numbers are brought to a common measure after each layer, how large its weights are is nothing
    to it, and so they are held at one size."""

    def __init__(self, weights, keep=0.9):
        self.weights, self.keep, self.kept = weights, keep, [torch.zeros_like(weight) for weight in weights]

    @staticmethod
    def evened(way):
        """The matrix next to it whose ways are all as long, by five rounds that come near it, all of them made on the small square of it."""
        way = way / way.norm().clamp(min=1e-12)
        square, by, one = way @ way.T, torch.eye(len(way)), torch.eye(len(way))
        for _ in range(5):
            more = 3.4445 * one + (2.0315 * square - 4.7750 * one) @ square
            by, square = more @ by, more @ square @ more
        return by @ way

    @torch.no_grad()
    def step(self, rate):
        for weight, kept in zip(self.weights, self.kept):
            kept.mul_(self.keep).add_(weight.grad)
            way = self.evened((weight.grad + self.keep * kept).flatten(1))
            weight.mul_(math.sqrt(len(weight)) / weight.norm())
            weight.sub_(way.view_as(weight) * rate)


def often(real):
    """How often each real sample is to be shown, added up from the first to the last: nine of ten of them face the sensor, so the others come
    more often than they are."""
    turned = np.degrees(np.abs(real.all_of("turned")))
    shares = np.select([turned < 30, turned < 60, turned < 120], [0.78, 0.09, 0.05], 0.08)
    for share in np.unique(shares):
        shares[shares == share] = share / np.count_nonzero(shares == share)
    return np.cumsum(shares) / shares.sum()


def batches(drawn, real, share, n, stop, ready, seed):
    """Fills `ready` with batches of n, `share` of each real."""
    throw, vary = np.random.default_rng(seed), Varied()
    # Those that lie together on the disk come together, a few at a time; they have nothing to do with each other.
    run = 8
    shown = often(real) if real else None
    while not stop.is_set():
        reals = int(round(n * share)) if real else 0
        firsts = throw.integers(0, max(1, len(drawn) - run), (n - reals + run - 1) // run)
        records = [drawn.take((firsts[:, None] + np.arange(run)).reshape(-1)[:n - reals] % len(drawn))]
        if reals:
            records.append(real.take(np.searchsorted(shown, throw.random(reals)).clip(0, len(real) - 1)))
        batch = vary(np.concatenate(records), int(throw.integers(1 << 32)))
        while not stop.is_set():
            try:
                ready.put(batch, timeout=1)
                break
            except queue.Full:
                pass


def teach(net, apart, drawn, real, args, watch):
    """Has the net learn from so many pictures, or for so many minutes if that is less, and returns the mean of it. A long run can be done in
    parts: each stops after `until` million and leaves a state, from which the next one goes on."""
    mean = Mean(net, args.slow)
    layers = [*net.looks, *net.thinks]
    whole = Whole([layer.sum.weight for layer in layers if args.whole and (layer.kind != FULL or not args.looks_only)])
    theirs = {id(weight) for weight in whole.weights}
    still = [p for p in net.parameters() if p.dim() == 1]
    pulled = [p for p in net.parameters() if p.dim() > 1 and id(p) not in theirs]
    learner = torch.optim.AdamW([{"params": pulled, "weight_decay": args.decay}, {"params": still, "weight_decay": 0.0},
        {"params": list(apart.parameters()), "weight_decay": 0.0}], lr=args.rate, fused=True)
    step, usual = 0, None
    if args.go_on:
        state = torch.load(args.go_on, weights_only=True)
        net.load_state_dict(state["now"])
        mean.net.load_state_dict(state["net"])
        learner.load_state_dict(state["learner"])
        whole.kept = state["whole"]
        step, usual = state["step"], state["usual"]
        mean.taken = step
    stop, ready = threading.Event(), queue.Queue(8)
    helper = threading.Thread(target=batches, args=(drawn, real, args.real_share, args.batch, stop, ready, args.seed + step), daemon=True)
    helper.start()
    began, told_at, sums = time.time(), time.time(), np.zeros(4)
    watched = int(step * args.batch / (1e6 * args.pictures) * args.looks)
    waited, stepped = 0.0, 0
    while True:
        done = max((time.time() - began) / (60 * args.minutes), step * args.batch / (1e6 * args.pictures))
        if done >= 1 or step * args.batch >= 1e6 * args.until:
            break
        share = min(1, (step + 1) / 400) * (0.5 + 0.5 * math.cos(math.pi * done))
        rate = args.rate * share
        for group in learner.param_groups:
            group["lr"] = rate
        asked = time.time()
        batch = ready.get(timeout=300)
        waited += time.time() - asked
        with torch.autocast("cpu", torch.bfloat16, enabled=args.half):
            out = net(batch[0], batch[1])
        loss, parts = wrongness(out.float(), batch, apart, args.even, args.bones)
        net.zero_grad()
        apart.zero_grad()
        loss.backward()
        norm = float(nn.utils.clip_grad_norm_(net.parameters(), 3 * usual if usual else 1e3))
        if math.isfinite(norm):
            usual = norm if usual is None else usual + 0.02 * (min(norm, 3 * usual) - usual)
            learner.step()
            whole.step(args.whole * share)
            mean.take(net)
        step += 1
        stepped += 1
        sums += [float(part) for part in (loss.detach(), *parts)]
        if time.time() - told_at > 60:
            passed = time.time() - told_at
            print("%5.1f min %7d steps %5.0f/s (%2.0f%% waiting) loss %6.3f joints %5.2f cm facing %.3f size %.3f rate %.5f" % (
                (time.time() - began) / 60, step, stepped * args.batch / passed, 100 * waited / passed, sums[0] / stepped,
                100 * sums[1] / stepped, sums[2] / stepped, sums[3] / stepped, rate), flush=True)
            told_at, stepped, waited, sums = time.time(), 0, 0.0, np.zeros(4)
        if done * args.looks > watched + 1:
            watched += 1
            away = time.time()
            watch(mean.net, step)
            told_at += time.time() - away
    stop.set()
    helper.join()
    print("learnt from %d pictures in %d steps" % (step * args.batch, step))
    if args.until < args.pictures:
        torch.save({"shape": net.shape, "skips": net.skips, "net": mean.net.state_dict(), "apart": apart.state_dict(), "now": net.state_dict(),
            "learner": learner.state_dict(), "whole": whole.kept, "step": step, "usual": usual}, os.path.join(args.to, "state.pt"))
    return mean.net


# The net as data/glance.bin has it ---------------------------------------------------------------------------------------


class Folded:
    """The layers alone: weights, and what is added at the end."""

    def __init__(self, layers):
        self.layers = layers

    @staticmethod
    def of(net):
        layers, wide = [], WIDE
        with torch.no_grad():
            for layer in [*net.looks, *net.thinks]:
                weight, more = layer.folded()
                out_wide = 1 if layer.kind == FULL else wide // layer.step
                layers.append([layer.kind, layer.size, layer.step, 1, layer.into, layer.out, 1 if layer.kind == FULL else wide, out_wide,
                    weight.detach().clone(), more.detach().clone()])
                wide = out_wide
            layers.append([FULL, 1, 1, 0, net.last.in_features, NUMBERS, 1, 1, net.last.weight.clone(), net.last.bias.clone()])
        return Folded(layers)

    def __call__(self, planes, extra, watch=None):
        x, full = planes, False
        for kind, size, step, after, into, out, _, _, weight, more in self.layers:
            if kind == FULL:
                if not full:
                    x, full = torch.cat([x.permute(0, 2, 3, 1).flatten(1), extra], 1), True
                x = F.linear(x, weight, more)
            else:
                x = F.conv2d(x, weight, more, step, size // 2, 1, into if kind == EACH else 1)
            if after:
                x = F.relu(x)
            if watch is not None:
                watch.append(x)
        return x

    def rounded(self):
        """With weights of 8 bits: each is a whole number of its plane's steps."""
        layers = []
        for layer in self.layers:
            weight = layer[8]
            flat = weight.reshape(len(weight), -1)
            worth = flat.abs().max(1).values.clamp(min=1e-9) / 127
            steps = torch.round(flat / worth[:, None]).clamp(-127, 127)
            layers.append([*layer[:8], (steps * worth[:, None]).reshape(weight.shape), layer[9], worth, steps.to(torch.int8)])
        made = Folded([layer[:10] for layer in layers])
        made.worth, made.steps = [layer[10] for layer in layers], [layer[11] for layer in layers]
        return made

    def write(self, path):
        """Of a rounded one; how it is laid out says the comment at the top."""
        body = b""
        for layer, worth, steps in zip(self.layers, self.worth, self.steps):
            kind, size, step, after, into, out, wide, out_wide, weight, more = layer
            whole = steps.reshape(weight.shape)
            whole = whole.permute(0, 2, 3, 1) if kind == EVERY else whole
            whole = whole.contiguous().numpy().tobytes()
            body += struct.pack(">BBBBHHHH", kind, size, step, after, into, out, wide, out_wide)
            body += worth.numpy().astype(">f4").tobytes() + more.numpy().astype(">f4").tobytes()
            body += whole + bytes(-len(whole) % 4)
        with open(path, "wb") as file:
            file.write(b"GLN1" + struct.pack(">II", 12 + len(body), len(self.layers)) + body)

    @staticmethod
    def read(path):
        """The other way round, by the file alone."""
        with open(path, "rb") as file:
            data = file.read()
        whole, count = struct.unpack(">II", data[4:12])
        assert data[:4] == b"GLN1" and whole == len(data)
        layers, at = [], 12
        for _ in range(count):
            kind, size, step, after, into, out, wide, out_wide = struct.unpack(">BBBBHHHH", data[at:at + 12])
            at += 12
            numbers = np.frombuffer(data, ">f4", 2 * out, at).astype(np.float32)
            at += 8 * out
            many = out * (into if kind != EACH else 1) * size * size
            weight = torch.from_numpy(np.frombuffer(data, np.int8, many, at).astype(np.float32))
            at += many + -many % 4
            weight = {EVERY: lambda w: w.view(out, size, size, into).permute(0, 3, 1, 2), EACH: lambda w: w.view(out, 1, size, size),
                FULL: lambda w: w.view(out, into)}[kind](weight)
            worth = torch.from_numpy(numbers[:out]).reshape(-1, *[1] * (weight.dim() - 1))
            layers.append([kind, size, step, after, into, out, wide, out_wide, weight * worth, torch.from_numpy(numbers[out:])])
        assert at == len(data)
        return Folded(layers)


# How good it is --------------------------------------------------------------------------------------------------------


def say(net, records, n=256):
    """What a net says of some samples, as numbers."""
    made = []
    with torch.no_grad():
        for first in range(0, len(records), n):
            told = Told(records[first:first + n])
            made.append(net(told.planes(), told.extra).numpy())
    return np.concatenate(made)


class Said:
    """What it says, read as the app reads it, beside what is true."""

    def __init__(self, out, records, apart=None, turned=None):
        turn = np.exp(out[:, :TURNS] - out[:, :TURNS].max(1, keepdims=True))
        self.turn = turn / turn.sum(1, keepdims=True)
        self.size = out[:, TURNS]
        self.sides = out[:, TURNS + 1:].reshape(-1, SIDES, JOINTS, 4)
        self.records = records
        best = self.turn.argmax(1)
        near = (best[:, None] + np.array([-1, 0, 1])) % TURNS
        shares = np.take_along_axis(self.turn, near, 1)
        angles = near * 2 * np.pi / TURNS
        self.turned = np.arctan2((shares * np.sin(angles)).sum(1), (shares * np.cos(angles)).sum(1))
        joint, off = self.facing(self.turned if turned is None else turned)
        self.off = off
        true = records["joint"].astype(np.float32)
        if apart is not None:
            with torch.no_grad():
                true = true - apart(*(torch.from_numpy(records[field].copy()) for field in ("joint", "known", "turned"))).numpy()
        self.true, self.joint = true, joint
        self.d = np.linalg.norm(joint - true, axis=2)
        self.known = records["known"] > 0.5
        self.wrong_turn = np.abs(np.remainder(self.turned - records["turned"] + np.pi, 2 * np.pi) - np.pi)

    def facing(self, turned):
        """The joints of somebody who faces that way: those of the two sides next to it, the nearer the more."""
        at = np.remainder(turned / (2 * np.pi / SIDES), SIDES)
        first = np.floor(at).astype(int) % SIDES
        share = (at - np.floor(at))[:, None, None]
        rows = np.arange(len(turned))
        both = self.sides[rows, first] * (1 - share) + self.sides[rows, (first + 1) % SIDES] * share
        return both[..., :3], np.exp(both[..., 3])


def groups_of(records):
    """Who is seen from before, from the side and from behind on their feet, and who is on the mat."""
    joint, size = records["joint"], np.where(records["size"] > 0, records["size"], 1)
    hips = joint[:, [HIP, HIP + 1]].mean(1)
    up = joint[:, [SHOULDER, SHOULDER + 1]].mean(1) - hips
    level = up[:, 1] < 0.6 * np.linalg.norm(up, axis=1)
    low = (records["extra"][:, FLOOR_KNOWN] > 0.5) & (hips[:, 1] + records["extra"][:, MIDDLE_HIGH] < 0.62 * size)
    mat = level & low
    turned = np.degrees(np.abs(records["turned"]))
    knows = records["turned_known"] > 0.5
    return {"before": ~mat & knows & (turned < 45), "side": ~mat & knows & (turned >= 45) & (turned <= 135),
        "behind": ~mat & knows & (turned > 135), "mat": mat, "all": np.ones(len(records), bool)}


PAIRS = [("hips", [HIPS]), ("waist", [WAIST]), ("chest", [CHEST]), ("head", [HEAD])] + [(name, [first, first + 1]) for name, first in
    (("shoulders", SHOULDER), ("elbows", ELBOW), ("hands", HAND), ("hip joints", HIP), ("knees", KNEE), ("ankles", ANKLE), ("toes", TOE))] + [
    ("all", list(range(JOINTS)))]


def in_sight(records):
    """Which joints lie where the sensor saw something: neither out of its picture nor of what the net is shown."""
    column = np.floor(records["joint"][..., 0] / CELL + WIDE / 2).astype(int)
    row = np.floor(WIDE / 2 - records["joint"][..., 1] / CELL).astype(int)
    inside = (column >= 0) & (row >= 0) & (column < WIDE) & (row < WIDE)
    cell = row.clip(0, WIDE - 1) * WIDE + column.clip(0, WIDE - 1)
    return inside & (np.take_along_axis(records["unsaid"], cell, 1) < 200)


def table(said, title):
    """For each joint: the mean cm it is off, and the shares within 5 and 10 cm."""
    groups = groups_of(said.records)
    print("\n%s: mean cm | %% within 5 cm | %% within 10 cm" % title)
    print("%-11s" % "" + "".join("%20s" % ("%s (%d)" % (name, who.sum())) for name, who in groups.items()))
    sight, every = in_sight(said.records), list(range(JOINTS))
    for name, joints, which in [(name, joints, said.known) for name, joints in PAIRS] + [("in sight", every, said.known & sight),
            ("out of it", every, said.known & ~sight)]:
        line = "%-11s" % name
        for who in groups.values():
            d = said.d[who][:, joints][which[who][:, joints]]
            line += "%20s" % ("%5.1f |%4.0f |%4.0f" % (100 * d.mean(), 100 * (d < 0.05).mean(), 100 * (d < 0.10).mean()) if len(d) else "-")
        print(line)


def facing_table(said, title):
    line = "%s: faces within 30 and 45 degrees, and the wrong way round (over 135):" % title
    for name, who in groups_of(said.records).items():
        who = who & (said.records["turned_known"] > 0.5)
        wrong = np.degrees(said.wrong_turn[who])
        if len(wrong):
            line += "  %s %.1f %.1f %.1f" % (name, 100 * (wrong < 30).mean(), 100 * (wrong < 45).mean(), 100 * (wrong > 135).mean())
    print(line)


def honest_table(said, title):
    line = "%s: said to be so many cm off, and are:" % title
    off, d = said.off[said.known], said.d[said.known]
    for low, high in ((0, 2.5), (2.5, 4), (4, 7), (7, 14), (14, 28), (28, 999)):
        some = (off >= low / 100) & (off < high / 100)
        if some.sum() > 20:
            line += "  %.1f: %.1f (%.0f%%)" % (100 * off[some].mean(), 100 * d[some].mean(), 100 * some.mean())
    print(line)


def bends(joint):
    """What an exercise is judged by: how high the hips are, metres; how each thigh slopes, 0 hanging and 90 level; and how far the trunk
    leans, degrees."""
    thigh = joint[:, [KNEE, KNEE + 1]] - joint[:, [HIP, HIP + 1]]
    slope = np.degrees(np.arccos(np.clip(-thigh[..., 1] / np.linalg.norm(thigh, axis=2).clip(1e-6), -1, 1)))
    trunk = joint[:, CHEST] - joint[:, HIPS]
    lean = np.degrees(np.arccos(np.clip(trunk[:, 1] / np.linalg.norm(trunk, axis=1).clip(1e-6), -1, 1)))
    return joint[:, HIPS, 1], slope, lean


def bends_table(said, title):
    high, slope, lean = bends(said.joint)
    true_high, true_slope, true_lean = bends(said.true)
    deep = true_slope.mean(1)
    cut = said.records["extra"][:, LOW_CUT] > 0.5
    print("\n%s: off by, mean and what 19 of 20 stay within: hips' height cm | each thigh's slope | trunk's lean, degrees" % title)
    for name, who in (("standing, thighs under 20", deep < 20), ("20 to 50", (deep >= 20) & (deep < 50)), ("50 to 80", (deep >= 50) & (deep < 80)),
            ("80 and more", deep >= 80), ("feet in the picture", ~cut), ("feet out of it", cut), ("all", deep > -1)):
        if who.sum() < 5:
            continue
        parts = [100 * np.abs(high - true_high)[who], np.abs(slope - true_slope)[who].reshape(-1), np.abs(lean - true_lean)[who]]
        aslant = (slope - true_slope)[who].mean()
        print("%-26s (%5d)" % (name, who.sum()) + "".join("  %5.1f %5.1f" % (part.mean(), np.percentile(part, 95)) for part in parts) +
            "   thighs said to slope by %+.1f more" % aslant +
            "; hip joints %+.1f cm up, %+.1f nearer, knees %+.1f, %+.1f" % tuple(100 * (said.joint - said.true)[who][:, [first, first + 1]].mean((0, 1))[axis]
                for first in (HIP, KNEE) for axis in (1, 2)))


def summary(said):
    d = said.d[said.known]
    knows = said.records["turned_known"] > 0.5
    return "%.2f cm, %.1f%% within 5, %.1f%% within 10, faces %.1f%% within 45" % (100 * d.mean(), 100 * (d < 0.05).mean(),
        100 * (d < 0.10).mean(), 100 * (said.wrong_turn[knows] < np.pi / 4).mean())


def fit_apart(net, real):
    """The marks' differences for a net that has never seen a real person: those that its own joints lie nearest with."""
    throw = np.random.default_rng(1)
    apart, records = Apart(), real.take(np.searchsorted(often(real), throw.random(6000)).clip(0, len(real) - 1))
    said = Said(say(net, records), records, None, records["turned"])
    ours, theirs = torch.from_numpy(said.joint), torch.from_numpy(records["joint"].copy())
    known, turned = torch.from_numpy(records["known"].copy()), torch.from_numpy(records["turned"].copy())
    learner = torch.optim.Adam(apart.parameters(), 0.004)
    for _ in range(400):
        d = ((ours + apart(theirs, known, turned) - theirs).square().sum(-1) + 1e-5).sqrt()
        learner.zero_grad()
        (d * known).sum().div(known.sum()).backward()
        learner.step()
    return apart


# All of it -------------------------------------------------------------------------------------------------------------


def files(patterns):
    return sorted(path for pattern in patterns or [] for path in glob.glob(pattern))


def named(words, most=12000):
    """Samples to look at, by the names that they are given."""
    pairs = [word.split("=", 1) for word in words or []]
    return {name: Samples(files([pattern])).some(most) for name, pattern in pairs if files([pattern])}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--drawn", nargs="*", help="files of drawn samples to learn from")
    parser.add_argument("--kept", nargs="*", help="others, to see on the way and in the end how good it has become: drawn=<files> real=<files>, and any other "
        "name for drawn ones of whom the bends of thighs and trunk are to be told")
    parser.add_argument("--test", nargs="*", help="and those that are looked at only in the end")
    parser.add_argument("--real", nargs="*", help="files of real samples")
    parser.add_argument("--from", dest="start", help="a net to go on from")
    parser.add_argument("--marks", help="a net that has seen only drawn people: where the real ones' marks lie is taken from it, and held")
    parser.add_argument("--shape", default="16k5s2 32k3s2 48k3 64k3s2 96k3 64k3s2 full256")
    parser.add_argument("--skips", action="store_true")
    parser.add_argument("--minutes", type=float, default=300, help="at most")
    parser.add_argument("--pictures", type=float, default=4, help="to learn from, millions, each counted as often as it is seen")
    parser.add_argument("--until", type=float, default=1e9, help="stop after so many millions, and leave a state")
    parser.add_argument("--go-on", help="such a state, to go on from")
    parser.add_argument("--looks", type=int, default=5, help="how often to see how good it is on the way")
    parser.add_argument("--batch", type=int, default=128)
    parser.add_argument("--rate", type=float, default=2e-3)
    parser.add_argument("--whole", type=float, default=0, help="learn the layers by Whole, at this rate")
    parser.add_argument("--looks-only", action="store_true", help="and only the convolutions")
    parser.add_argument("--decay", type=float, default=0.02)
    parser.add_argument("--slow", type=float, default=0.999)
    parser.add_argument("--even", type=float, default=0.5)
    parser.add_argument("--bones", type=float, default=0)
    parser.add_argument("--real-share", type=float, default=0.3)
    parser.add_argument("--threads", type=int, default=0)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--to", default="out")
    args = parser.parse_args()
    with open("/proc/cpuinfo") as file:
        # Only a processor with instructions for whole tables of them multiplies numbers of 16 bits quickly.
        args.half = "amx_bf16" in file.read()
    if args.threads:
        torch.set_num_threads(args.threads)
    torch.manual_seed(args.seed)
    os.makedirs(args.to, exist_ok=True)

    drawn = Samples(files(args.drawn)) if files(args.drawn) else None
    real = Samples(files(args.real)) if files(args.real) else None
    kept = named(args.kept)

    if args.start or args.go_on:
        told = torch.load(args.start or args.go_on, weights_only=True)
        net, apart = Net(told["shape"], told["skips"]), Apart()
        net.load_state_dict(told["net"])
        apart.load_state_dict(told["apart"], strict=False)
    else:
        net, apart = Net(args.shape, args.skips), Apart()
        net.begin(Told(drawn.some(20000)))
    if args.marks:
        apart.load_state_dict(torch.load(args.marks, weights_only=True)["apart"])
        apart.requires_grad_(False)
    net = net.to(memory_format=torch.channels_last)
    sums, weights = cost(net.shape)
    print("%s%s: %.2f million multiply-adds, %d weights" % (net.shape, " (skips)" if net.skips else "", sums / 1e6, weights))
    print("drawn %d, real %d, kept %s; %d threads" % (len(drawn or []), len(real or []), {name: len(some) for name, some in kept.items()},
        torch.get_num_threads()), flush=True)

    def watch(net, step):
        net.eval()
        for name, records in kept.items():
            some = records[::max(1, len(records) // 3000)]
            print("  after %d steps, %s: %s" % (step, name, summary(Said(say(net, some), some, apart if name == "real" else None))), flush=True)

    if args.pictures > 0:
        net = teach(net, apart, drawn, real if args.real_share > 0 else None, args, watch)
    net.eval()
    if real and args.real_share == 0:
        apart = fit_apart(net, real)
    if args.pictures > 0 or args.real_share == 0:
        torch.save({"shape": net.shape, "skips": net.skips, "net": net.state_dict(), "apart": apart.state_dict()},
            os.path.join(args.to, "net.pt"))
    folded = Folded.of(net)
    rounded = folded.rounded()
    path = os.path.join(args.to, "glance.bin")
    rounded.write(path)
    again = Folded.read(path)
    print("glance.bin: %d bytes" % os.path.getsize(path))

    for name, records in [*kept.items(), *named(args.test).items()]:
        whose = apart if name.startswith("real") else None
        exact, plain, eights = say(net, records), say(folded, records), say(again, records)
        said = Said(eights, records, whose)
        print("\n== %s: %s" % (name, summary(said)))
        print("folded it says the same but for %.5f; before rounding: %s" % (np.abs(exact - plain).max(), summary(Said(plain, records, whose))))
        if whose is None and name != "drawn":
            bends_table(said, name)
        table(said, name)
        facing_table(said, name)
        honest_table(said, name)
        print("told which way they face: %s" % summary(Said(eights, records, whose, records["turned"])))
        if whose is not None:
            print("held to their marks as they are: %s" % summary(Said(eights, records)))
        size = records["size"] > 0
        if size.any():
            print("size off by %.3f" % np.abs(said.size - records["size"])[size].mean())
    if real is not None:
        print("\ntheir marks from our joints, cm to the right side (for the right one), up, to the front as the body has it; to the sensor; and along the bone")
        for i, name in enumerate(["hips", "waist", "chest", "head", "shoulder", "elbow", "hand", "hip", "knee", "ankle", "toe"]):
            way = (apart.middles[i] if i < 4 else apart.pairs[i - 4]).detach().numpy() * 100
            along = {5: 0, 6: 1, 8: 2, 9: 3, 10: 4}.get(i)
            print("  %-9s %5.1f %5.1f %5.1f %5.1f" % (name, *way, 100 * float(apart.nearer[i])) + ("  %5.1f" % (100 * float(apart.along[along])) if along is not None else ""))
    if "drawn" in kept:
        write_tries(again, kept["drawn"], os.path.join(args.to, "glance_tries.bin"))
        busy_table(again, kept["drawn"])


def write_tries(net, records, path, many=20):
    """Drawn people, as many of each group, and what the rounded net says of each, for tests/glance_test.c."""
    groups = [np.flatnonzero(who) for name, who in groups_of(records).items() if name != "all"]
    chosen = [group[i] for i in range(many // len(groups) + 1) for group in groups if i < len(group)][:many]
    some = records[np.array(chosen)]
    said = say(net, some, 1)
    with open(path, "wb") as file:
        for record, numbers in zip(some, said):
            file.write(record.tobytes() + numbers.astype("<f4").tobytes())
    print("\n%s: %d bytes" % (os.path.basename(path), os.path.getsize(path)))


def busy_table(net, records):
    """What comes out of each layer, and how many multiply-adds are left once those are skipped into which a 0 goes, as the console does."""
    told, watch = Told(records[:512]), []
    with torch.no_grad():
        net(told.planes(), told.extra, watch)
    shares = [100 * float((x != 0).float().mean()) for x in [told.planes(), *watch[:-1]]]
    sums = [layer[8].numel() * layer[7] ** 2 for layer in net.layers]
    print("The greatest number that comes out of each layer: %s" % " ".join("%.1f" % float(x.abs().max()) for x in watch))
    print("Of 100 numbers that go into each layer aren't 0: %s; so %.2f of %.2f million multiply-adds are left" % (
        " ".join("%.0f" % share for share in shares), sum(share / 100 * some for share, some in zip(shares, sums)) / 1e6, sum(sums) / 1e6))


if __name__ == "__main__":
    main()
