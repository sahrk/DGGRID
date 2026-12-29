#!/usr/bin/env python3
"""
test_overflow_cli.py: dggrid must not give numbers to the cells of grids that have
too many for 64 bits.

usage: test_overflow_cli.py path/to/dggrid
"""

import os
import subprocess
import sys
import tempfile


def check_overflow(dggrid):
    """Cells that cannot be numbered must not be given numbers."""
    problems = []
    with tempfile.TemporaryDirectory() as directory:
        with open(os.path.join(directory, "points.txt"), "w") as f:
            f.write("10.5 20.25\n")
        for topology, aperture, res, ok in [("HEXAGON", 7, 21, True), ("HEXAGON", 7, 22, False),
                    ("HEXAGON", 4, 30, True), ("HEXAGON", 4, 31, False),
                    ("DIAMOND", 4, 31, False), ("TRIANGLE", 4, 30, False)]:
            meta = os.path.join(directory, "transform.meta")
            with open(meta, "w") as f:
                f.write(f"""dggrid_operation TRANSFORM_POINTS
dggs_type CUSTOM
dggs_topology {topology}
dggs_aperture {aperture}
dggs_proj ISEA
dggs_res_spec {res}
input_file_name points.txt
input_address_type GEO
input_delimiter " "
output_file_name out.txt
output_address_type SEQNUM
""")
            status = subprocess.call([dggrid, meta], cwd=directory, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.DEVNULL)
            if (status == 0) != ok:
                problems.append(f"{topology} aperture {aperture} resolution {res}: "
                                f"exit status {status}")
    return problems


def main():
    problems = check_overflow(os.path.abspath(sys.argv[1]))
    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
