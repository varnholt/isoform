"""Train the optional quad pairing scorer offline. Only regeneration needs NumPy."""

from pathlib import Path
import numpy as np


def patches(rng, n, curved):
    # Two neighbouring quads. Each sample is either a true split of one
    # cell or two triangles on opposite sides of the shared grid line.
    xy = np.array([[-1, 0], [0, 0], [1, 0], [-1, 1], [0, 1], [1, 1]], float)
    p = xy + rng.normal(size=(n, 6, 2)) * rng.uniform(.02, .23, (n, 1, 1))
    x, y = p.transpose(2, 0, 1)
    x *= np.exp(rng.uniform(-.85, .85, (n, 1)))
    x += rng.uniform(-.45, .45, (n, 1)) * y
    if curved:
        r = rng.uniform(3, 10, (n, 1))
        z = r * (1 - np.cos(x/r))
        x = r * np.sin(x/r)
    else:
        z = rng.normal(0, .04, x.shape)
    points = np.stack((x, y, z), axis=2)
    patterns = np.array([[0, 1, 4, 3], [1, 4, 3, 0], [1, 2, 4, 3], [1, 5, 4, 0],
                         [1, 2, 4, 0], [1, 5, 4, 3]])
    which = rng.integers(len(patterns), size=n)
    q = points[np.arange(n)[:, None], patterns[which]]
    edges = np.roll(q, -1, axis=1) - q
    norm = lambda a: np.linalg.norm(a, axis=-1)
    dot = lambda a, b: (a*b).sum(axis=-1)
    lens = norm(edges)
    units = edges/lens[:, :, None]
    prev = np.roll(units, 1, axis=1)
    corners = np.cross(prev, units)
    cos = np.abs(dot(prev, units))
    a = np.cross(edges[:, 0], edges[:, 1])
    b = np.cross(edges[:, 2], edges[:, 3])
    align = dot(a, b)/(norm(a)*norm(b))
    valid = ((dot(corners, (a+b)[:, None]) > 0).all(axis=1)
             & (cos.max(axis=1) < np.cos(np.radians(40)))
             & (align > np.cos(np.radians(25)))
             & (lens.max(axis=1) < 3*lens.min(axis=1)))
    opp = np.abs(lens[:, :2]-lens[:, 2:])/(lens[:, :2]+lens[:, 2:])
    features = np.column_stack((cos.max(axis=1), cos.mean(axis=1),
                                opp.max(axis=1), opp.min(axis=1),
                                lens.min(axis=1)/lens.max(axis=1),
                                norm(q[:, 0]-q[:, 2])/lens.sum(axis=1),
                                norm(q[:, 1]-q[:, 3])/lens.sum(axis=1),
                                np.abs(norm(a)-norm(b))/(norm(a)+norm(b))))
    return features[valid], (which[valid] < 2).astype(float)


def main():
    rng = np.random.default_rng(80)
    x, y = patches(rng, 120000, False)
    test, labels = patches(rng, 30000, True)
    mean, std = x.mean(axis=0), x.std(axis=0)
    x = (x-mean)/std
    w = rng.normal(0, .3, (8, 16))
    b = np.zeros(16)
    v = rng.normal(0, .2, 16)
    bias = 0.
    weights = .5 / np.where(y > 0, y.mean(), 1-y.mean())
    for _ in range(2500):
        i = rng.integers(len(y), size=256)
        h = np.tanh(x[i] @ w + b)
        grad = weights[i] * (1/(1+np.exp(-(h @ v + bias))) - y[i])/len(i)
        dh = grad[:, None] * v * (1-h*h)
        w -= .08 * x[i].T @ dh
        b -= .08 * dh.sum(axis=0)
        v -= .08 * (h.T @ grad)
        bias -= .08 * grad.sum()
    # Fold input normalization into the first layer.
    w /= std[:, None]
    b -= mean @ w
    logits = np.tanh(test @ w + b) @ v + bias
    print("train", len(y), "curved holdout", len(labels))
    for label in (0, 1):
        print("recall", label, ((logits[labels == label] > 0) == label).mean())
    print("reference", test[0], logits[0])
    rows = np.column_stack((w.T, b, v))
    output = Path(__file__).resolve().parents[1] / "src/core/quadweights.h"
    with output.open("w", encoding="utf-8", newline=chr(10)) as f:
        print("// Regenerate with tools/train_quad_pairs.py", "#pragma once",
              "namespace quadweights", "{", "inline constexpr double neurons[16][10] = {", sep=chr(10), file=f)
        for row in rows:
            print("    {" + ", ".join(f"{z:.9g}" for z in row) + "},", file=f)
        print("};", f"inline constexpr double bias = {bias:.9g};", "}", sep=chr(10), file=f)


if __name__ == "__main__":
    main()
