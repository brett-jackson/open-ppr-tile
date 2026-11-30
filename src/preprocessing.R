library(sf)

# Check if counties5070.geojson exists in the data directory
if (!file.exists("data/counties5070.geojson")) {
    # Read counties geoJSON and convert EPSG:4326 to EPSG:5070
    counties <- st_read("data/counties.geojson") |> st_transform(crs = 5070)
    # Write transformed counties to counties5070.geojson
    st_write(counties, "data/counties5070.geojson")
}

