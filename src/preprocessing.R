library(sf)

# Check if counties are already transformed into Albers Equal Area (EPSG:5070) projection
if (!file.exists("data/counties5070.geojson")) {
    # Read counties geoJSON and convert EPSG:4326 to EPSG:5070
    county_raw <- st_read("data/counties.geojson") |> st_transform(crs = 5070)
    # Write transformed counties to counties5070.geojson
    st_write(county_raw, "data/counties5070.geojson")
}

# Check if counties bounding boxes and cells are defined
if (!file.exists("data/county_grids.geojson")) {
    # Read counties in ESPG:5070
    county_5070 <- st_read("data/counties5070.geojson")
    # Create bounding boxes for each county with origin in the SW corner
    county_bbox <- st_bbox(county_5070)
    # Create a grid of 800 m x 800 m cell centerpoints starting at the origin w/ snapped offset
    county_snap_offset <- floor(c(county_bbox$xmin, county_bbox$ymin) / 800) * 800
    county_grid <- st_make_grid(county_5070, cellsize = 800, offset = county_snap_offset, what = "centers") |> st_as_sf()
    # Filter out grid point that are outside county lines
    county_center <- st_join(county_grid, county_5070, join = st_within, left = FALSE)
}
