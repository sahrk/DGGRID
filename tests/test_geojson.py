#!/usr/bin/env python3
"""
test_geojson.py: GeoJSON output must be valid, however many cells there are.

usage: test_geojson.py path/to/dggrid
"""

import json
import os
import subprocess
import sys
import tempfile

PARAMS = """dggrid_operation GENERATE_GRID
dggs_type ISEA3H
dggs_res_spec 2
cell_output_type GEOJSON
cell_output_file_name cells
point_output_type GEOJSON
point_output_file_name points
{}
"""

REGIONS = {
    # a file without any regions
    0: "clip_subset_type AIGEN\nclip_region_files empty.gen",
    1: "clip_subset_type WHOLE_EARTH\noutput_last_seqnum 1",
    92: "clip_subset_type WHOLE_EARTH",
}


def main():
    dggrid = os.path.abspath(sys.argv[1])
    problems = []
    for expected, region in REGIONS.items():
        with tempfile.TemporaryDirectory() as directory:
            with open(os.path.join(directory, "empty.gen"), "w") as f:
                f.write("END\n")
            with open(os.path.join(directory, "test.meta"), "w") as f:
                f.write(PARAMS.format(region))
            result = subprocess.run([dggrid, "test.meta"], cwd=directory, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, universal_newlines=True)
            if result.returncode != 0:
                problems.append(f"{expected} cells: {result.stdout[-300:]}")
                continue
            for name in ("cells.geojson", "points.geojson"):
                with open(os.path.join(directory, name)) as f:
                    text = f.read()
                try:
                    found = len(json.loads(text)["features"])
                except ValueError as e:
                    problems.append(f"{expected} cells: {name} isn't valid JSON: {e}")
                    continue
                if found != expected:
                    problems.append(f"{expected} cells: {name} has {found}")

    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
