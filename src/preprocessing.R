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

# Check if quarters .gpkg exists, download quarters and write to .gpkg if not
if (!file.exists("data/plss/plss_quarters_5070.gpkg")) {
    # Read counties in EPSG:5070 from geoJSON
    counties_5070 <- st_read("data/counties_5070.geojson")
    # Source PLSS functions
    source("src/plss.R")
    # Create directory for county files
    dir.create("data/plss", recursive = TRUE, showWarnings = FALSE)
    # Download PLSS aliquots from ArcGIS REST API and format as quarters
    for(i in seq_len(nrow(counties_5070))) {
        county <- counties_5070[i, ]
        plss_quarters <- download_plss_quarters(county)
        if (is.null(plss_quarters) || nrow(plss_quarters) == 0) next
        # Add GEOID to quarters
        plss_quarters$GEOID <- county$GEOID
        # Consistent geometry typing
        plss_quarters <- st_cast(plss_quarters, "MULTIPOLYGON")
        # Write or append transformed quarters to combined .gpkg file
        st_write(plss_quarters, "data/plss/plss_quarters_5070.gpkg", append = (i > 1), layer = "plss_quarters",quiet = TRUE)
        # Print update
        print(paste(county$NAME, "downloaded and written to plss_quarters_5070.gpkg"))
    }
}