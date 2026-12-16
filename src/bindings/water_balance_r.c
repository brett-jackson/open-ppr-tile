#include <R.h>
#include <Rinternals.h>
#include <R_ext/Rdynload.h>
#include <stdlib.h>
#include <stdbool.h>
#include "water_balance.h"
#include "crop_et.h"
#include "constants.h"

/*
 * Helper: populate zone_parameters and initial soil_column_state from R vectors.
 * wp, fc, sat are volumetric fractions (m^3/m^3), ksat_um_s is in um/s (NRCS ksat_r).
 */
static void init_soil_from_r(
    SEXP s_wp, SEXP s_fc, SEXP s_sat, SEXP s_ksat_um_s,
    double init_rel_fc,
    zone_parameters * zp,
    soil_column_state * st
) {
    if (length(s_wp) != ZONE_COUNT || length(s_fc) != ZONE_COUNT ||
        length(s_sat) != ZONE_COUNT || length(s_ksat_um_s) != ZONE_COUNT) {
        error("Soil vectors (wp, fc, sat, ksat_um_s) must each have length %d.", ZONE_COUNT);
    }
    const double * wp   = REAL(s_wp);
    const double * fc   = REAL(s_fc);
    const double * sat  = REAL(s_sat);
    const double * ksat = REAL(s_ksat_um_s);

    zp->upper_depth_mm[ZONE_1_INDEX] = ZONE_1_HI_MM;
    zp->lower_depth_mm[ZONE_1_INDEX] = ZONE_1_LO_MM;
    zp->upper_depth_mm[ZONE_2_INDEX] = ZONE_2_HI_MM;
    zp->lower_depth_mm[ZONE_2_INDEX] = ZONE_2_LO_MM;
    zp->zone_count = ZONE_COUNT;

    for (int z = 0; z < ZONE_COUNT; z++) {
        zp->v_wilt_point[z] = wp[z];
        zp->v_field_cap[z]  = fc[z];
        zp->v_saturated[z]  = sat[z];
        zp->k_saturated[z]  = ksat[z];
    }

    st->zone_params      = zp;
    st->surface_water_mm = 0.0;
    st->snow_water_eq_mm = 0.0;
    for (int z = 0; z < ZONE_COUNT; z++) {
        double h_mm = (double)(zp->lower_depth_mm[z] - zp->upper_depth_mm[z]);
        double v_init = zp->v_wilt_point[z] + init_rel_fc * (zp->v_field_cap[z] - zp->v_wilt_point[z]);
        st->zone_water_mm[z] = v_init * h_mm;
    }
}

/*
 * Return key CROP_OPTIONS & PPR_STATES enum values directly from compiled headers
 * so R mappings can never drift out of sync with crop_et.h.
 */
SEXP c_get_enum_constants(void)
{
    const char * crop_names[] = {
        "MAIZE_FIELD", "SOYBEANS", "SPRING_WHEAT", "WINTER_WHEAT_FROZEN",
        "BARLEY", "OATS", "ALFALFA_HAY_AVG", "SUNFLOWER", "FLAX",
        "SUGAR_BEET", "BEANS_DRY_PULSES", "POTATO", "SORGHUM_GRAIN",
        "RAPESEED_CANOLA", "PEAS_DRY_SEED", "LENTIL", "SAFFLOWER",
        "MILLET", "GRAZING_PASTURE_ROTATED"
    };
    const int crop_vals[] = {
        CROP_MAIZE_FIELD, CROP_SOYBEANS, CROP_SPRING_WHEAT, CROP_WINTER_WHEAT_FROZEN,
        CROP_BARLEY, CROP_OATS, CROP_ALFALFA_HAY_AVG, CROP_SUNFLOWER, CROP_FLAX,
        CROP_SUGAR_BEET, CROP_BEANS_DRY_PULSES, CROP_POTATO, CROP_SORGHUM_GRAIN,
        CROP_RAPESEED_CANOLA, CROP_PEAS_DRY_SEED, CROP_LENTIL, CROP_SAFFLOWER,
        CROP_MILLET, CROP_GRAZING_PASTURE_ROTATED
    };
    int n_crops = (int)(sizeof(crop_vals) / sizeof(crop_vals[0]));

    const char * state_names[] = { "IA", "MN", "MT", "NE", "ND", "SD" };
    const int state_vals[] = { IOWA, MINNESOTA, MONTANA, NEBRASKA, NORTH_DAKOTA, SOUTH_DAKOTA };
    int n_states = (int)(sizeof(state_vals) / sizeof(state_vals[0]));

    SEXP crops_vec = PROTECT(allocVector(INTSXP, n_crops));
    SEXP crops_nm  = PROTECT(allocVector(STRSXP, n_crops));
    for (int i = 0; i < n_crops; i++) {
        INTEGER(crops_vec)[i] = crop_vals[i];
        SET_STRING_ELT(crops_nm, i, mkChar(crop_names[i]));
    }
    setAttrib(crops_vec, R_NamesSymbol, crops_nm);

    SEXP states_vec = PROTECT(allocVector(INTSXP, n_states));
    SEXP states_nm  = PROTECT(allocVector(STRSXP, n_states));
    for (int i = 0; i < n_states; i++) {
        INTEGER(states_vec)[i] = state_vals[i];
        SET_STRING_ELT(states_nm, i, mkChar(state_names[i]));
    }
    setAttrib(states_vec, R_NamesSymbol, states_nm);

    SEXP out    = PROTECT(allocVector(VECSXP, 2));
    SEXP out_nm = PROTECT(allocVector(STRSXP, 2));
    SET_VECTOR_ELT(out, 0, crops_vec);
    SET_VECTOR_ELT(out, 1, states_vec);
    SET_STRING_ELT(out_nm, 0, mkChar("crops"));
    SET_STRING_ELT(out_nm, 1, mkChar("states"));
    setAttrib(out, R_NamesSymbol, out_nm);

    UNPROTECT(6);
    return out;
}

/*
 * Single-column daily water-balance simulation (tiled or untiled, configurable tile geometry).
 * Returns named list: theta1, theta2, wt_depth_m, swe_mm, kc.
 */
SEXP c_simulate_column(
    SEXP s_prcp_mm, SEXP s_tmin_c, SEXP s_tmax_c, SEXP s_doy, SEXP s_crop,
    SEXP s_wp, SEXP s_fc, SEXP s_sat, SEXP s_ksat_um_s,
    SEXP s_lat_deg, SEXP s_lon_deg, SEXP s_state,
    SEXP s_tiled, SEXP s_d_cl_mm, SEXP s_l_space_mm, SEXP s_d_eq_mm,
    SEXP s_init_rel_fc
) {
    int n = length(s_prcp_mm);
    if (length(s_tmin_c) != n || length(s_tmax_c) != n ||
        length(s_doy) != n || length(s_crop) != n) {
        error("Daily forcing vectors (prcp_mm, tmin_c, tmax_c, doy, crop) must have equal length.");
    }

    const double * prcp = REAL(s_prcp_mm);
    const double * tmin = REAL(s_tmin_c);
    const double * tmax = REAL(s_tmax_c);
    const int    * doy  = INTEGER(s_doy);
    const int    * crop = INTEGER(s_crop);

    zone_parameters zp;
    soil_column_state st;
    init_soil_from_r(s_wp, s_fc, s_sat, s_ksat_um_s, asReal(s_init_rel_fc), &zp, &st);

    locality_data loc = {
        .lat_deg  = asReal(s_lat_deg),
        .long_deg = asReal(s_lon_deg),
        .state    = (PPR_STATES)asInteger(s_state)
    };

    tile_geometry geom = {
        .r_outer = TILE_RADIUS,
        .r_eff   = TILE_R_EFF,
        .d_cl    = asReal(s_d_cl_mm),
        .d_eq    = asReal(s_d_eq_mm),
        .l_space = asReal(s_l_space_mm),
        .tiled   = (asLogical(s_tiled) == TRUE)
    };

    SEXP out_t1  = PROTECT(allocVector(REALSXP, n));
    SEXP out_t2  = PROTECT(allocVector(REALSXP, n));
    SEXP out_wt  = PROTECT(allocVector(REALSXP, n));
    SEXP out_swe = PROTECT(allocVector(REALSXP, n));
    SEXP out_kc  = PROTECT(allocVector(REALSXP, n));

    double * p_t1  = REAL(out_t1);
    double * p_t2  = REAL(out_t2);
    double * p_wt  = REAL(out_wt);
    double * p_swe = REAL(out_swe);
    double * p_kc  = REAL(out_kc);

    double h1 = (double)(zp.lower_depth_mm[0] - zp.upper_depth_mm[0]);
    double h2 = (double)(zp.lower_depth_mm[1] - zp.upper_depth_mm[1]);

    for (int i = 0; i < n; i++) {
        environ_update env = {
            .precip_mm     = prcp[i],
            .min_temp_degC = tmin[i],
            .max_temp_degC = tmax[i],
            .day_of_year   = doy[i],
            .crop          = (CROP_OPTIONS)crop[i]
        };
        process_water_state(&st, &env, &geom, &loc);
        p_t1[i]  = st.zone_water_mm[0] / h1;
        p_t2[i]  = st.zone_water_mm[1] / h2;
        p_wt[i]  = get_water_table_depth_mm(&st, NULL) / MM_PER_M;
        p_swe[i] = st.snow_water_eq_mm;
        p_kc[i]  = kc_interp(loc.state, env.crop, env.day_of_year);
    }

    SEXP res    = PROTECT(allocVector(VECSXP, 5));
    SEXP res_nm = PROTECT(allocVector(STRSXP, 5));
    SET_VECTOR_ELT(res, 0, out_t1);
    SET_VECTOR_ELT(res, 1, out_t2);
    SET_VECTOR_ELT(res, 2, out_wt);
    SET_VECTOR_ELT(res, 3, out_swe);
    SET_VECTOR_ELT(res, 4, out_kc);
    SET_STRING_ELT(res_nm, 0, mkChar("theta1"));
    SET_STRING_ELT(res_nm, 1, mkChar("theta2"));
    SET_STRING_ELT(res_nm, 2, mkChar("wt_depth_m"));
    SET_STRING_ELT(res_nm, 3, mkChar("swe_mm"));
    SET_STRING_ELT(res_nm, 4, mkChar("kc"));
    setAttrib(res, R_NamesSymbol, res_nm);

    UNPROTECT(7);
    return res;
}

/*
 * Direct R wrapper around create_td_ud_timeline() for paired tiled/undrained quarter runs.
 * Returns named list: surf_sat_delt, table_d_delt_m.
 */
SEXP c_create_td_ud_timeline(
    SEXP s_prcp_mm, SEXP s_tmin_c, SEXP s_tmax_c, SEXP s_doy, SEXP s_crop,
    SEXP s_wp, SEXP s_fc, SEXP s_sat, SEXP s_ksat_um_s,
    SEXP s_lat_deg, SEXP s_lon_deg, SEXP s_state,
    SEXP s_init_rel_fc
) {
    int n = length(s_prcp_mm);
    if (length(s_tmin_c) != n || length(s_tmax_c) != n ||
        length(s_doy) != n || length(s_crop) != n) {
        error("Daily forcing vectors must have equal length.");
    }

    const double * prcp = REAL(s_prcp_mm);
    const double * tmin = REAL(s_tmin_c);
    const double * tmax = REAL(s_tmax_c);
    const int    * doy  = INTEGER(s_doy);
    const int    * crop = INTEGER(s_crop);

    zone_parameters zp;
    soil_column_state st;
    init_soil_from_r(s_wp, s_fc, s_sat, s_ksat_um_s, asReal(s_init_rel_fc), &zp, &st);

    locality_data loc = {
        .lat_deg  = asReal(s_lat_deg),
        .long_deg = asReal(s_lon_deg),
        .state    = (PPR_STATES)asInteger(s_state)
    };

    environ_update * env_arr = (environ_update *)malloc((size_t)n * sizeof(environ_update));
    wb_outputs     * out_arr = (wb_outputs *)calloc((size_t)n, sizeof(wb_outputs));
    if (!env_arr || !out_arr) {
        free(env_arr);
        free(out_arr);
        error("Out of memory allocating %d-day timeline buffers.", n);
    }

    for (int i = 0; i < n; i++) {
        env_arr[i].precip_mm     = prcp[i];
        env_arr[i].min_temp_degC = tmin[i];
        env_arr[i].max_temp_degC = tmax[i];
        env_arr[i].day_of_year   = doy[i];
        env_arr[i].crop          = (CROP_OPTIONS)crop[i];
    }

    create_td_ud_timeline(n, &st, env_arr, &loc, out_arr);

    SEXP out_surf = PROTECT(allocVector(REALSXP, n));
    SEXP out_wt   = PROTECT(allocVector(REALSXP, n));
    double * p_surf = REAL(out_surf);
    double * p_wt   = REAL(out_wt);
    for (int i = 0; i < n; i++) {
        p_surf[i] = out_arr[i].surf_sat_delt;
        p_wt[i]   = out_arr[i].table_d_delt_m;
    }

    free(env_arr);
    free(out_arr);

    SEXP res    = PROTECT(allocVector(VECSXP, 2));
    SEXP res_nm = PROTECT(allocVector(STRSXP, 2));
    SET_VECTOR_ELT(res, 0, out_surf);
    SET_VECTOR_ELT(res, 1, out_wt);
    SET_STRING_ELT(res_nm, 0, mkChar("surf_sat_delt"));
    SET_STRING_ELT(res_nm, 1, mkChar("table_d_delt_m"));
    setAttrib(res, R_NamesSymbol, res_nm);

    UNPROTECT(4);
    return res;
}

static const R_CallMethodDef CallEntries[] = {
    {"c_get_enum_constants",    (DL_FUNC)(void (*)(void)) &c_get_enum_constants,    0},
    {"c_simulate_column",       (DL_FUNC)(void (*)(void)) &c_simulate_column,       17},
    {"c_create_td_ud_timeline", (DL_FUNC)(void (*)(void)) &c_create_td_ud_timeline, 13},
    {NULL, NULL, 0}
};

void R_init_water_balance_r(DllInfo * dll)
{
    R_registerRoutines(dll, NULL, CallEntries, NULL, NULL);
    R_useDynamicSymbols(dll, FALSE);
}
