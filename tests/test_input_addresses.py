#!/usr/bin/env python3
"""
test_input_addresses.py: addresses which don't exist must be refused, while
every address that dggrid writes must be accepted.

usage: test_input_addresses.py path/to/dggrid
"""

import os
import subprocess
import sys
import tempfile

PARAMS = """dggrid_operation TRANSFORM_POINTS
dggs_type {}
dggs_res_spec {}
input_file_name in.txt
input_address_type {}
input_delimiter " "
output_file_name out.txt
output_address_type {}
output_delimiter " "
precision 12
"""

# addresses, and whether they exist in ISEA3H at resolution 3, where only those
# (i, j) whose sum is a multiple of 3 are cells
ADDRESSES = [
    ("PROJTRI", "0 0.5 0.3", True), ("PROJTRI", "19 0.5 0.3", True),
    ("PROJTRI", "20 0.5 0.3", False), ("PROJTRI", "-1 0.5 0.3", False),
    ("PROJTRI", "1000000000 0.5 0.3", False),
    ("Q2DD", "1 0.5 0.3", True), ("Q2DD", "12 0.5 0.3", False),
    ("Q2DD", "-1 0.5 0.3", False), ("Q2DD", "1000000000 0.5 0.3", False),
    ("Q2DI", "0 0 0", True), ("Q2DI", "11 0 0", True), ("Q2DI", "3 1 2", True),
    ("Q2DI", "0 1 1", False), ("Q2DI", "11 1 2", False), ("Q2DI", "12 0 0", False),
    ("Q2DI", "3 1 0", False), ("Q2DI", "3 -1 1", False), ("Q2DI", "3 500 500", False),
    ("Q2DI", "1000000000 0 0", False),
    ("GEO", "45 90", True), ("GEO", "45 -90", True), ("GEO", "400 20", True),
    ("GEO", "45 140", False), ("GEO", "45 -90.5", False),
    ("SEQNUM", "272", True), ("SEQNUM", "273", False), ("SEQNUM", "0", False),
]

GRIDS = [("ISEA3H", 3, 272), ("ISEA3H", 4, 812), ("ISEA4H", 2, 162), ("ISEA7H", 2, 492),
         ("ISEA4D", 2, 160), ("ISEA4T", 2, 320), ("FULLER3H", 3, 272)]


def transform(dggrid, grid, res, from_type, to_type, lines):
    """The output lines, or None if refused; crashes are errors"""
    with tempfile.TemporaryDirectory() as directory:
        with open(os.path.join(directory, "test.meta"), "w") as f:
            f.write(PARAMS.format(grid, res, from_type, to_type))
        with open(os.path.join(directory, "in.txt"), "w") as f:
            f.writelines(line + "\n" for line in lines)
        result = subprocess.run([dggrid, "test.meta"], cwd=directory, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, universal_newlines=True)
        if result.returncode == 0:
            with open(os.path.join(directory, "out.txt")) as f:
                return f.read().splitlines()
        if "FATAL ERROR" not in result.stdout:
            raise RuntimeError(f"crashed with code {result.returncode}")
        return None


def main():
    dggrid = os.path.abspath(sys.argv[1])
    problems = []

    for address_type, address, exists in ADDRESSES:
        try:
            accepted = transform(dggrid, "ISEA3H", 3, address_type, "GEO", [address]) is not None
        except RuntimeError as e:
            problems.append(f"{address_type} {address}: {e}")
            continue
        if accepted != exists:
            problems.append(f"{address_type} {address}: {'accepted' if accepted else 'refused'}")

    for grid, res, cells in GRIDS:
        ids = [str(i) for i in range(1, cells + 1)]
        for address_type in ("Q2DI", "Q2DD", "PROJTRI", "GEO"):
            what = f"{grid} at resolution {res} via {address_type}"
            addresses = transform(dggrid, grid, res, "SEQNUM", address_type, ids)
            back = addresses and transform(dggrid, grid, res, address_type, "SEQNUM", addresses)
            if back is None:
                problems.append(f"{what}: refused")
            elif back != ids:
                problems.append(f"{what}: cells became others")

    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
