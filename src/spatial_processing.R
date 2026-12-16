source("src/grib_precip.R")
source("src/clients/plss_cadnsdi.R")
source("src/clients/usda_cdl.R")
source("src/clients/gnatsgo_nrcs.R")
source("src/clients/daymet.R")
source("src/clients/terrain_3dep.R")
library(parallel)

# Check available cache/files
counties_5070 <- st_read("data/counties_5070.geojson", quiet = TRUE)
cached_geoids <- sub("_quarters\\.parquet$", "", list.files("data/cdl/counties", pattern = "_quarters\\.parquet$"))

# Load CDL cache if available
if (!all(counties_5070$GEOID %in% cached_geoids)) {
    print("No CDL cache available, starting preprocessing toolchain.")
    # Ensure spatial data is complete
    plss_result <- client_fetch(create_plss_client(), counties_sf = counties_5070, load_merged = TRUE)

    # Read PLSS quarters from .gpkg
    quarters <- plss_result$quarters
    print("Quarters read from .gpkg.")

    # Calculate centerpoints of PLSS quarters
    qtr_centers <- st_point_on_surface(st_geometry(quarters))
    print("Centerpoints calculated.")

    # Create 9-point sampling grid with 200m spacing around each centerpoint
    center_coords <- st_coordinates(qtr_centers)
    center_count <- nrow(center_coords)
    grid_offsets <- expand.grid(dx = c(-200, 0, 200), dy = c(-200, 0, 200))
    sample_df <- data.frame(
        qtr_idx = rep(seq_len(center_count), each = nrow(grid_offsets)), # 
        pt_idx  = rep(1:nrow(grid_offsets), times = center_count),
        x       = rep(center_coords[,"X"], each = nrow(grid_offsets)) + rep(grid_offsets$dx, times = center_count),
        y       = rep(center_coords[,"Y"], each = nrow(grid_offsets)) + rep(grid_offsets$dy, times = center_count)
    )
    grid_points <- st_as_sf(sample_df, coords = c("x", "y"), crs = st_crs(quarters), remove = FALSE)
    print("Grid points created.")

    # Remove samples outside of quarter
    hits <- st_within(grid_points, quarters)
    inside <- mapply(`%in%`, grid_points$qtr_idx, hits)
    grid_points <- grid_points[inside, ]
    print("Grid points filtered by geometry")
    
    # Filter out non-cropland quarters and points
    filter_stable_cropland(quarters, grid_points)
    rm(quarters, grid_points, qtr_centers, center_coords, sample_df, hits, inside)
    print("Cropland filtering complete.")
}

# Load CDL cache
print("CDL cache available, loading filtered grid points.")
cdl_filtered <- load_cdl_cache("data/cdl/counties")
print("CDL cache loaded.")
quarters <- cdl_filtered$quarters
grid_points  <- cdl_filtered$grid_points

# Attach annual CDL crop history (2008-2025); fetches any missing counties from CropScape
print("Loading CDL crop history (2008-2025).")
quarters <- attach_cdl_crop_history(quarters, grid_points)
print("CDL crop history loaded.")

### CDL Dependent Steps ###
# Load soils data
print("Loading soils data.")
soils_res <- attach_gnatsgo_soils(quarters, grid_points)
print("Soil data loaded.")
quarters <- soils_res$quarters
grid_points <- soils_res$grid_points

# Load Daymet precip data
print("Loading Daymet precip data.")
daymet_res <- fetch_daymet_counties(quarters)
print("Daymet precip data loaded.")

# Build interpolation tables for MRMS and Stage IV
print("Building interpolation tables for MRMS and Stage IV.")
qtr_pts <- data.frame(x = quarters$cx, y = quarters$cy)
build_grib_interpolation_table(qtr_pts, "EPSG:5070", MRMS_SAMPLE,          MRMS_OUT)
build_grib_interpolation_table(qtr_pts, "EPSG:5070", STAGE4_GRIB1A_SAMPLE, STAGE4_GRIB1A_OUT)
build_grib_interpolation_table(qtr_pts, "EPSG:5070", STAGE4_GRIB1B_SAMPLE, STAGE4_GRIB1B_OUT)
build_grib_interpolation_table(qtr_pts, "EPSG:5070", STAGE4_GRIB2_SAMPLE,  STAGE4_GRIB2_OUT)
print("Built interpolation tables.")

# Build C functions
c_build <- system2("make",args = c("-C","src/c/hydrology/"),stdout = TRUE)

# Batch GRIB files and create interpolated precip
batches <- package_batches()
for (d in unique(vapply(batches, `[[`, "", "out_dir"))) { # Create directories
    dir.create(d, recursive = TRUE, showWarnings = FALSE)
}

exec_file <- "src/c/hydrology/hydrology_task.bin"  # match your Makefile target name
status_codes <- unlist(mclapply(batches, function(b) {
    system2(exec_file, c("1", b$interp_tbl, b$out_dir, b$files))
}, mc.cores = 8))

if (any(status_codes != 0)) stop("At least one batch failed.")

# Load 3DEP data
print("Loading 3DEP data.")
terrain_res <- attach_3dep_terrain(quarters, grid_points)
print("3DEP data loaded.")
quarters    <- terrain_res$quarters
grid_points <- terrain_res$grid_points