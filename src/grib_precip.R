library(terra)

# Useful paths
MRMS_OUT    <- "data/radar_precip/mrms_interp.bin"
MRMS_SAMPLE <- "data/radar_precip/mrms_gaugecorr_01h/2015/05/GaugeCorr_QPE_01H_00.00_20150506-200000.grib2"

STAGE4_GRIB1A_OUT    <- "data/radar_precip/stage4_grib1a_interp.bin"
STAGE4_GRIB1A_SAMPLE <- "data/radar_precip/stage4_24h/2002/ST4.2002040112.24h.grib"

STAGE4_GRIB1B_OUT    <- "data/radar_precip/stage4_grib1b_interp.bin"
STAGE4_GRIB1B_SAMPLE <- "data/radar_precip/stage4_24h/2004/ST4.2004051112.24h.grib"

STAGE4_GRIB2_OUT    <- "data/radar_precip/stage4_grib2_interp.bin"
STAGE4_GRIB2_SAMPLE <- "data/radar_precip/stage4_24h/2026/ST4.2026010112.24h.grib"

STAGE4_DIR          <- "data/radar_precip/stage4_24h"
STAGE4_GRIB1B_START <- "20040511"
STAGE4_GRIB2_START  <- "20200727"

MRMS_GAUGE_DIR <- "data/radar_precip/mrms_gaugecorr_01h"
MRMS_MULTI_DIR <- "data/radar_precip/mrms_multisensor_01h"

INTERP_BINARY_ROOT <- "data/radar_precip/interp_binaries"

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

# Batch dispatch for STAGEIV
stage4_batch_listing <- function(dir = STAGE4_DIR, batch_size = 1000) {
    # Get files recursively, extract dates from filenames
    files <- sort(list.files(dir, pattern = "\\.grib$", recursive = TRUE, full.names = TRUE))
    dates <- sub("^ST4\\.([0-9]{8}).*", "\\1", basename(files))

    # Split files by grib grid/format
    grib1a <- files[dates < STAGE4_GRIB1B_START]
    grib1b <- files[dates >= STAGE4_GRIB1B_START & dates < STAGE4_GRIB2_START]
    grib2  <- files[dates >= STAGE4_GRIB2_START]

    # Get batch listings
    list(
        grib1a_files = split(grib1a, (seq_along(grib1a) - 1) %/% batch_size),
        grib1b_files = split(grib1b, (seq_along(grib1b) - 1) %/% batch_size),
        grib2_files  = split(grib2,  (seq_along(grib2)  - 1) %/% batch_size)
    )
}

# Batch dispatch for MRMS
mrms_batch_listing <- function(gauge_dir = MRMS_GAUGE_DIR, multi_dir = MRMS_MULTI_DIR, batch_days = 100) {
    # Get files recursively, extract dates from filenames
    files <- c(
        sort(list.files(gauge_dir, pattern = "\\.grib2$", recursive = TRUE, full.names = TRUE)),
        sort(list.files(multi_dir, pattern = "\\.grib2$", recursive = TRUE, full.names = TRUE))
    )

    # Get dates from filenames and apply UTC shift for hourly to match daily
    datetime_match <- regmatches(basename(files), regexec("([0-9]{8})-([0-9]{4})", basename(files)))
    days <- as.Date(vapply(datetime_match, `[`, "", 2), format = "%Y%m%d") # Get days from each match
    time <- as.integer(vapply(datetime_match, `[`, "", 3)) # Get hours/minutes from each match
    day_group <- days + as.integer(time > 1200) # Shift UTC date to group into new day

    # Group days using new shifted days
    day_idx <- match(day_group, unique(day_group)) - 1 # Find day boundaries and index them
    split(files, day_idx %/% batch_days) # Allocate days to batches 
}

wrap_batches <- function(batch_list, interp_tbl, out_dir) {
    lapply(batch_list, function(files) {
        list(interp_tbl = interp_tbl, out_dir = out_dir, files = files)
    })
}

package_batches <- function(out_dir = INTERP_BINARY_ROOT)
{
    stage4 <- stage4_batch_listing()
    mrms <- mrms_batch_listing()
    c(
        wrap_batches(stage4$grib1a_files, STAGE4_GRIB1A_OUT, file.path(out_dir, "stage4")),
        wrap_batches(stage4$grib1b_files, STAGE4_GRIB1B_OUT, file.path(out_dir, "stage4")),
        wrap_batches(stage4$grib2_files,  STAGE4_GRIB2_OUT,  file.path(out_dir, "stage4")),
        wrap_batches(mrms,                MRMS_OUT,          file.path(out_dir, "mrms"))
    )
}