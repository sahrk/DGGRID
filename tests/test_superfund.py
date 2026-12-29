#!/usr/bin/env python3
"""
test_superfund.py: checks Superfund grids against the same grids without Superfund
indexes, and that operations which can't give Superfund indexes are refused.

usage: test_superfund.py path/to/dggrid
"""

import os
import subprocess
import sys
import tempfile

GENERIC = """dggs_type CUSTOM
dggs_topology HEXAGON
dggs_proj FULLER
dggs_aperture_type MIXED43
dggs_num_aperture_4_res 2
dggs_res_spec {}
"""
# the resolutions of the generic grid for the first Superfund ones
RESOLUTIONS = [1, 2, 4, 6]

INPUTS = {
    "points.txt": "10.5 20.25 1\n-100.0 45.0 2\n",
    "cells.txt": "2\n3\n162\n",
    # crosses the edges of quads
    "clip.gen": "1 0 0\n-40 -40\n40 -40\n40 40\n-40 40\n-40 -40\nEND\nEND\n",
}

POINT_INPUT = 'input_address_type GEO\ninput_delimiter " "\n'

REFUSED = {
    "TRANSFORM_POINTS": "input_file_name points.txt\noutput_file_name out.txt\n" + POINT_INPUT,
    "BIN_POINT_VALS": "input_files points.txt\noutput_file_name out.txt\n" + POINT_INPUT,
    "BIN_POINT_PRESENCE": "input_files points.txt\noutput_file_name out.txt\n" + POINT_INPUT,
    "GENERATE_GRID_FROM_POINTS": "input_files points.txt\npoint_output_type TEXT\n"
                                 "point_output_file_name out\n" + POINT_INPUT,
    "GENERATE_GRID": "clip_subset_type ADDRESS_FILES\ninput_address_type SEQNUM\n"
                     "clip_region_files cells.txt\npoint_output_type TEXT\n"
                     "point_output_file_name out\n",
}


def run(dggrid, params):
    """Returns the exit status, the log, and the lines of the output."""
    with tempfile.TemporaryDirectory() as directory:
        for name, contents in dict(INPUTS, **{"test.meta": params}).items():
            with open(os.path.join(directory, name), "w") as f:
                f.write(contents)
        result = subprocess.run([dggrid, "test.meta"], cwd=directory, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, universal_newlines=True)
        out = os.path.join(directory, "out.txt")
        lines = []
        if os.path.exists(out):
            with open(out) as f:
                lines = [line.strip() for line in f if line.strip() not in ("", "END")]
        return result.returncode, result.stdout, lines


def generate(dggrid, grid, region):
    status, log, lines = run(dggrid, "dggrid_operation GENERATE_GRID\n" + grid + region +
                             "point_output_type TEXT\npoint_output_file_name out\nprecision 6\n")
    if status != 0:
        raise RuntimeError(log[-500:])
    # avoid -0.0 and -180
    cells = [line.split(",") for line in lines]
    return [(label, (float(lon) % 360.0, float(lat) + 0.0)) for label, lon, lat in cells]


def main():
    dggrid = os.path.abspath(sys.argv[1])
    problems = []

    for region in ("clip_subset_type WHOLE_EARTH\n",
                   "clip_subset_type AIGEN\nclip_region_files clip.gen\n"):
        parents = None
        for res, generic_res in enumerate(RESOLUTIONS):
            what = f"resolution {res}, {region.split()[1]}"
            cells = generate(dggrid, f"dggs_type SUPERFUND\ndggs_res_spec {res}\n", region)
            generic = generate(dggrid, GENERIC.format(generic_res), region)
            labels = {label for label, _ in cells}
            if len(labels) != len(cells):
                problems.append(f"{what}: indexes are repeated")
            if {len(label) for label in labels} != {res + 2}:
                problems.append(f"{what}: indexes have the wrong length")
            if sorted(c for _, c in cells) != sorted(c for _, c in generic):
                problems.append(f"{what}: the cells aren't those of the generic grid")
            if "WHOLE" in region:
                if parents is not None and {label[:-1] for label in labels} != parents:
                    problems.append(f"{what}: indexes don't extend those of the parents")
                parents = labels

    for operation, params in REFUSED.items():
        status, log, _ = run(dggrid, f"dggrid_operation {operation}\ndggs_type SUPERFUND\n"
                             "dggs_res_spec 1\n" + params)
        if status == 0:
            problems.append(f"{operation}: doesn't give Superfund indexes, but isn't refused")
        elif "FATAL ERROR" not in log or "SUPERFUND" not in log:
            problems.append(f"{operation}: exit status {status} without an explanation")

    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
