# How many samples a second this machine learns from, by how the net is held and by its shape. For choosing; not kept.
import time, torch, sys
sys.path.insert(0, "tools")
import learn
print("threads as a rule", torch.get_num_threads(), torch.__version__)
print(torch.backends.cpu.get_cpu_capability())
shapes = {
    "plain": "16k5s2 32k3s2 48k3 64k3s2 96k3 64k3s2 full256",
    "each": "16k5s2 each3 32k1 each3s2 64k1 each3 64k1 each3 64k1 each3s2 128k1 each3 128k1 each3 128k1 each3s2 64k1 full256",
}
def rate(shape, n, half, last, threads, skips=False, seconds=5):
    torch.set_num_threads(threads)
    net = learn.Net(shape, skips)
    x, extra = torch.rand(n, 3, learn.WIDE, learn.WIDE), torch.rand(n, 8)
    if last:
        net, x = net.to(memory_format=torch.channels_last), x.contiguous(memory_format=torch.channels_last)
    learner = torch.optim.AdamW(net.parameters(), 1e-3, fused=True)
    done, began = 0, None
    while began is None or time.time() - began < seconds:
        with torch.autocast("cpu", torch.bfloat16, enabled=half):
            out = net(x, extra)
        out.float().square().mean().backward()
        learner.step(); learner.zero_grad()
        if began is None:
            began = time.time()
        else:
            done += n
    return done / (time.time() - began)
for name, shape in shapes.items():
    print(name, "%.2f million, %d weights" % (learn.cost(shape)[0] / 1e6, learn.cost(shape)[1]))
    for n, half, last, threads, skips in ((256, 0, 0, 2, 0), (256, 0, 1, 2, 0), (256, 1, 1, 2, 0), (256, 1, 0, 2, 0), (256, 0, 1, 4, 0), (256, 1, 1, 4, 0), (128, 0, 1, 2, 0),
            (512, 0, 1, 2, 0), (256, 0, 1, 2, 1)):
        print("  batch %d %s %s threads %d %s: %.0f a second" % (n, "bfloat16" if half else "float32 ", "planes last " if last else "planes first", threads,
            "skips" if skips else "", rate(shape, n, bool(half), bool(last), threads, bool(skips))), flush=True)
