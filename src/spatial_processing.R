source("src/grib_precip.R")
source("src/clients/plss_cadnsdi.R")
source("src/clients/usda_cdl.R")
source("src/clients/gnatsgo_nrcs.R")
source("src/clients/daymet.R")
source("src/clients/terrain_3dep.R")
library(parallel)

# --- Spatial Stencil & Hydrology Build Configuration ---
STENCIL_OFFSETS_METERS      <- c(-200, 0, 200)
CONUS_ALBERS_CRS_STRING     <- "EPSG:5070"
HYDROLOGY_C_SOURCE_DIR      <- "src/c/hydrology/"
HYDROLOGY_CLI_EXECUTABLE    <- "src/c/hydrology/hydrology_task.bin"
HYDROLOGY_TASK_GRIB_EXTRACT <- "1"
GRIB_BATCH_WORKER_CORES     <- 8L

# --- Data Client Configuration ---
counties_client    <- create_tigris_counties_client()
plss_client        <- create_plss_client()
cdl_screen_client  <- create_cdl_screening_client()
cdl_history_client <- create_cdl_history_client()
soils_client       <- create_gnatsgo_soils_client()
daymet_client      <- create_daymet_client()
terrain_client     <- create_terrain_3dep_client()

# Fetch 5-state PPR county polygons (cached on disk as EPSG:5070 GeoJSON)
counties_polygons <- client_fetch(counties_client)

# Check whether every county already has a cached stable-cropland CDL screen
all_counties_cdl_cached <- all(vapply(
    as.character(counties_polygons$GEOID),
    function(county_geoid) client_is_cached(cdl_screen_client, county_geoid),
    logical(1)
))

# Run PLSS acquisition, 9-point stencil construction, and CDL screening if any county is uncached
if (!all_counties_cdl_cached) {
    print("CDL cache incomplete; acquiring PLSS quarters and running cropland screen.")
    plss_result <- client_fetch(
        plss_client,
        counties_polygons = counties_polygons,
        load_merged       = TRUE
    )
    quarters <- plss_result$quarters
    print("PLSS quarters loaded.")

    # Calculate interior centerpoints for each PLSS quarter
    quarter_centerpoints <- st_point_on_surface(st_geometry(quarters))
    print("Centerpoints calculated.")

    # Create 9-point sampling stencil with 200 m spacing around each quarter centerpoint
    center_coordinates <- st_coordinates(quarter_centerpoints)
    center_count <- nrow(center_coordinates)
    stencil_offsets <- expand.grid(dx = STENCIL_OFFSETS_METERS, dy = STENCIL_OFFSETS_METERS)
    stencil_point_count <- nrow(stencil_offsets)

    stencil_table <- data.frame(
        qtr_idx = rep(seq_len(center_count), each = stencil_point_count),
        pt_idx  = rep(seq_len(stencil_point_count), times = center_count),
        x       = rep(center_coordinates[, "X"], each = stencil_point_count) + rep(stencil_offsets$dx, times = center_count),
        y       = rep(center_coordinates[, "Y"], each = stencil_point_count) + rep(stencil_offsets$dy, times = center_count)
    )
    grid_points <- st_as_sf(stencil_table, coords = c("x", "y"), crs = st_crs(quarters), remove = FALSE)
    print("Grid points created.")

    # Keep only stencil points falling inside their parent PLSS quarter polygon
    polygon_hits <- st_within(grid_points, quarters)
    inside_quarter_mask <- mapply(`%in%`, grid_points$qtr_idx, polygon_hits)
    grid_points <- grid_points[inside_quarter_mask, ]
    print("Grid points filtered by geometry.")

    # Screen quarters and stencil points for stable cropland and persist per-county caches
    client_fetch(cdl_screen_client, quarters = quarters, grid_points = grid_points)
    rm(
        plss_result, quarters, grid_points, quarter_centerpoints,
        center_coordinates, stencil_offsets, stencil_table, polygon_hits, inside_quarter_mask
    )
    print("Cropland filtering complete.")
}

# Load cached stable-cropland quarters and 9-point stencil points
print("CDL cache available; loading filtered quarters and grid points.")
cdl_filtered <- client_load_cache(cdl_screen_client)
quarters    <- cdl_filtered$quarters
grid_points <- cdl_filtered$grid_points
print("CDL cache loaded.")

# Attach annual 30 m CDL crop history (2008-2025) from CropScape
print("Loading CDL crop history (2008-2025).")
quarters <- client_fetch(cdl_history_client, quarters = quarters, grid_points = grid_points)
print("CDL crop history loaded.")

# --- CDL-Dependent Environmental Feature Acquisition ---

# Attach gNATSGO + NRCS SDA soils and landform attributes
print("Loading soils data.")
soils_result <- client_fetch(soils_client, quarters = quarters, grid_points = grid_points)
quarters     <- soils_result$quarters
grid_points  <- soils_result$grid_points
print("Soil data loaded.")

# Acquire Daymet v4 daily weather per county
print("Loading Daymet weather data.")
daymet_result <- client_fetch(daymet_client, geometry_table = quarters)
print("Daymet weather data loaded.")

# Build GRIB spatial interpolation lookup tables for MRMS and Stage IV radar archives
print("Building interpolation tables for MRMS and Stage IV.")
quarter_coordinates <- data.frame(x = quarters$cx, y = quarters$cy)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, MRMS_SAMPLE,          MRMS_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB1A_SAMPLE, STAGE4_GRIB1A_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB1B_SAMPLE, STAGE4_GRIB1B_OUT)
build_grib_interpolation_table(quarter_coordinates, CONUS_ALBERS_CRS_STRING, STAGE4_GRIB2_SAMPLE,  STAGE4_GRIB2_OUT)
print("Built interpolation tables.")

# Build compiled C hydrology task executable and R shared library
c_build_output <- system2("make", args = c("-C", HYDROLOGY_C_SOURCE_DIR), stdout = TRUE)

# Batch GRIB files and extract interpolated precipitation timelines in parallel
grib_batches <- package_batches()
for (output_directory in unique(vapply(grib_batches, `[[`, "", "out_dir"))) {
    dir.create(output_directory, recursive = TRUE, showWarnings = FALSE)
}

batch_exit_codes <- unlist(mclapply(grib_batches, function(batch_item) {
    system2(
        HYDROLOGY_CLI_EXECUTABLE,
        c(HYDROLOGY_TASK_GRIB_EXTRACT, batch_item$interp_tbl, batch_item$out_dir, batch_item$files)
    )
}, mc.cores = GRIB_BATCH_WORKER_CORES))

if (any(batch_exit_codes != 0L)) stop("At least one GRIB precipitation batch failed.")

# Attach local-window USGS 3DEP terrain metrics and 9-point relative elevations
print("Loading 3DEP terrain data.")
terrain_result <- client_fetch(terrain_client, quarters = quarters, grid_points = grid_points)
quarters       <- terrain_result$quarters
grid_points    <- terrain_result$grid_points
print("3DEP terrain data loaded.")
