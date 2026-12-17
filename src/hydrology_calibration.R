library(stats)
library(jsonlite)
source("src/clients/client_base.R")
source("src/bindings/water_balance.R")
source("src/clients/daymet.R")
source("src/clients/gnatsgo_nrcs.R")
source("src/clients/usda_cdl.R")
source("src/clients/risma_aafc.R")
source("src/clients/isusm.R")
source("src/clients/ecb_wq.R")
source("src/clients/montana_mesonet.R")
source("src/clients/uscrn.R")
source("src/clients/scan_nrcs.R")
source("src/clients/nutrinet.R")
source("src/clients/transforming_drainage.R")
source("src/clients/usgs_eof_tile.R")

# Calibration split path
CALIBRATION_SPLIT_JSON_PATH <- "./config/calibration_holdout_split.json"

# Necessary non-calibration site clients
daymet_client      <- create_daymet_client()
soils_client       <- create_gnatsgo_soils_client()
cdl_history_client <- create_cdl_history_client()

# Map json keys from split config to clients
CALIBRATION_NETWORK_CLIENTS <- list(
    AAFC_RISMA            = create_risma_aafc_client(),
    ISUSM                 = create_isusm_client(),
    LTAR_ECB_WQ           = create_ecb_wq_client(),
    Montana_Mesonet       = create_montana_mesonet_client(),
    NOAA_USCRN            = create_uscrn_client(),
    NRCS_SCAN             = create_scan_client(),
    NutriNet              = create_nutrinet_client(),
    Transforming_Drainage = create_transforming_drainage_client(),
    USGS_EOF_Tile         = create_usgs_eof_tile_client()
)

calc_loss <- function(initial_vals)
{
    # Open json to access calibration/holdout split
    cal_split_json <- fromJSON(CALIBRATION_SPLIT_JSON_PATH)
    for(network in names(cal_split_json))
    {
        if(cal_split_json[[network]]$tiled_status == "untiled")
        {
            # Get the client for the network
            network_client <- CALIBRATION_NETWORK_CLIENTS[[network]]

            simulate_soil_column(
                precipitation_millimeters,
                minimum_temperature_celsius,
                maximum_temperature_celsius,
                day_of_year,
                crop_enum_codes,
                wilting_point_volumetric,
                field_capacity_volumetric,
                saturation_volumetric,
                saturated_hydraulic_conductivity_um_per_second,
                latitude_degrees,
                longitude_degrees,
                state_identifier,
                is_tiled                        = FALSE,
                drain_depth_meters              = DEFAULT_DRAIN_DEPTH_METERS,
                drain_spacing_meters            = DEFAULT_DRAIN_SPACING_METERS,
                equivalent_depth_meters         = DEFAULT_EQUIVALENT_DEPTH_METERS,
                initial_relative_field_capacity = DEFAULT_INITIAL_RELATIVE_FIELD_CAPACITY,
                calibration_factors             = NULL
            )
        }
    }
}

calibrate_hydrology_params <- function()
{
    # optim(par, fn, gr = NULL, ..., method = "Nelder-Mead", lower = -Inf, upper = Inf, control = list(), hessian = FALSE)

}

