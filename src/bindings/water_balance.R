# R interface to the compiled C 2-layer water-balance + Hooghoudt model
# (`src/bindings/water_balance_r.so`).

.WB_ENV <- new.env(parent = emptyenv())
.WB_ENV$loaded <- FALSE
.WB_ENV$enums  <- NULL

# Build (if needed) and load the compiled C shared library
load_water_balance_lib <- function(lib_dir = "src/c/hydrology", bindings_dir = "src/bindings", rebuild = FALSE) {
    so_path <- file.path(bindings_dir, "water_balance_r.so")
    src_files <- c(
        file.path(bindings_dir, "water_balance_r.c"),
        file.path(lib_dir, c(
            "water_balance.c", "crop_et.c",
            "water_balance.h", "crop_et.h", "constants.h"
        ))
    )
    src_files <- src_files[file.exists(src_files)]

    needs_build <- isTRUE(rebuild) || !file.exists(so_path) ||
        (!identical(Sys.getenv("WB_NO_REBUILD"), "1") &&
            length(src_files) > 0L && any(file.info(src_files)$mtime > file.info(so_path)$mtime))

    if (needs_build) {
        if (isTRUE(.WB_ENV$loaded)) {
            try(dyn.unload(so_path), silent = TRUE)
            .WB_ENV$loaded <- FALSE
        }
        rc <- system2("make", c("-C", lib_dir, "rlib"))
        if (!identical(rc, 0L) || !file.exists(so_path)) {
            stop(sprintf("Failed to build '%s' via `make -C %s rlib`.", so_path, lib_dir))
        }
    }

    if (!isTRUE(.WB_ENV$loaded)) {
        dyn.load(so_path)
        .WB_ENV$loaded <- TRUE
        .WB_ENV$enums  <- .Call("c_get_enum_constants")
    }
    invisible(.WB_ENV$enums)
}

# Fetch compiled C enum constants (crops & states)
water_balance_enums <- function(lib_dir = "src/c/hydrology") {
    load_water_balance_lib(lib_dir = lib_dir)
    .WB_ENV$enums
}

# Map 2-letter state code or 2-digit FIPS to C PPR_STATES enum integer
state_to_ppr_enum <- function(state, lib_dir = "src/c/hydrology") {
    enums <- water_balance_enums(lib_dir)$states
    st <- toupper(trimws(as.character(state)))
    fips_map <- c("19" = "IA", "27" = "MN", "30" = "MT", "31" = "NE", "38" = "ND", "46" = "SD")
    if (st %in% names(fips_map)) st <- fips_map[[st]]
    if (!(st %in% names(enums))) {
        stop(sprintf("Unsupported PPR state '%s' (expected one of: %s).", state, paste(names(enums), collapse = ", ")))
    }
    as.integer(enums[[st]])
}

# Map integer USDA CDL crop codes to C CROP_OPTIONS enum integers
cdl_to_crop_enum <- function(cdl_codes, lib_dir = "src/c/hydrology") {
    cr <- water_balance_enums(lib_dir)$crops
    codes <- as.integer(cdl_codes)
    out <- rep(as.integer(cr[["MAIZE_FIELD"]]), length(codes))

    out[codes %in% c(1L, 12L, 13L, 225L, 226L, 237L, 241L)] <- cr[["MAIZE_FIELD"]]
    out[codes %in% c(5L, 26L, 239L, 240L, 254L)]            <- cr[["SOYBEANS"]]
    out[codes %in% c(22L, 23L)]                             <- cr[["SPRING_WHEAT"]]
    out[codes %in% c(24L)]                                  <- cr[["WINTER_WHEAT_FROZEN"]]
    out[codes %in% c(21L)]                                  <- cr[["BARLEY"]]
    out[codes %in% c(28L)]                                  <- cr[["OATS"]]
    out[codes %in% c(36L, 37L)]                             <- cr[["ALFALFA_HAY_AVG"]]
    out[codes %in% c(6L)]                                   <- cr[["SUNFLOWER"]]
    out[codes %in% c(32L)]                                  <- cr[["FLAX"]]
    out[codes %in% c(41L)]                                  <- cr[["SUGAR_BEET"]]
    out[codes %in% c(42L)]                                  <- cr[["BEANS_DRY_PULSES"]]
    out[codes %in% c(43L)]                                  <- cr[["POTATO"]]
    out[codes %in% c(4L)]                                   <- cr[["SORGHUM_GRAIN"]]
    out[codes %in% c(31L)]                                  <- cr[["RAPESEED_CANOLA"]]
    out[codes %in% c(53L)]                                  <- cr[["PEAS_DRY_SEED"]]
    out[codes %in% c(52L)]                                  <- cr[["LENTIL"]]
    out[codes %in% c(33L)]                                  <- cr[["SAFFLOWER"]]
    out[codes %in% c(29L)]                                  <- cr[["MILLET"]]
    out[codes %in% c(176L)]                                 <- cr[["GRAZING_PASTURE_ROTATED"]]
    as.integer(out)
}

# Run single-column C water-balance simulation (tiled or untiled)
simulate_soil_column <- function(
    prcp_mm, tmin_c, tmax_c, doy, crop_enum,
    wp, fc, sat, ksat_um_s,
    lat_deg, lon_deg, state,
    tiled = FALSE,
    drain_depth_m = 1.05,
    drain_spacing_m = 15.0,
    drain_deq_m = 0.50,
    init_rel_fc = 0.80,
    lib_dir = "src/c/hydrology"
) {
    load_water_balance_lib(lib_dir = lib_dir)
    n <- length(prcp_mm)
    if (length(crop_enum) == 1L) crop_enum <- rep(as.integer(crop_enum), n)
    st_enum <- if (is.character(state)) state_to_ppr_enum(state, lib_dir) else as.integer(state)

    res <- .Call(
        "c_simulate_column",
        as.double(prcp_mm), as.double(tmin_c), as.double(tmax_c),
        as.integer(doy), as.integer(crop_enum),
        as.double(wp), as.double(fc), as.double(sat), as.double(ksat_um_s),
        as.double(lat_deg), as.double(lon_deg), st_enum,
        as.logical(tiled),
        as.double(drain_depth_m * 1000.0),
        as.double(drain_spacing_m * 1000.0),
        as.double(drain_deq_m * 1000.0),
        as.double(init_rel_fc)
    )
    as.data.frame(res)
}

# Run paired tiled vs. undrained timeline via create_td_ud_timeline()
run_td_ud_timeline <- function(
    prcp_mm, tmin_c, tmax_c, doy, crop_enum,
    wp, fc, sat, ksat_um_s,
    lat_deg, lon_deg, state,
    init_rel_fc = 0.80,
    lib_dir = "src/c/hydrology"
) {
    load_water_balance_lib(lib_dir = lib_dir)
    n <- length(prcp_mm)
    if (length(crop_enum) == 1L) crop_enum <- rep(as.integer(crop_enum), n)
    st_enum <- if (is.character(state)) state_to_ppr_enum(state, lib_dir) else as.integer(state)

    res <- .Call(
        "c_create_td_ud_timeline",
        as.double(prcp_mm), as.double(tmin_c), as.double(tmax_c),
        as.integer(doy), as.integer(crop_enum),
        as.double(wp), as.double(fc), as.double(sat), as.double(ksat_um_s),
        as.double(lat_deg), as.double(lon_deg), st_enum,
        as.double(init_rel_fc)
    )
    as.data.frame(res)
}
