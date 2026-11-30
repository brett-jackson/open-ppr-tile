library(sf)
library(tigris)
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
    # Source PLSS functions
    source("src/plss.R")
    # Create directory for county files
    dir.create("data/plss", recursive = TRUE, showWarnings = FALSE)
    # Download PLSS aliquots from ArcGIS REST API and format as quarters
    for(i in seq_len(nrow(missing_counties))) {
        county <- missing_counties[i, ]
        plss_quarters <- download_plss_quarters(county)
        if (is.null(plss_quarters) || nrow(plss_quarters) == 0) next
        # Add GEOID to quarters
        plss_quarters$GEOID <- county$GEOID
        # Consistent geometry typing
        plss_quarters <- st_cast(plss_quarters, "MULTIPOLYGON")
        # Write or append transformed quarters to combined .gpkg file
        st_write(plss_quarters, plss_gpkg_path, append = file.exists(plss_gpkg_path), layer = "plss_quarters", quiet = TRUE)
        # Print update
        print(paste0("[", length(finished_geoids) + i, "/", nrow(counties_5070), "] ", county$NAME))
    }
}