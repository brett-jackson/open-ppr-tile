# Ensure spatial data is complete
source("src/preprocessing.R")

# Read PLSS quarters from .gpkg
quarters <- st_read("data/plss/plss_quarters_5070.gpkg", quiet = TRUE)

# Calculate centerpoints of PLSS quarters
qtr_centers <- st_point_on_surface(st_geometry(quarters))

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

# Remove samples outside of quarter
hits <- st_within(grid_points, quarters)
inside <- mapply(`%in%`, grid_points$qtr_idx, hits)
grid_points <- grid_points[inside, ]

# Filter out non-cropland quarters and points
source("src/usda_cdl.R")
cdl_filtered <- filter_stable_cropland(quarters, grid_points)
quarters     <- cdl_filtered$quarters
grid_points  <- cdl_filtered$grid_points

