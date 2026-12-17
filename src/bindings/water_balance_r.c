/*
 * R-to-C Native Bindings for the Two-Layer Water Balance & Hooghoudt Model
 * ------------------------------------------------------------------------
 * Exposes three `.Call` entry points compiled into `src/bindings/water_balance_r.so`:
 *   1. `c_get_enum_constants`    - Exports CROP_OPTIONS & PPR_STATES enums to R.
 *   2. `c_simulate_column`       - Runs a single soil-column timeline (tiled or untiled).
 *   3. `c_create_td_ud_timeline` - Runs paired tiled vs. undrained contrast timelines.
 */

#include <R.h>
#include <Rinternals.h>
#include <R_ext/Rdynload.h>
#include <stdbool.h>
#include <stdlib.h>

#include "constants.h"
#include "crop_et.h"
#include "water_balance.h"

/* --- Initial Hydrologic State Defaults --- */
#define INITIAL_SURFACE_WATER_MM          0.0
#define INITIAL_SNOW_WATER_EQUIVALENT_MM  0.0

/* --- Enum Export List Layout --- */
#define ENUM_RESULT_FIELD_COUNT           2
#define ENUM_RESULT_CROPS_SLOT            0
#define ENUM_RESULT_STATES_SLOT           1
#define ENUM_RESULT_PROTECT_COUNT         6
#define ENUM_FIELD_NAME_CROPS             "crops"
#define ENUM_FIELD_NAME_STATES            "states"

/* --- Single-Column Simulation Output Layout --- */
#define SIMULATE_RESULT_FIELD_COUNT       11
#define SIMULATE_SLOT_ZONE_ONE_MOISTURE   0
#define SIMULATE_SLOT_ZONE_TWO_MOISTURE   1
#define SIMULATE_SLOT_WATER_TABLE_DEPTH   2
#define SIMULATE_SLOT_SNOW_WATER_EQ       3
#define SIMULATE_SLOT_CROP_COEFFICIENT    4
#define SIMULATE_SLOT_SURFACE_WATER       5
#define SIMULATE_SLOT_TILE_FLOW           6
#define SIMULATE_SLOT_DEEP_PERCOLATION    7
#define SIMULATE_SLOT_EVAPORATION_LOSS    8
#define SIMULATE_SLOT_TRANSPIRATION_LOSS  9
#define SIMULATE_SLOT_SURFACE_RUNOFF      10
#define SIMULATE_RESULT_PROTECT_COUNT     13
#define SIMULATE_FIELD_ZONE_ONE_MOISTURE  "zone_one_moisture"
#define SIMULATE_FIELD_ZONE_TWO_MOISTURE  "zone_two_moisture"
#define SIMULATE_FIELD_WATER_TABLE_DEPTH  "water_table_depth_meters"
#define SIMULATE_FIELD_SNOW_WATER_EQ      "snow_water_equivalent_mm"
#define SIMULATE_FIELD_CROP_COEFFICIENT   "crop_coefficient"
#define SIMULATE_FIELD_SURFACE_WATER      "surface_water_mm"
#define SIMULATE_FIELD_TILE_FLOW          "tile_flow_mm"
#define SIMULATE_FIELD_DEEP_PERCOLATION   "deep_percolation_mm"
#define SIMULATE_FIELD_EVAPORATION_LOSS   "evaporation_loss_mm"
#define SIMULATE_FIELD_TRANSPIRATION_LOSS "transpiration_loss_mm"
#define SIMULATE_FIELD_SURFACE_RUNOFF     "surface_runoff_mm"

/* --- Paired Tiled vs. Undrained Timeline Output Layout --- */
#define TIMELINE_RESULT_FIELD_COUNT       2
#define TIMELINE_SLOT_SURFACE_SAT_DELTA   0
#define TIMELINE_SLOT_WATER_TABLE_DELTA   1
#define TIMELINE_RESULT_PROTECT_COUNT     4
#define TIMELINE_FIELD_SURFACE_SAT_DELTA  "surface_saturation_delta"
#define TIMELINE_FIELD_WATER_TABLE_DELTA  "water_table_depth_delta_meters"

/* --- Calibration Factor Vector Layout --- */
#define CALIBRATION_FACTOR_COUNT          7
#define CALIBRATION_SLOT_KSAT_SCALE       0
#define CALIBRATION_SLOT_ET_SCALE         1
#define CALIBRATION_SLOT_CAP_RATE_SCALE   2
#define CALIBRATION_SLOT_TILE_KSAT_SCALE  3
#define CALIBRATION_SLOT_DEEP_PERC_MM_DAY 4
#define CALIBRATION_SLOT_MELT_FACTOR      5
#define CALIBRATION_SLOT_MAX_SURF_POND_MM 6

/* --- Registered `.Call` Routine Argument Counts --- */
#define CALL_ARGS_GET_ENUM_CONSTANTS      0
#define CALL_ARGS_SIMULATE_COLUMN         18
#define CALL_ARGS_CREATE_TIMELINE         14

/*
 * Populate `zone_parameters` and initial `soil_column_state` from R soil vectors.
 * Volumetric fractions (wilting point, field capacity, saturation) are in m^3/m^3;
 * saturated hydraulic conductivity is in um/s (NRCS `ksat_r`).
 */
static void initialize_soil_column_from_r(
    SEXP wilting_point_sexp,
    SEXP field_capacity_sexp,
    SEXP saturation_sexp,
    SEXP ksat_um_per_second_sexp,
    double initial_relative_field_capacity,
    zone_parameters * zone_params_out,
    soil_column_state * soil_state_out
) {
    /* Confirm all four soil property vectors match the compiled zone count */
    if (length(wilting_point_sexp) != ZONE_COUNT ||
        length(field_capacity_sexp) != ZONE_COUNT ||
        length(saturation_sexp) != ZONE_COUNT ||
        length(ksat_um_per_second_sexp) != ZONE_COUNT) {
        error(
            "Soil vectors (wilting point, field capacity, saturation, ksat) must each have length %d.",
            ZONE_COUNT
        );
    }

    /* Extract read-only double pointers from the R numeric vectors */
    const double * wilting_point_values      = REAL(wilting_point_sexp);
    const double * field_capacity_values     = REAL(field_capacity_sexp);
    const double * saturation_values         = REAL(saturation_sexp);
    const double * ksat_um_per_second_values = REAL(ksat_um_per_second_sexp);

    /* Assign fixed vertical depth boundaries for the two soil zones */
    zone_params_out->upper_depth_mm[ZONE_1_INDEX] = ZONE_1_HI_MM;
    zone_params_out->lower_depth_mm[ZONE_1_INDEX] = ZONE_1_LO_MM;
    zone_params_out->upper_depth_mm[ZONE_2_INDEX] = ZONE_2_HI_MM;
    zone_params_out->lower_depth_mm[ZONE_2_INDEX] = ZONE_2_LO_MM;
    zone_params_out->zone_count                   = ZONE_COUNT;

    /* Copy hydraulic properties for each soil zone */
    for (int zone_index = 0; zone_index < ZONE_COUNT; zone_index++) {
        zone_params_out->v_wilt_point[zone_index] = wilting_point_values[zone_index];
        zone_params_out->v_field_cap[zone_index]  = field_capacity_values[zone_index];
        zone_params_out->v_saturated[zone_index]  = saturation_values[zone_index];
        zone_params_out->k_saturated[zone_index]  = ksat_um_per_second_values[zone_index];
    }

    /* Reset surface ponding and snowpack, then seed each zone's starting water depth */
    soil_state_out->zone_params      = zone_params_out;
    soil_state_out->surface_water_mm = INITIAL_SURFACE_WATER_MM;
    soil_state_out->snow_water_eq_mm = INITIAL_SNOW_WATER_EQUIVALENT_MM;

    for (int zone_index = 0; zone_index < ZONE_COUNT; zone_index++) {
        double zone_thickness_mm = (double)(
            zone_params_out->lower_depth_mm[zone_index] - zone_params_out->upper_depth_mm[zone_index]
        );
        double available_water_fraction =
            zone_params_out->v_field_cap[zone_index] - zone_params_out->v_wilt_point[zone_index];
        double initial_volumetric_moisture =
            zone_params_out->v_wilt_point[zone_index] +
            initial_relative_field_capacity * available_water_fraction;
        soil_state_out->zone_water_mm[zone_index] = initial_volumetric_moisture * zone_thickness_mm;
    }
}

/*
 * Populate `calibration_factors` from a length-7 R numeric vector matching the
 * canonical slot layout (`CALIBRATION_SLOT_*`).
 */
static void initialize_calibration_factors_from_r(
    SEXP calibration_factors_sexp,
    calibration_factors * calibration_factors_out
) {
    /* Confirm the R numeric vector supplies every calibration factor */
    if (length(calibration_factors_sexp) != CALIBRATION_FACTOR_COUNT) {
        error(
            "Calibration factor vector must have length %d.",
            CALIBRATION_FACTOR_COUNT
        );
    }

    /* Unpack calibration factors by canonical slot index */
    const double * calibration_values         = REAL(calibration_factors_sexp);
    calibration_factors_out->ksat_scale       = calibration_values[CALIBRATION_SLOT_KSAT_SCALE];
    calibration_factors_out->et_scale         = calibration_values[CALIBRATION_SLOT_ET_SCALE];
    calibration_factors_out->cap_rate_scale   = calibration_values[CALIBRATION_SLOT_CAP_RATE_SCALE];
    calibration_factors_out->tile_ksat_scale  = calibration_values[CALIBRATION_SLOT_TILE_KSAT_SCALE];
    calibration_factors_out->deep_perc_mm_day = calibration_values[CALIBRATION_SLOT_DEEP_PERC_MM_DAY];
    calibration_factors_out->melt_factor      = calibration_values[CALIBRATION_SLOT_MELT_FACTOR];
    calibration_factors_out->max_surf_pond_mm = calibration_values[CALIBRATION_SLOT_MAX_SURF_POND_MM];
}

/*
 * Export key `CROP_OPTIONS` and `PPR_STATES` enum values directly from compiled
 * C headers so R lookup tables can never drift out of sync with `crop_et.h`.
 */
SEXP c_get_enum_constants(void)
{
    /* Canonical crop names paired with their compiled C enum integers */
    const char * crop_names[] = {
        "MAIZE_FIELD", "SOYBEANS", "SPRING_WHEAT", "WINTER_WHEAT_FROZEN",
        "BARLEY", "OATS", "ALFALFA_HAY_AVG", "SUNFLOWER", "FLAX",
        "SUGAR_BEET", "BEANS_DRY_PULSES", "POTATO", "SORGHUM_GRAIN",
        "RAPESEED_CANOLA", "PEAS_DRY_SEED", "LENTIL", "SAFFLOWER",
        "MILLET", "GRAZING_PASTURE_ROTATED"
    };
    const int crop_values[] = {
        CROP_MAIZE_FIELD, CROP_SOYBEANS, CROP_SPRING_WHEAT, CROP_WINTER_WHEAT_FROZEN,
        CROP_BARLEY, CROP_OATS, CROP_ALFALFA_HAY_AVG, CROP_SUNFLOWER, CROP_FLAX,
        CROP_SUGAR_BEET, CROP_BEANS_DRY_PULSES, CROP_POTATO, CROP_SORGHUM_GRAIN,
        CROP_RAPESEED_CANOLA, CROP_PEAS_DRY_SEED, CROP_LENTIL, CROP_SAFFLOWER,
        CROP_MILLET, CROP_GRAZING_PASTURE_ROTATED
    };
    int crop_count = (int)(sizeof(crop_values) / sizeof(crop_values[0]));

    /* Canonical PPR state abbreviations paired with their compiled C enum integers */
    const char * state_names[] = { "IA", "MN", "MT", "NE", "ND", "SD" };
    const int state_values[] = {
        IOWA, MINNESOTA, MONTANA, NEBRASKA, NORTH_DAKOTA, SOUTH_DAKOTA
    };
    int state_count = (int)(sizeof(state_values) / sizeof(state_values[0]));

    /* Build named R integer vector for crop enum constants */
    SEXP crops_vector = PROTECT(allocVector(INTSXP, crop_count));
    SEXP crops_names  = PROTECT(allocVector(STRSXP, crop_count));
    for (int crop_index = 0; crop_index < crop_count; crop_index++) {
        INTEGER(crops_vector)[crop_index] = crop_values[crop_index];
        SET_STRING_ELT(crops_names, crop_index, mkChar(crop_names[crop_index]));
    }
    setAttrib(crops_vector, R_NamesSymbol, crops_names);

    /* Build named R integer vector for state enum constants */
    SEXP states_vector = PROTECT(allocVector(INTSXP, state_count));
    SEXP states_names  = PROTECT(allocVector(STRSXP, state_count));
    for (int state_index = 0; state_index < state_count; state_index++) {
        INTEGER(states_vector)[state_index] = state_values[state_index];
        SET_STRING_ELT(states_names, state_index, mkChar(state_names[state_index]));
    }
    setAttrib(states_vector, R_NamesSymbol, states_names);

    /* Bundle crop and state vectors into a two-element named R list */
    SEXP result_list  = PROTECT(allocVector(VECSXP, ENUM_RESULT_FIELD_COUNT));
    SEXP result_names = PROTECT(allocVector(STRSXP, ENUM_RESULT_FIELD_COUNT));
    SET_VECTOR_ELT(result_list, ENUM_RESULT_CROPS_SLOT, crops_vector);
    SET_VECTOR_ELT(result_list, ENUM_RESULT_STATES_SLOT, states_vector);
    SET_STRING_ELT(result_names, ENUM_RESULT_CROPS_SLOT, mkChar(ENUM_FIELD_NAME_CROPS));
    SET_STRING_ELT(result_names, ENUM_RESULT_STATES_SLOT, mkChar(ENUM_FIELD_NAME_STATES));
    setAttrib(result_list, R_NamesSymbol, result_names);

    UNPROTECT(ENUM_RESULT_PROTECT_COUNT);
    return result_list;
}

/*
 * Run a daily single-column water-balance simulation (tiled or untiled) with
 * caller-supplied tile geometry and initial soil moisture.
 * Returns a named R list: zone_one_moisture, zone_two_moisture,
 * water_table_depth_meters, snow_water_equivalent_mm, crop_coefficient,
 * surface_water_mm, tile_flow_mm, deep_percolation_mm, evaporation_loss_mm,
 * transpiration_loss_mm, surface_runoff_mm.
 */
SEXP c_simulate_column(
    SEXP precipitation_mm_sexp,
    SEXP min_temp_celsius_sexp,
    SEXP max_temp_celsius_sexp,
    SEXP day_of_year_sexp,
    SEXP crop_enum_sexp,
    SEXP wilting_point_sexp,
    SEXP field_capacity_sexp,
    SEXP saturation_sexp,
    SEXP ksat_um_per_second_sexp,
    SEXP latitude_degrees_sexp,
    SEXP longitude_degrees_sexp,
    SEXP state_enum_sexp,
    SEXP is_tiled_sexp,
    SEXP drain_depth_mm_sexp,
    SEXP drain_spacing_mm_sexp,
    SEXP equivalent_depth_mm_sexp,
    SEXP initial_relative_field_capacity_sexp,
    SEXP calibration_factors_sexp
) {
    /* Validate that all daily forcing vectors share the same length */
    int day_count = length(precipitation_mm_sexp);
    if (length(min_temp_celsius_sexp) != day_count ||
        length(max_temp_celsius_sexp) != day_count ||
        length(day_of_year_sexp) != day_count ||
        length(crop_enum_sexp) != day_count) {
        error("Daily forcing vectors (precipitation, min/max temperature, day_of_year, crop) must have equal length.");
    }

    /* Extract pointers to daily meteorological and crop forcing arrays */
    const double * precipitation_mm_values = REAL(precipitation_mm_sexp);
    const double * min_temp_celsius_values = REAL(min_temp_celsius_sexp);
    const double * max_temp_celsius_values = REAL(max_temp_celsius_sexp);
    const int    * day_of_year_values      = INTEGER(day_of_year_sexp);
    const int    * crop_enum_values        = INTEGER(crop_enum_sexp);

    /* Initialize soil hydraulic parameters and starting water balance state */
    zone_parameters zone_params;
    soil_column_state soil_state;
    initialize_soil_column_from_r(
        wilting_point_sexp,
        field_capacity_sexp,
        saturation_sexp,
        ksat_um_per_second_sexp,
        asReal(initial_relative_field_capacity_sexp),
        &zone_params,
        &soil_state
    );

    /* Assemble geographic locality, tile-drainage geometry, and calibration factor structs */
    locality_data locality = {
        .lat_deg  = asReal(latitude_degrees_sexp),
        .long_deg = asReal(longitude_degrees_sexp),
        .state    = (PPR_STATES)asInteger(state_enum_sexp)
    };
    tile_geometry drainage_geometry = {
        .r_outer = TILE_RADIUS,
        .r_eff   = TILE_R_EFF,
        .d_cl    = asReal(drain_depth_mm_sexp),
        .d_eq    = asReal(equivalent_depth_mm_sexp),
        .l_space = asReal(drain_spacing_mm_sexp),
        .tiled   = (asLogical(is_tiled_sexp) == TRUE)
    };
    calibration_factors model_calibration_factors;
    initialize_calibration_factors_from_r(calibration_factors_sexp, &model_calibration_factors);

    /* Allocate protected R output vectors for daily states and inspection fluxes */
    SEXP zone_one_moisture_sexp     = PROTECT(allocVector(REALSXP, day_count));
    SEXP zone_two_moisture_sexp     = PROTECT(allocVector(REALSXP, day_count));
    SEXP water_table_depth_m_sexp   = PROTECT(allocVector(REALSXP, day_count));
    SEXP snow_water_eq_mm_sexp      = PROTECT(allocVector(REALSXP, day_count));
    SEXP crop_coefficient_sexp      = PROTECT(allocVector(REALSXP, day_count));
    SEXP surface_water_mm_sexp      = PROTECT(allocVector(REALSXP, day_count));
    SEXP tile_flow_mm_sexp          = PROTECT(allocVector(REALSXP, day_count));
    SEXP deep_percolation_mm_sexp   = PROTECT(allocVector(REALSXP, day_count));
    SEXP evaporation_loss_mm_sexp   = PROTECT(allocVector(REALSXP, day_count));
    SEXP transpiration_loss_mm_sexp = PROTECT(allocVector(REALSXP, day_count));
    SEXP surface_runoff_mm_sexp     = PROTECT(allocVector(REALSXP, day_count));

    double * zone_one_moisture_out     = REAL(zone_one_moisture_sexp);
    double * zone_two_moisture_out     = REAL(zone_two_moisture_sexp);
    double * water_table_depth_m_out   = REAL(water_table_depth_m_sexp);
    double * snow_water_eq_mm_out      = REAL(snow_water_eq_mm_sexp);
    double * crop_coefficient_out      = REAL(crop_coefficient_sexp);
    double * surface_water_mm_out      = REAL(surface_water_mm_sexp);
    double * tile_flow_mm_out          = REAL(tile_flow_mm_sexp);
    double * deep_percolation_mm_out   = REAL(deep_percolation_mm_sexp);
    double * evaporation_loss_mm_out   = REAL(evaporation_loss_mm_sexp);
    double * transpiration_loss_mm_out = REAL(transpiration_loss_mm_sexp);
    double * surface_runoff_mm_out     = REAL(surface_runoff_mm_sexp);

    /* Precompute zone thicknesses in millimeters to convert storage to volumetric moisture */
    double zone_one_thickness_mm = (double)(
        zone_params.lower_depth_mm[ZONE_1_INDEX] - zone_params.upper_depth_mm[ZONE_1_INDEX]
    );
    double zone_two_thickness_mm = (double)(
        zone_params.lower_depth_mm[ZONE_2_INDEX] - zone_params.upper_depth_mm[ZONE_2_INDEX]
    );

    /* Step the hydrology engine forward one day at a time and record states & fluxes */
    inspection_vals daily_inspection_vals;
    for (int day_index = 0; day_index < day_count; day_index++) {
        environ_update daily_forcing = {
            .precip_mm     = precipitation_mm_values[day_index],
            .min_temp_degC = min_temp_celsius_values[day_index],
            .max_temp_degC = max_temp_celsius_values[day_index],
            .day_of_year   = day_of_year_values[day_index],
            .crop          = (CROP_OPTIONS)crop_enum_values[day_index]
        };

        process_water_state(
            &soil_state,
            &daily_forcing,
            &drainage_geometry,
            &locality,
            &model_calibration_factors,
            &daily_inspection_vals
        );

        zone_one_moisture_out[day_index]     = soil_state.zone_water_mm[ZONE_1_INDEX] / zone_one_thickness_mm;
        zone_two_moisture_out[day_index]     = soil_state.zone_water_mm[ZONE_2_INDEX] / zone_two_thickness_mm;
        water_table_depth_m_out[day_index]   = get_water_table_depth_mm(&soil_state, NULL) / MM_PER_M;
        snow_water_eq_mm_out[day_index]      = soil_state.snow_water_eq_mm;
        crop_coefficient_out[day_index]      = kc_interp(
            locality.state, daily_forcing.crop, daily_forcing.day_of_year
        );
        surface_water_mm_out[day_index]      = soil_state.surface_water_mm;
        tile_flow_mm_out[day_index]          = daily_inspection_vals.tile_flow_mm;
        deep_percolation_mm_out[day_index]   = daily_inspection_vals.deep_perc_mm;
        evaporation_loss_mm_out[day_index]   = daily_inspection_vals.evap_loss_mm;
        transpiration_loss_mm_out[day_index] = daily_inspection_vals.tran_loss_mm;
        surface_runoff_mm_out[day_index]     = daily_inspection_vals.surf_loss_mm;
    }

    /* Package daily output vectors into a named R list */
    SEXP result_list  = PROTECT(allocVector(VECSXP, SIMULATE_RESULT_FIELD_COUNT));
    SEXP result_names = PROTECT(allocVector(STRSXP, SIMULATE_RESULT_FIELD_COUNT));

    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_ZONE_ONE_MOISTURE,  zone_one_moisture_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_ZONE_TWO_MOISTURE,  zone_two_moisture_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_WATER_TABLE_DEPTH,  water_table_depth_m_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_SNOW_WATER_EQ,      snow_water_eq_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_CROP_COEFFICIENT,   crop_coefficient_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_SURFACE_WATER,      surface_water_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_TILE_FLOW,          tile_flow_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_DEEP_PERCOLATION,   deep_percolation_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_EVAPORATION_LOSS,   evaporation_loss_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_TRANSPIRATION_LOSS, transpiration_loss_mm_sexp);
    SET_VECTOR_ELT(result_list, SIMULATE_SLOT_SURFACE_RUNOFF,     surface_runoff_mm_sexp);

    SET_STRING_ELT(result_names, SIMULATE_SLOT_ZONE_ONE_MOISTURE,  mkChar(SIMULATE_FIELD_ZONE_ONE_MOISTURE));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_ZONE_TWO_MOISTURE,  mkChar(SIMULATE_FIELD_ZONE_TWO_MOISTURE));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_WATER_TABLE_DEPTH,  mkChar(SIMULATE_FIELD_WATER_TABLE_DEPTH));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_SNOW_WATER_EQ,      mkChar(SIMULATE_FIELD_SNOW_WATER_EQ));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_CROP_COEFFICIENT,   mkChar(SIMULATE_FIELD_CROP_COEFFICIENT));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_SURFACE_WATER,      mkChar(SIMULATE_FIELD_SURFACE_WATER));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_TILE_FLOW,          mkChar(SIMULATE_FIELD_TILE_FLOW));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_DEEP_PERCOLATION,   mkChar(SIMULATE_FIELD_DEEP_PERCOLATION));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_EVAPORATION_LOSS,   mkChar(SIMULATE_FIELD_EVAPORATION_LOSS));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_TRANSPIRATION_LOSS, mkChar(SIMULATE_FIELD_TRANSPIRATION_LOSS));
    SET_STRING_ELT(result_names, SIMULATE_SLOT_SURFACE_RUNOFF,     mkChar(SIMULATE_FIELD_SURFACE_RUNOFF));
    setAttrib(result_list, R_NamesSymbol, result_names);

    UNPROTECT(SIMULATE_RESULT_PROTECT_COUNT);
    return result_list;
}

/*
 * Direct R wrapper around `create_td_ud_timeline()` for paired tiled vs. undrained runs.
 * Returns a named R list: surface_saturation_delta, water_table_depth_delta_meters.
 */
SEXP c_create_td_ud_timeline(
    SEXP precipitation_mm_sexp,
    SEXP min_temp_celsius_sexp,
    SEXP max_temp_celsius_sexp,
    SEXP day_of_year_sexp,
    SEXP crop_enum_sexp,
    SEXP wilting_point_sexp,
    SEXP field_capacity_sexp,
    SEXP saturation_sexp,
    SEXP ksat_um_per_second_sexp,
    SEXP latitude_degrees_sexp,
    SEXP longitude_degrees_sexp,
    SEXP state_enum_sexp,
    SEXP initial_relative_field_capacity_sexp,
    SEXP calibration_factors_sexp
) {
    /* Validate that all daily forcing vectors share the same length */
    int day_count = length(precipitation_mm_sexp);
    if (length(min_temp_celsius_sexp) != day_count ||
        length(max_temp_celsius_sexp) != day_count ||
        length(day_of_year_sexp) != day_count ||
        length(crop_enum_sexp) != day_count) {
        error("Daily forcing vectors (precipitation, min/max temperature, day_of_year, crop) must have equal length.");
    }

    /* Extract pointers to daily meteorological and crop forcing arrays */
    const double * precipitation_mm_values = REAL(precipitation_mm_sexp);
    const double * min_temp_celsius_values = REAL(min_temp_celsius_sexp);
    const double * max_temp_celsius_values = REAL(max_temp_celsius_sexp);
    const int    * day_of_year_values      = INTEGER(day_of_year_sexp);
    const int    * crop_enum_values        = INTEGER(crop_enum_sexp);

    /* Initialize soil column state and geographic locality */
    zone_parameters zone_params;
    soil_column_state soil_state;
    initialize_soil_column_from_r(
        wilting_point_sexp,
        field_capacity_sexp,
        saturation_sexp,
        ksat_um_per_second_sexp,
        asReal(initial_relative_field_capacity_sexp),
        &zone_params,
        &soil_state
    );
    locality_data locality = {
        .lat_deg  = asReal(latitude_degrees_sexp),
        .long_deg = asReal(longitude_degrees_sexp),
        .state    = (PPR_STATES)asInteger(state_enum_sexp)
    };
    calibration_factors model_calibration_factors;
    initialize_calibration_factors_from_r(calibration_factors_sexp, &model_calibration_factors);

    /* Allocate contiguous input/output buffers required by create_td_ud_timeline() */
    environ_update * daily_forcing_buffer = (environ_update *)malloc((size_t)day_count * sizeof(environ_update));
    wb_outputs     * paired_output_buffer = (wb_outputs *)calloc((size_t)day_count, sizeof(wb_outputs));
    if (!daily_forcing_buffer || !paired_output_buffer) {
        free(daily_forcing_buffer);
        free(paired_output_buffer);
        error("Out of memory allocating %d-day paired timeline buffers.", day_count);
    }

    /* Populate the daily environmental forcing array */
    for (int day_index = 0; day_index < day_count; day_index++) {
        daily_forcing_buffer[day_index].precip_mm     = precipitation_mm_values[day_index];
        daily_forcing_buffer[day_index].min_temp_degC = min_temp_celsius_values[day_index];
        daily_forcing_buffer[day_index].max_temp_degC = max_temp_celsius_values[day_index];
        daily_forcing_buffer[day_index].day_of_year   = day_of_year_values[day_index];
        daily_forcing_buffer[day_index].crop          = (CROP_OPTIONS)crop_enum_values[day_index];
    }

    /* Execute paired tiled vs. undrained simulation in C */
    create_td_ud_timeline(
        day_count,
        &soil_state,
        daily_forcing_buffer,
        &locality,
        paired_output_buffer,
        &model_calibration_factors
    );

    /* Copy contrast metrics into protected R numeric vectors */
    SEXP surface_sat_delta_sexp = PROTECT(allocVector(REALSXP, day_count));
    SEXP water_table_delta_sexp = PROTECT(allocVector(REALSXP, day_count));
    double * surface_sat_delta_out = REAL(surface_sat_delta_sexp);
    double * water_table_delta_out = REAL(water_table_delta_sexp);

    for (int day_index = 0; day_index < day_count; day_index++) {
        surface_sat_delta_out[day_index] = paired_output_buffer[day_index].surf_sat_delt;
        water_table_delta_out[day_index] = paired_output_buffer[day_index].table_d_delt_m;
    }

    /* Release temporary heap buffers now that outputs reside in R memory */
    free(daily_forcing_buffer);
    free(paired_output_buffer);

    /* Package contrast vectors into a two-element named R list */
    SEXP result_list  = PROTECT(allocVector(VECSXP, TIMELINE_RESULT_FIELD_COUNT));
    SEXP result_names = PROTECT(allocVector(STRSXP, TIMELINE_RESULT_FIELD_COUNT));

    SET_VECTOR_ELT(result_list, TIMELINE_SLOT_SURFACE_SAT_DELTA, surface_sat_delta_sexp);
    SET_VECTOR_ELT(result_list, TIMELINE_SLOT_WATER_TABLE_DELTA, water_table_delta_sexp);
    SET_STRING_ELT(result_names, TIMELINE_SLOT_SURFACE_SAT_DELTA, mkChar(TIMELINE_FIELD_SURFACE_SAT_DELTA));
    SET_STRING_ELT(result_names, TIMELINE_SLOT_WATER_TABLE_DELTA, mkChar(TIMELINE_FIELD_WATER_TABLE_DELTA));
    setAttrib(result_list, R_NamesSymbol, result_names);

    UNPROTECT(TIMELINE_RESULT_PROTECT_COUNT);
    return result_list;
}

/* Native `.Call` routine registration table exposed to R */
static const R_CallMethodDef REGISTERED_CALL_ROUTINES[] = {
    {"c_get_enum_constants",    (DL_FUNC)(void (*)(void)) &c_get_enum_constants,    CALL_ARGS_GET_ENUM_CONSTANTS},
    {"c_simulate_column",       (DL_FUNC)(void (*)(void)) &c_simulate_column,       CALL_ARGS_SIMULATE_COLUMN},
    {"c_create_td_ud_timeline", (DL_FUNC)(void (*)(void)) &c_create_td_ud_timeline, CALL_ARGS_CREATE_TIMELINE},
    {NULL, NULL, 0}
};

/* Shared library initialization hook invoked automatically by R `dyn.load()` */
void R_init_water_balance_r(DllInfo * shared_library_info)
{
    R_registerRoutines(shared_library_info, NULL, REGISTERED_CALL_ROUTINES, NULL, NULL);
    R_useDynamicSymbols(shared_library_info, FALSE);
}
