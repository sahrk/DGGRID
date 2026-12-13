# Software Built on DGGRID

These projects wrap **DGGRID** for another language or environment, or use it to generate their grids. Each one is maintained by its own authors, separately from **DGGRID**.

## R

- [dggridR](https://github.com/r-barnes/dggridR): discrete global grids for R. It builds equal-area grids and converts between geographic coordinates and cell IDs.
- [nzdggs](https://github.com/thespatiallabatLaurier/nzdggs): runs DGGS analysis on IBM Netezza with the IDEAS data model, which uses **DGGRID** grids ([docs](https://thespatiallabatlaurier.github.io/nzdggs/)).

## Python

- [dggrid4py](https://github.com/allixender/dggrid4py): a wrapper for the **DGGRID** command-line tool that returns GeoPandas GeoDataFrames ([docs](https://dggrid4py.readthedocs.io/en/latest/)).
- [pydggrid](https://github.com/am2222/pydggrid): an early pybind11 wrapper. The repository is archived.

## Julia

- [DggridRunners.jl](https://github.com/allixender/DggridRunners.jl): runs high-level **DGGRID** operations from Julia ([docs](https://allixender.github.io/DggridRunners.jl/)).
- [dggrid-julia](https://github.com/danlooo/dggrid-julia): Julia bindings for the **DGGRID** library.

## Web and Databases

- [webDggrid](https://github.com/am2222/webDggrid): **DGGRID** compiled to WebAssembly for use from JavaScript ([demo](https://am2222.github.io/webDggrid/demo.html)).
- [duck_dggs](https://duckdb.org/community_extensions/extensions/duck_dggs): a DuckDB community extension for DGGS cell IDs, grid statistics and hierarchy functions, powered by **DGGRID** ([source](https://github.com/am2222/duckdb-dggs)).

## Prebuilt Binaries

- [DGGRID_portables](https://github.com/allixender/DGGRID_portables): portable, GDAL-free **DGGRID** binaries for Linux, macOS and Windows (x86_64 and arm64), cross-compiled with Zig.
