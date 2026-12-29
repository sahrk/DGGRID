#!/usr/bin/env python3
"""
test_orientation.py: the vertices of cells must be listed in the direction that
each file format requires: clockwise for shapefiles, where counter-clockwise
means a hole, and counter-clockwise for GeoJSON (RFC 7946) and KML.

usage: test_orientation.py path/to/dggrid
"""

import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile

PARAMS = """dggrid_operation GENERATE_GRID
dggs_type {}
dggs_res_spec 2
densification {}
clip_subset_type WHOLE_EARTH
cell_output_type {}
cell_output_file_name cells
"""


def read_geojson(path):
    with open(path) as f:
        return [cell["geometry"]["coordinates"][0] for cell in json.load(f)["features"]]


def read_kml(path):
    with open(path) as f:
        rings = re.findall(r"<coordinates>(.*?)</coordinates>", f.read(), re.S)
    return [[tuple(map(float, point.split(",")[:2])) for point in ring.split()] for ring in rings]


def read_shapefile(path):
    with open(path, "rb") as f:
        data = f.read()
    rings = []
    record = 100
    while record < len(data):
        shape = record + 8
        parts, points = struct.unpack("<ii", data[shape + 36:shape + 44])
        start = shape + 44 + 4 * parts
        rings.append([struct.unpack("<dd", data[start + 16 * i:start + 16 * (i + 1)])
                      for i in range(points)])
        record = shape + 2 * struct.unpack(">i", data[record + 4:record + 8])[0]
    return rings


FORMATS = {
    "GEOJSON": ("cells.geojson", read_geojson, True),
    "KML": ("cells.kml", read_kml, True),
    "SHAPEFILE": ("cells.shp", read_shapefile, False),
}


def is_counter_clockwise(ring):
    """As seen from outside of the sphere, so that nothing is special about cells
    which cross the antimeridian or contain a pole"""
    points = []
    for lon, lat in ring:
        lon, lat = math.radians(lon), math.radians(lat)
        points.append((math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat)))
    center = [sum(p[i] for p in points) for i in range(3)]
    volume = 0
    for a, b in zip(points, points[1:] + points[:1]):
        volume += (center[0] * (a[1] * b[2] - a[2] * b[1]) + center[1] * (a[2] * b[0] - a[0] * b[2]) +
                   center[2] * (a[0] * b[1] - a[1] * b[0]))
    return volume > 0


def main():
    dggrid = os.path.abspath(sys.argv[1])
    problems = []
    for grid, cells in (("ISEA3H", 92), ("ISEA7H", 492), ("ISEA4D", 160), ("ISEA4T", 320)):
        for file_format, (name, read, wanted) in FORMATS.items():
            for densification in (0, 2):
                what = f"{grid} {file_format} with densification {densification}"
                with tempfile.TemporaryDirectory() as directory:
                    with open(os.path.join(directory, "test.meta"), "w") as f:
                        f.write(PARAMS.format(grid, densification, file_format))
                    result = subprocess.run([dggrid, "test.meta"], cwd=directory,
                                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                            universal_newlines=True)
                    if result.returncode != 0:
                        problems.append(f"{what}: {result.stdout[-300:]}")
                        continue
                    rings = read(os.path.join(directory, name))
                if len(rings) != cells:
                    problems.append(f"{what}: found {len(rings)} cells instead of {cells}")
                wrong = sum(is_counter_clockwise(ring) != wanted for ring in rings)
                if wrong:
                    problems.append(f"{what}: {wrong} of {len(rings)} cells are the wrong way around")

    for problem in problems:
        print("FAIL", problem)
    print(f"{len(problems)} problems" if problems else "all checks passed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
