library(terra)

# Useful paths
MRMS_OUT    <- "data/radar_precip/mrms_interp.bin"
MRMS_SAMPLE <- "data/radar_precip/mrms_gaugecorr_01h/2015/05/GaugeCorr_QPE_01H_00.00_20150506-200000.grib2"

STAGE4_GRIB1_OUT    <- "data/radar_precip/stage4_grib1_interp.bin"
STAGE4_GRIB1_SAMPLE <- "data/radar_precip/stage4_24h/2002/ST4.2002040112.24h.grib"

STAGE4_GRIB2_OUT   <- "data/radar_precip/stage4_grib2_interp.bin"
STAGE4_GRIB2_SAMPLE<- "data/radar_precip/stage4_24h/2026/ST4.2026010112.24h.grib"

# Create interpolation table from points and grib
# Parameters:
#     points - data frame with columns x and y
#     point_crs - crs
#     grib_file - filepath to grib file
#     output - filepath to output file
build_grib_interpolation_table <- function(points, point_crs, grib_file, output)
{
    # Get order of grib data in file:
    # 0 = N->S
    # 1 = S->N
    y_dir <- as.integer(trimws(system2("grib_get", c("-p", "jScansPositively", grib_file), stdout = TRUE)))

    # Get grib CRS and resolution
    grib_rast  <- rast(grib_file)
    grib_crs   <- crs(grib_rast)
    grib_res   <- res(grib_rast)
    grib_res_x <- grib_res[1]
    grib_res_y <- grib_res[2]

    # Get raster bounds
    grib_ext    <- ext(grib_rast) # Raster corners, not corner pixel centers
    grib_min_cx <- xmin(grib_ext) + 0.5 * grib_res_x
    grib_max_cx <- xmax(grib_ext) - 0.5 * grib_res_x
    grib_min_cy <- ymin(grib_ext) + 0.5 * grib_res_y
    grib_max_cy <- ymax(grib_ext) - 0.5 * grib_res_y
    grib_dim_x  <- ncol(grib_rast)
    grib_dim_y  <- nrow(grib_rast)

    # Project points to grib CRS
    point_matrix <- cbind(points$x, points$y)
    point_proj <- project(point_matrix, from = point_crs, to = grib_crs)
    x_proj <- point_proj[, 1]
    y_proj <- point_proj[, 2]

    # Convert point coords to pixels from origin
    x_pixel <- (x_proj - grib_min_cx) / grib_res_x
    y_pixel <- if (y_dir == 1)
    {
        # +y refers to distance north of the southern edge
        (y_proj - grib_min_cy) / grib_res_y
    }
    else 
    {
       # +y refers to distance south of the northern edge
       (grib_max_cy - y_proj) / grib_res_y
    }

    # Ensure points do not excede grib bounds
    if (any(x_pixel < 0) || any(x_pixel >= grib_dim_x - 1) ||
        any(y_pixel < 0) || any(y_pixel >= grib_dim_y - 1) ||
        anyNA(x_pixel) || anyNA(y_pixel))
    {
        stop("Point found outside of grib bounds")
    }

    # Assign ID, X offset and Y offset percentage in grib grid
    id <- (floor(y_pixel) * grib_dim_x) + floor(x_pixel) # Number from which to derive the grib indices for the upper left precip value for the point's bbox
    px <- x_pixel - floor(x_pixel)
    py <- y_pixel - floor(y_pixel)

    # Create binary file for C to read
    bin_file <- file(output, "wb")
    on.exit(close(bin_file))
    writeBin(as.integer(c(length(id),grib_dim_x,grib_dim_y)), bin_file, size = 4) # Number of points and grib dimensions
    writeBin(as.integer(id), bin_file, size = 4)
    writeBin(as.numeric(px), bin_file, size = 4)
    writeBin(as.numeric(py), bin_file, size = 4)
}