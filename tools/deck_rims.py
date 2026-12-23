"""Measure visible rim closure and adjacent quad coverage on the sampled Deck shell."""

import argparse
from collections import defaultdict
import heapq
import math
from pathlib import Path

from mesh_quality import angle, cross, read_obj, sub


def features(vertices, faces):
    sides = defaultdict(list)
    for face in faces:
        a, b, c, d = (vertices[face[j]] for j in (0, 1, 2, -1))
        normal = cross(sub(c, a), sub(d, b))
        for i, j in zip(face, face[1:] + face[:1]):
            sides[min(i, j), max(i, j)].append((normal, len(face)))
    edges = []
    for (i, j), pair in sides.items():
        if len(pair) != 2:
            raise ValueError("Expected a closed sampled shell")
        a, b = pair
        if angle(a[0], b[0]) >= 20:
            edges.append((i, j, int(a[1] == 4) + int(b[1] == 4)))
    return edges


def rim(vertices, edges, cx, cy, width, height, radius, bottom, tolerance):
    def distance(x, y, _z):
        a = abs(x - cx) - width + radius
        b = abs(y - cy) - height + radius
        return abs(math.hypot(max(a, 0), max(b, 0)) + min(max(a, b), 0) - radius)

    valid = {i for i, p in enumerate(vertices) if bottom <= p[2] <= 0.6
             and distance(*p) <= tolerance}
    graph, cuts = defaultdict(list), []
    for i, j, supported in edges:
        if i not in valid or j not in valid:
            continue
        a, b = vertices[i], vertices[j]
        if any(distance(*(x + t*(y-x) for x, y in zip(a, b))) > tolerance
               for t in (0.25, 0.5, 0.75)):
            continue
        length = math.dist(a, b)
        both = length if supported == 2 else 0
        either = length if supported else 0
        # A cycle crossing the positive x ray exactly once winds around
        # the opening. A tiny closed face beside the rim does not.
        if (a[1] > cy) != (b[1] > cy) and a[0] + (b[0]-a[0])*(cy-a[1])/(b[1]-a[1]) > cx:
            cuts.append((i, j, length, both, either))
        else:
            graph[i].append((j, length, both, either))
            graph[j].append((i, length, both, either))
    best = None
    for start, end, length, both, either in cuts:
        queue, seen = [(length, start, both, either)], set()
        while queue:
            total, i, support, one = heapq.heappop(queue)
            if i in seen:
                continue
            seen.add(i)
            if i == end:
                if best is None or total < best[0]:
                    best = total, support / total, one / total
                break
            for j, span, paired, any_quad in graph[i]:
                if j not in seen:
                    heapq.heappush(queue, (total + span, j, support + paired, one + any_quad))
    return best


def measure(vertices, faces):
    edges = features(vertices, faces)
    # Project the pockets from library/primitives/steam_deck_shell.glsl into XY.
    # The height window excludes the underside. Use the tightest successful band.
    openings = [('screen', 0, 0, 87.05, 53.5, 4.05, -1.7),
                ('left_pad', -105.85, 0.1, 16.62, 16.62, 3.5, -1.7),
                ('right_pad', 105.85, 0.1, 16.62, 16.62, 3.5, -1.7)]
    for name, x, y in [('A', 0, -8.75), ('B', 8.75, 0), ('X', -8.75, 0), ('Y', 0, 8.75)]:
        openings.append((name, 131.7 + x, 39.6 + y, 4.7, 4.7, 4.7, -3.6))
    for name, *shape in openings:
        for tolerance in (0.35, 0.575, 0.8, 1.15):
            result = rim(vertices, edges, *shape, tolerance)
            if result is not None:
                yield name, tolerance, *result
                break
        else:
            yield name, None, None, None, None


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('obj', type=Path)
    parser.add_argument('--object')
    args = parser.parse_args()
    with args.obj.open(encoding='utf-8') as file:
        for name, tolerance, length, support, one in measure(*read_obj(file, args.object)):
            if tolerance is None:
                print(name, 'no complete path found')
            else:
                print(f'{name:10s} {tolerance:.3f} mm band  {length:.2f} mm loop  {one:.1%} at least one quad  {support:.1%} between quads')
