#!/usr/bin/env python3
"""
test_clipping.py: generates the cells intersecting polygons all over the globe,
and checks them against the centers of all cells of the grid.

Every cell with its center in the polygon must be generated once, and no cell
may be generated that is further from the polygon than a cell reaches.

usage: test_clipping.py path/to/dggrid
"""

import concurrent.futures
import math
import os
import random
import subprocess
import sys
import tempfile

GRIDS = [("HEXAGON", 3, 5), ("HEXAGON", 4, 4), ("HEXAGON", 7, 3), ("DIAMOND", 4, 4),
         ("TRIANGLE", 4, 3)]
N_POLYGONS = 25


def run(dggrid, directory, name, grid, params):
    topology, aperture, res = grid
    meta = os.path.join(directory, name + ".meta")
    with open(meta, "w") as f:
        f.write(f"""dggrid_operation GENERATE_GRID
dggs_type CUSTOM
dggs_topology {topology}
dggs_aperture {aperture}
dggs_proj ISEA
dggs_res_spec {res}
output_cell_label_type OUTPUT_ADDRESS_TYPE
output_address_type SEQNUM
cell_output_type NONE
point_output_type TEXT
point_output_file_name {name}
precision 10
{params}
""")
    result = subprocess.run([dggrid, meta], cwd=directory, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, universal_newlines=True)
    if result.returncode != 0:
        raise RuntimeError(f"{name}: {result.stdout[-500:]}")
    cells = []
    with open(os.path.join(directory, name + ".txt")) as f:
        for line in f:
            if line.strip() == "END":
                break
            cell, lon, lat = line.replace(",", " ").split()
            cells.append((int(cell), to_vector(float(lon), float(lat))))
    return cells


def to_vector(lon, lat):
    lon, lat = math.radians(lon), math.radians(lat)
    return (math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat))


def angle(a, b):
    return 2.0 * math.asin(min(1.0, math.dist(a, b) / 2.0))


def circle(center, radius, n=180):
    """Longitudes and latitudes on a circle, whose edges are too short for it
    to matter how they are projected."""
    x, y, z = center
    east = (-y, x, 0.0)
    norm = math.hypot(x, y)
    east = (east[0] / norm, east[1] / norm, 0.0)
    north = (-z * east[1], z * east[0], x * east[1] - y * east[0])
    points = []
    for k in range(n):
        a = -2.0 * math.pi * k / n
        v = [math.cos(radius) * c + math.sin(radius) * (math.sin(a) * e + math.cos(a) * m)
             for c, e, m in zip(center, east, north)]
        points.append((math.degrees(math.atan2(v[1], v[0])),
                       math.degrees(math.atan2(v[2], math.hypot(v[0], v[1])))))
    return points


def check_grid(dggrid, grid):
    name = "{}{}_{}".format(*grid)
    rng = random.Random(1)
    problems = []
    with tempfile.TemporaryDirectory() as directory:
        centers = dict(run(dggrid, directory, "all", grid, "clip_subset_type WHOLE_EARTH"))
        reach = 1.5 * math.sqrt(4.0 * math.pi / len(centers))
        for i in range(N_POLYGONS):
            lon = rng.uniform(-180.0, 180.0)
            lat = math.degrees(math.asin(rng.uniform(-1.0, 1.0)))
            # include the poles and the antimeridian
            lon, lat = {0: (10.0, 89.9), 1: (10.0, -89.9), 2: (180.0, 10.0)}.get(i, (lon, lat))
            radius = rng.choice([0.05, 0.3, 1.0])
            center = to_vector(lon, lat)
            points = circle(center, radius)
            with open(os.path.join(directory, "clip.gen"), "w") as f:
                f.write(f"1 {lon:.10f} {lat:.10f}\n")
                for p in points + points[:1]:
                    f.write("{:.10f} {:.10f}\n".format(*p))
                f.write("END\nEND\n")
            cells = [c for c, _ in run(dggrid, directory, "clipped", grid,
                     "clip_subset_type AIGEN\nclip_region_files clip.gen")]

            what = f"{name}, radius {radius} around {lon:.4f},{lat:.4f}"
            if len(cells) != len(set(cells)):
                problems.append(f"{what}: cells are repeated")
            unknown = [c for c in cells if c not in centers]
            if unknown:
                problems.append(f"{what}: cells {unknown[:5]} do not exist")
            distance = {c: angle(v, center) for c, v in centers.items()}
            stray = [c for c in cells if c in centers and distance[c] > radius + reach]
            if stray:
                problems.append(f"{what}: cells {stray[:5]} are far outside")
            missing = [c for c, d in distance.items() if d < radius - 1e-3 and c not in cells]
            if missing:
                problems.append(f"{what}: cells {missing[:5]} are missing")
    return problems


def main():
    dggrid = os.path.abspath(sys.argv[1])
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        jobs = [pool.submit(check_grid, dggrid, grid) for grid in GRIDS]
        problems = [p for job in jobs for p in job.result()]
    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
