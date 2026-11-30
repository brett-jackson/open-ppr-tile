library(sf)
library(tigris)
library(parallel)

# Define states to cover
states_covered <- c("ND", "SD", "MN", "IA", "MT")
# Check if counties are already transformed into Albers Equal Area (EPSG:5070) projection
if (!file.exists("data/counties_5070.geojson")) {
    county_raw <- counties(state = states_covered, cb = TRUE) # cb = TRUE => boundaries are faster but less detailed
    # Read counties geoJSON and convert EPSG:4326 to EPSG:5070
    county_5070 <- county_raw |> st_transform(crs = 5070)
    # Write transformed counties to counties_5070.geojson
    dir.create("data", showWarnings = FALSE)
    st_write(county_5070, "data/counties_5070.geojson")
}

# Read counties in EPSG:5070 from geoJSON
counties_5070 <- st_read("data/counties_5070.geojson", quiet = TRUE)
# Check current gpkg status
plss_gpkg_path <- "data/plss/plss_quarters_5070.gpkg"
finished_geoids <- if (file.exists(plss_gpkg_path)) {
  st_read(plss_gpkg_path, query = "SELECT DISTINCT GEOID FROM plss_quarters", quiet = TRUE)$GEOID
} else {
  character(0)
}
missing_counties <- counties_5070[!counties_5070$GEOID %in% finished_geoids, ]
# Get remaining counties
if (nrow(missing_counties) > 0) {
    # Create directory for county files
    dir.create("data/plss/counties", recursive = TRUE, showWarnings = FALSE)
    cluster <- makeCluster(6,outfile = "")
    # Source PLSS functions
    clusterEvalQ(cluster, source("src/plss.R"))
    clusterExport(cluster, "missing_counties")
    # Download PLSS aliquots from ArcGIS REST API and format as quarters, in parallel
    parLapply(cluster, seq_len(nrow(missing_counties)), function(i) {
        county <- missing_counties[i, ]
        county_file <- file.path("data/plss/counties", paste0(county$GEOID, ".gpkg"))
        if (file.exists(county_file)) return(TRUE)
        tryCatch({
            plss_quarters <- download_plss_quarters(county)
            if (is.null(plss_quarters) || nrow(plss_quarters) == 0) return(FALSE)
            plss_quarters$GEOID <- county$GEOID
            # Handle different geometry types
            is_gc <- st_geometry_type(plss_quarters) == "GEOMETRYCOLLECTION"
            if (any(is_gc)) {
                plss_quarters[is_gc, ] <- st_collection_extract(plss_quarters[is_gc, ], "POLYGON")
            }
            plss_quarters <- st_cast(plss_quarters, "MULTIPOLYGON")
            # Write temporary file
            tmp <- file.path("data/plss/counties", paste0(county$GEOID, "_tmp.gpkg"))
            st_write(plss_quarters, tmp, layer = "plss_quarters", driver = "GPKG", delete_dsn = TRUE, quiet = TRUE)
            file.rename(tmp, county_file)
            message("[done] ", county$NAME, " (", county$GEOID, ")")
        }, error = function(e) {
            message("[FAIL] ", county$NAME, ": ", conditionMessage(e))
        })
    })
    stopCluster(cluster)
    # Merge counties into combined .gpkg
    for (i in seq_len(nrow(missing_counties))) {
        geoid <- missing_counties$GEOID[i]
        county_file <- file.path("data/plss/counties", paste0(geoid, ".gpkg"))
        if (!file.exists(county_file)) next
        county_quarters <- st_read(county_file, quiet = TRUE)
        st_write(county_quarters, plss_gpkg_path, append = file.exists(plss_gpkg_path), layer = "plss_quarters", quiet = TRUE)
    }
}