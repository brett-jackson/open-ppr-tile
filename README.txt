###############
##  Purpose  ##
###############
Model the historical state of the prairie pothole region to align with USDA county drainage survey statistics at the local level.

###############
##    Use    ##
###############
In bash:
$ Rscript spatial_processing.R
---------
All data collection and processing is facilitated through ~/data/src/spatial_processing.R
Running spatial_processing.R will:
- Invoke clients to check cached data from various endpoints; otherwise will fetch data.
- Create a sampling grid of points across PLSS-defined quarters across all PPR counties. 
- Batch precipitation data files and pass them to a configurable number of C threads.
--- Each C thread will interpolate rain values for the PPR-wide sampling grid.
- Combine interpolated precip and temperature histories with their grid points
- Pass back precip histories and grid point attributes to C workers
--- Each C thread will perform hydrology analysis for every day of precip and weather, determining the likely water table position and soil moisture if drained vs. undrained.
- TODO: describe satellite value weighting for separation of drainage, USDA anchors, county logit raking, etc.

###############
## Structure ##
###############
open-ppr-tile
├── data\              # Hold cached data from previous runs, otherwise populated at runtime by modules in `clients`
└── src\               # Source code; uses R in the route but otherise unrestricted. All human written.
    ├── bindings\      # Interface code between languages. Allows C to call R functions and vice versa. Coding agent help specified at top of files.
    ├── c\             # C code root. Written for repetitive, computation intensive, or embarassingly parallel tasks. All C code is human written.
    │   └── hydrology\ # Hydrology drainage calculations in C.
    └── clients\       # HTTP interfaces to servers, eaching using an abstracted "client" form. Coding agent help specified at top of files.

