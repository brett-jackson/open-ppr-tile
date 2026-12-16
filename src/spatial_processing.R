source("src/grib_precip.R")
source("src/clients/plss_cadnsdi.R")
source("src/clients/usda_cdl.R")
source("src/clients/gnatsgo_nrcs.R")
source("src/clients/daymet.R")
source("src/clients/terrain_3dep.R")
library(parallel)

##
## Grid and Hydrology Build Config
##
SUB_QUART_GRID_SPACE_METERS <- c(-200, 0, 200)
CONUS_ALBERS_CRS_STRING     <- "EPSG:5070"
HYDROLOGY_C_SOURCE_DIR      <- "src/c/hydrology/"
HYDROLOGY_BIN_PATH          <- "src/c/hydrology/hydrology_task.bin"
HYDROLOGY_TASK_GRIB_EXTRACT <- "1"
GRIB_BATCH_WORKER_CORES     <- 8L # Force int interpretation

##
## Client Initialization
##
counties_client    <- create_tigris_counties_client()
plss_client        <- create_plss_client()
cdl_screen_client  <- create_cdl_screening_client()
cdl_history_client <- create_cdl_history_client()
soils_client       <- create_gnatsgo_soils_client()
daymet_client      <- create_daymet_client()
terrain_client     <- create_terrain_3dep_client()

# Fetch PPR county polygons
counties_polygons <- client_fetch(counties_client)

# Check for county level CDL cropland cache
all_counties_cdl_cached <- all(vapply(
    as.character(counties_polygons$GEOID),
    function(county_geoid) client_is_cached(cdl_screen_client, county_geoid),
    logical(1)
))

# Fetch PLSS client quarters, create sub-quarter grid, fetch uncached county CDL cropland data
if (!all_counties_cdl_cached) {
    print("CDL cache incomplete, fetching PLSS quarters and fetching missing county CDL cropland data.")
    plss_result <- client_fetch(
        plss_client,
        counties_polygons = counties_polygons,
        load_merged       = TRUE
    )
    quarters <- plss_result$quarters
    print("PLSS quarters loaded.")

    # Calculate centerpoint for each PLSS quarters
    quarter_centerpoints <- st_point_on_surface(st_geometry(quarters))
    print("PLSS quarter centerpoints calculated.")

    # Create sub-quarter grids with 200 m spacing about quarter centerpoints
    center_coordinates <- st_coordinates(quarter_centerpoints)
    center_count <- nrow(center_coordinates)
    sub_quarter_grid <- expand.grid(dx = SUB_QUART_GRID_SPACE_METERS, dy = SUB_QUART_GRID_SPACE_METERS)
    sub_quarter_grid_row <- nrow(sub_quarter_grid)

    sub_quarter_grid_table <- data.frame(
        qtr_idx = rep(seq_len(center_count), each = sub_quarter_grid_row),
        pt_idx  = rep(seq_len(sub_quarter_grid_row), times = center_count),
        x       = rep(center_coordinates[, "X"], each = sub_quarter_grid_row) + rep(sub_quarter_grid$dx, times = center_count),
        y       = rep(center_coordinates[, "Y"], each = sub_quarter_grid_row) + rep(sub_quarter_grid$dy, times = center_count)
    )
    sub_quarter_grid_points <- st_as_sf(sub_quarter_grid_table, coords = c("x", "y"), crs = st_crs(quarters), remove = FALSE)
    print("Sub-quarter grid points created.")

    # Filter out sub-quarter grid points outside of PLSS quarter polygon
    sub_quarter_poly_mask <- st_within(sub_quarter_grid_points, quarters)
    filtered_sub_quarters <- mapply(`%in%`, sub_quarter_grid_points$qtr_idx, sub_quarter_poly_mask)
    sub_quarter_grid_points <- sub_quarter_grid_points[filtered_sub_quarters, ]
    print("Grid points filtered by PLSS polygons")

    # Check CDL cropland cache for sub-quarter grid points, fetch where needed
    client_fetch(cdl_screen_client, quarters = quarters, sub_quarter_grid_points = sub_quarter_grid_points)
    rm( # Enforce block scope for big data structures
        plss_result, quarters, sub_quarter_grid_points, quarter_centerpoints,
        center_coordinates, sub_quarter_grid, sub_quarter_grid_table, sub_quarter_poly_mask, filtered_sub_quarters
    )
    print("Cropland filtering complete.")
}

# Load cached CDL data and sub-quarter grid points
print("CDL cache available, loading quarters and sub-quarter grid points.")
cdl_filtered <- client_load_cache(cdl_screen_client)
quarters    <- cdl_filtered$quarters
sub_quarter_grid_points <- cdl_filtered$sub_quarter_grid_points
print("CDL cache and quarters/grids loaded.")

# Join CDL CropScape history to quarters
print("Fetching/loading CDL crop history.")
quarters <- client_fetch(cdl_history_client, quarters = quarters, sub_quarter_grid_points = sub_quarter_grid_points)
print("CDL crop history loaded.")

##
## Following data requires CDL
##

# Join gNATSGO horizons and NRCS SDA soils to quarters
print("Loading soils data.")
soils_result <- client_fetch(soils_client, quarters = quarters, sub_quarter_grid_points = sub_quarter_grid_points)
quarters     <- soils_result$quarters
sub_quarter_grid_points  <- soils_result$sub_quarter_grid_points
print("Soil data loaded.")

# Fetch or load Daymet daily weather by county
print("Loading Daymet weather data.")
daymet_result <- client_fetch(daymet_client, geometry_table = quarters)
print("Daymet weather data loaded.")

# Build GRIB spatial bilinear interpolation lookup tables for MRMS and Stage IV
print("Building interpolation tables for MRMS and Stage IV.")
quarter_coordinates <- data.frame(x = quarters$cx, y = quarters$cy)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, MRMS_SAMPLE,          MRMS_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB1A_SAMPLE, STAGE4_GRIB1A_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB1B_SAMPLE, STAGE4_GRIB1B_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB2_SAMPLE,  STAGE4_GRIB2_OUT)
print("Built interpolation tables.")

# Build C hydrology task binary and R shared library
c_build_output <- system2("make", args = c("-C", HYDROLOGY_C_SOURCE_DIR), stdout = TRUE)

# Batch GRIB files and extract interpolated precipitation timelines in parallel
grib_batches <- package_batches()
for (output_directory in unique(vapply(grib_batches, `[[`, "", "out_dir"))) {
    dir.create(output_directory, recursive = TRUE, showWarnings = FALSE)
}

# Assign batches to threads and execute
batch_exit_codes <- unlist(mclapply(grib_batches, function(batch_item) {
    system2(
        HYDROLOGY_BIN_PATH,
        c(HYDROLOGY_TASK_GRIB_EXTRACT, batch_item$interp_tbl, batch_item$out_dir, batch_item$files)
    )
}, mc.cores = GRIB_BATCH_WORKER_CORES))

if (any(batch_exit_codes != 0L)) stop("At least one GRIB precipitation batch failed.")

# Join 3DEP terrain and sub-quarter grid elevations
print("Loading 3DEP terrain data.")
terrain_result <- client_fetch(terrain_client, quarters = quarters, sub_quarter_grid_points = sub_quarter_grid_points)
quarters       <- terrain_result$quarters
sub_quarter_grid_points    <- terrain_result$sub_quarter_grid_points
print("3DEP terrain data loaded.")
