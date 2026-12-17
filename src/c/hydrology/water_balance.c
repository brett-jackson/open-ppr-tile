#include "water_balance.h"
#include "crop_et.h"
#include "constants.h"
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <stdbool.h> 

// Find the saturated fraction of a given zone
double get_saturated_fraction(const soil_column_state * soil_state, int zone)
{
    const zone_parameters * zp = soil_state->zone_params;
    // Calculate zone characteristics
    int zone_h_mm = zp->lower_depth_mm[zone] - zp->upper_depth_mm[zone];
    double fc_mm  = zp->v_field_cap[zone] * zone_h_mm;
    double sat_mm = zp->v_saturated[zone] * zone_h_mm;

    // Find the level of the water table implied by the proportion of saturation above the field capacity 
    double max_above_fc_mm = fmax(FLOAT_EPS, sat_mm - fc_mm); // Denominator for fraction, made safe against DBZ
    double now_above_fc_mm = fmax(0.0, soil_state->zone_water_mm[zone] - fc_mm); // Saturation water mm
    double saturated_fract  = fmin(fmax(0.0,now_above_fc_mm/max_above_fc_mm),1.0);
    if(saturated_fract >= (1.0 - FLOAT_EPS)) saturated_fract = 1.0;
    return saturated_fract;
}

// Find water table depth
double get_water_table_depth_mm(const soil_column_state * soil_state, int * zone_ptr)
{
    const zone_parameters * zp = soil_state->zone_params;
    double wt_depth_mm = (double)zp->lower_depth_mm[zp->zone_count - 1]; // Initialize with lowest possible table depth
    int zone;
    for(zone = zp->zone_count - 1; zone >= 0; zone --)
    {
        // Find saturated fraction of this zone.
        double saturated_fract = get_saturated_fraction(soil_state, zone);

        // Shift water table to new maximum depth from surface
        int zone_h_mm = zp->lower_depth_mm[zone] - zp->upper_depth_mm[zone];
        wt_depth_mm -= saturated_fract * zone_h_mm;

        // Short circuit if water table is found
        if(saturated_fract < (1.0 - FLOAT_EPS)) // If the water table line is not at or above the top of this zone, claim success
        {
            break;
        }
    }
    if (zone_ptr) *zone_ptr = zone; // Save off zone in case useful. Will be -1 if water table is above surface.

    return wt_depth_mm;
}

// Calculate daily snow melt in mm
void process_snow_melt(soil_column_state * soil_state, const environ_update * environ, const double melt_threshold_deg_C, const double melt_factor)
{
    double max_snow_melt_mm = 0.0;
    double mean_temp_degC   = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    double delta_temp_degC  = mean_temp_degC - melt_threshold_deg_C; // Amount daily temp is above melt threshold on average

    // Calculate snow melt above threshold
    if(delta_temp_degC > 0.0 && mean_temp_degC> 0.0)
    {
        max_snow_melt_mm = melt_factor*delta_temp_degC;
    }

    // Update pre-infiltration surface water and snow water equivalent
    soil_state->surface_water_mm += fmin(max_snow_melt_mm, soil_state->snow_water_eq_mm); // New surface water from snow is, at most, the SWE state
    soil_state->snow_water_eq_mm -= fmin(max_snow_melt_mm, soil_state->snow_water_eq_mm); // Snow melt is, at most, the SWE state
    if(soil_state->snow_water_eq_mm < 0.0) // Can't be negative, protect against any float problems that I don't anticipate
    {
        soil_state->snow_water_eq_mm = 0.0;
    }

}

// Adjusts current snow water equivalent, return liquid water inputs in mm from liquid precip and snowmelt
void process_precipitation(soil_column_state * soil_state, const environ_update * environ)
{
    // Calculate change in SWE. Can explore intraday temperature variations eventually, but this suffices for now.
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if(mean_temp_degC <= 0.0) // All precip in freezing mean daily temperatures added as snow water equivalent
    {
        soil_state->snow_water_eq_mm += environ->precip_mm;
        soil_state->snow_water_eq_mm += soil_state->surface_water_mm; // Freeze surface water
        soil_state->surface_water_mm = 0.0;
    }
    else // Mean temp greater than 0.0
    {
        soil_state->surface_water_mm += environ->precip_mm; // Liquid water available for infiltration
    }
}

// Get infiltration and runoff using current surface water state
void process_infiltration(soil_column_state * soil_state, const calibration_factors * cal_factors)
{
    // Convenient pointer for zone parameters
    zone_parameters * zone_params = soil_state->zone_params;
    // Calculate infiltration per zone.
    // Infiltration is calculated only on excess above saturation.
    double excess_water_mm = soil_state->surface_water_mm;
    soil_state->surface_water_mm = 0.0; // Conserve the water, don't let it double accidentally
    for(uint8_t zone = 0; zone < zone_params->zone_count && excess_water_mm > 0.0; zone++)
    {
        // Get zone height, mm
        int zone_height_mm = zone_params->lower_depth_mm[zone] - zone_params->upper_depth_mm[zone];
        if(zone_height_mm <= 0)
        {
            fprintf(stderr, "Error: zone height must be positive\n");
            return;
        }
        // Find how much water this zone can conduct during this timestep, mm per day
        double rate_cap_mm   = zone_params->k_saturated[zone] * cal_factors->ksat_scale * (S_PER_DAY/UM_PER_MM);
        // Get saturation capacity of zone, mm equivalent
        double sat_cap_mm    = zone_params->v_saturated[zone] * (zone_height_mm);
        // Water that can be added before full saturation
        double gap_to_sat_mm = fmax(0.0, sat_cap_mm - soil_state->zone_water_mm[zone]);

        // Find how much water infiltrates, which may be limited by conductivity or availability
        double water_in_mm   = fmin(rate_cap_mm, excess_water_mm);
        // Find how much water is rate limited
        double rejected_mm = excess_water_mm - water_in_mm;
        // Find how much water is absorbed below saturation point
        double absorbed_mm = fmin(water_in_mm, gap_to_sat_mm);

        // Send rate limited water back to surface
        soil_state->surface_water_mm += rejected_mm;
        // Add absorbed water to zone water
        soil_state->zone_water_mm[zone] += absorbed_mm;
        // The rest is excess, and will continue to next zone.
        excess_water_mm = water_in_mm - absorbed_mm;
    }
    // Leftover excess couldn't find a zone to reside in, never made it below the surface
    soil_state->surface_water_mm += excess_water_mm;
}

// I would love to use Richards' equation for this, but it isn't justified by the time resolution (even at 1 hour probably)
// Process water above field capacity
void process_percolation(soil_column_state * soil_state, const environ_update * environ, const calibration_factors * cal_factors, inspection_vals * insp_vals)
{
    // Convenient pointer for zone parameters
    const zone_parameters * zp = soil_state->zone_params;
    // Short circuit if frozen, for now
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if(mean_temp_degC <= 0.0) return;
    for(uint8_t zone = 0; zone < zp->zone_count; zone++)
    {
        // Get zone height, mm
        int zone_height_mm = zp->lower_depth_mm[zone] - zp->upper_depth_mm[zone];
        if(zone_height_mm <= 0)
        {
            fprintf(stderr, "Error: zone height must be positive\n");
            return;
        }
        // Get water in excess of field capacity for zone
        double field_cap_mm = zp->v_field_cap[zone] * zone_height_mm;
        double drainable_mm = fmax(0.0, soil_state->zone_water_mm[zone] - field_cap_mm);
        if (drainable_mm <= 0.0) continue; // Nothing to do
        // Get day's worth of drainage from Neitsch et al., 2011
        double sat_cap_mm   = zp->v_saturated[zone] * zone_height_mm;
        double conduct_mm   = fmax(0.0, zp->k_saturated[zone] * cal_factors->ksat_scale * (S_PER_DAY / UM_PER_MM)); // mm/day
        double drain_cap_mm = fmax(1e-6, sat_cap_mm - field_cap_mm);                               // mm
        double drainage_mm  = drainable_mm * (1.0 - exp(-fmin(20.0, conduct_mm / drain_cap_mm)));  // fmin to prevent divide by tiny number
        // Process percolation out of zone
        if(zone + 1 < zp->zone_count)
        {
            // Find how much drainage the next zone can accept
            int next_zone_height_mm = zp->lower_depth_mm[zone + 1] - zp->upper_depth_mm[zone + 1];
            double next_sat_cap_mm  = zp->v_saturated[zone + 1] * next_zone_height_mm;
            double chargeable_mm    = fmax(0.0, next_sat_cap_mm - soil_state->zone_water_mm[zone + 1]);
            // Perform the percolation
            double percolate_mm = fmin(drainage_mm,chargeable_mm); // Amount that percolates
            soil_state->zone_water_mm[zone]     -= percolate_mm;   // Percolate out of current zone
            soil_state->zone_water_mm[zone + 1] += percolate_mm;   // Percolate into next zone
        } 
        else // Deep drainage into glacial till or whatnot
        {
            // Perform the percolation
            double percolate_mm = fmin(drainage_mm, cal_factors->deep_perc_mm_day); // Amount that percolates
            if(insp_vals) insp_vals->deep_perc_mm = percolate_mm;
            soil_state->zone_water_mm[zone] -= percolate_mm; // Percolate out of current zone
        }
    }

}

// Use Hooghoudt to find tile effect
void process_tile_drainage(soil_column_state * soil_state, const environ_update * environ, const tile_geometry * tile_geom, const calibration_factors * cal_factors, inspection_vals * insp_vals)
{
    // Convenient pointer for zone parameters
    const zone_parameters * zp = soil_state->zone_params;

    // Short circuit if frozen, for now
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if(mean_temp_degC <= 0.0) return;

    // Find water table depth
    int drain_zone = zp->zone_count-1;
    int tbl_zone   = drain_zone;
    double tbl_depth_mm = get_water_table_depth_mm(soil_state, &tbl_zone);
    double hydr_head_mm = tile_geom->d_cl - tbl_depth_mm;
    if(hydr_head_mm <= 0.0) return; // If water table is not above tile, no drainage occurs
    double k_mm_day = zp->k_saturated[drain_zone] * cal_factors->tile_ksat_scale * (S_PER_DAY/UM_PER_MM); // Don't use ksat calibration factor here, it will entangle the effect of tile_ksat_scale

    // Compute Hooghoudt drainage rate
    double hoog_num     = 8.0 * k_mm_day * tile_geom->d_eq * hydr_head_mm +
                          4 * k_mm_day * hydr_head_mm * hydr_head_mm;
    double drain_mm_day = fmin(12.7, // 0.5 inch/day, from Minnesota Drainage Guide, Table 4-2. Also see text in Solution later on same page for pothole context
                          fmax(0.0, hoog_num / (tile_geom->l_space * tile_geom->l_space)));
    
    // Drain water
    int drain_zone_h_mm = zp->lower_depth_mm[drain_zone] - zp->upper_depth_mm[drain_zone];
    double fc_mm        = zp->v_field_cap[drain_zone] * drain_zone_h_mm; // Field capacity for whole drain zone
    double drain_h_mm   = fmax(0.0, zp->lower_depth_mm[drain_zone] - tile_geom->d_cl); // Drain height above bottom
    double sub_sat_mm   = drain_h_mm * fmax(0.0, zp->v_saturated[drain_zone] - zp->v_field_cap[drain_zone]); // Max saturation mm below drain
    double drainable_mm = fmax(0.0, soil_state->zone_water_mm[drain_zone] - (fc_mm + sub_sat_mm)); // All drain zone water, less field capacity part and below-tile saturation.
    double drained_mm   = fmin(drainable_mm, drain_mm_day);
    if(insp_vals) insp_vals->tile_flow_mm = drained_mm;
    soil_state->zone_water_mm[drain_zone] -= drained_mm;
}

// Following FAO-56 and Hargreaves & Samani, 1985
void process_evapotranspiration(soil_column_state * soil_state, const environ_update * environ, const locality_data * locality, const calibration_factors * cal_factors, inspection_vals * insp_vals)
{
    // Exit if frozen
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if (mean_temp_degC <= 0.0 || soil_state->snow_water_eq_mm > 0.0) return;

    // Calculate solar radiation
    double inv_rel_sun_dist = 1.0 + 0.033 * cos(RAD_PER_DAY * environ->day_of_year);  // m
    double solar_dec        = 0.409 * sin(RAD_PER_DAY * environ->day_of_year - 1.39); // Radians
    double latitude         = locality->lat_deg * (RAD_PER_DEG);                      // Radians
    double sunset_hr_ang    = acos(-tan(latitude) * tan(solar_dec));                  // Radians
    double earth_norm_comp  = sunset_hr_ang * sin(latitude)* sin(solar_dec) +         // Probably average daily component of radiation given incidence angle
                              cos(solar_dec) * cos(latitude) * sin(sunset_hr_ang);    //          
    double sol_rad_flux     = SOLAR_FLUX * inv_rel_sun_dist * earth_norm_comp;        // MJ/m^2/day

    // Get reference ET from Hargreaves & Samani, 1985
    double sol_rad_evap   = sol_rad_flux / FLUX_TO_VAP;
    double ref_ET         = fmax(0, 0.0023 * sol_rad_evap * (mean_temp_degC + 17.8) * sqrt(fmax(0.0, environ->max_temp_degC - environ->min_temp_degC)));
    double crop_Kc        = kc_interp(locality->state, environ->crop, environ->day_of_year); //
    double crop_ET        = ref_ET * crop_Kc * cal_factors->et_scale;

    // Get the max height and kc to find difference with bare soil
    const zone_parameters * zp = soil_state->zone_params;
    const KC_ROW * kc_row      = kc_row_lookup(environ->crop);
    double h_max  = kc_row ? kc_row->max_height : 1.0; //
    double kc_mid = kc_row ? kc_row->kc_mid     : 1.15;
    double p_depl = (kc_row && kc_row->p_depl > FLOAT_EPS) ? kc_row->p_depl : 0.55;
    // FAO-56 (76): Exposed soil fractional kc, derived from current kc
    double kc_frac = fmax(0.0, fmin(1.0, (crop_Kc - KC_DEFAULT) / fmax(0.1, kc_mid - KC_DEFAULT)));
    double cover   = fmin(0.90, pow(kc_frac, 1.0 + 0.5 * h_max)); // Estimate fraction of exposed soil
    double evp_max = crop_ET * (1.0 - cover); // Possible evaporation
    double trn_max = crop_ET * cover;         // Possible transpiration
    
    // FAO-56 (73-74): Surface evap from readily evaporable water (REW)
    double zone_1_depth_mm  = zp->lower_depth_mm[0] - zp->upper_depth_mm[0]; // Surface depth
    double zone_1_fc_mm     = zp->v_field_cap[0] * zone_1_depth_mm; // Field capacity mm
    double zone_1_wp_adj_mm = 0.5 * zp->v_wilt_point[0] * zone_1_depth_mm; // (73)
    double zone_1_tew_mm    = fmax(FLOAT_EPS, zone_1_fc_mm - zone_1_wp_adj_mm); // Total evaporable water
    double zone_1_rew_mm    = fmin(9.0, 0.4 * zone_1_tew_mm); // loam/clay-loam FAO-56 Table 19, readily evaporable water
    double max_evap_mm_day  = fmax(0.0, zone_1_fc_mm - soil_state->zone_water_mm[0]); // Water evaporated in day
    double evap_adj_factor  = (max_evap_mm_day <= zone_1_rew_mm) ? 1.0 : fmax(0.0, (zone_1_tew_mm - max_evap_mm_day) / fmax(FLOAT_EPS, zone_1_tew_mm - zone_1_rew_mm)); // Evap reduction coefficient
    double evap_adjusted_mm = fmin(fmax(0.0, soil_state->zone_water_mm[0] - zone_1_wp_adj_mm), evp_max * evap_adj_factor); // Adjusted evap from max, capped by water evaporability

    // FAO-56 (82-84): Root-zone transpiration
    double crop_root_depth_mm = zr_interp(locality->state, environ->crop, environ->day_of_year) * MM_PER_M;// Root depth interpolation, millimeters
    double zone_2_height_mm   = zp->lower_depth_mm[1] - zp->upper_depth_mm[1]; // Zone 2 height
    double zone_2_root_frac   = fmin(fmax(0.0, (crop_root_depth_mm - zp->upper_depth_mm[1]) / zone_2_height_mm), 1.0); // Fraction of zone 2 occupied by root depth
    double zone_2_max_fc_mm   = zp->v_field_cap[1]  * zone_2_height_mm; // Potential water up to field capacity in zone 2
    double zone_2_max_wp_mm   = zp->v_wilt_point[1] * zone_2_height_mm; // Potential water up to weeping point in zone 2
    double zone_2_taw_mm      = fmax(FLOAT_EPS, zone_2_max_fc_mm - zone_2_max_wp_mm) * zone_2_root_frac; // Total available water, modified by expected root depth
    double zone_2_raw_mm      = p_depl * zone_2_taw_mm; // Depletion factor from crop table lookup
    double max_transpire_mm   = fmax(0.0, zone_2_max_fc_mm - soil_state->zone_water_mm[1]); // Depletion from transpiration of root zone mm
    double trans_avail_mod    = 0.0; // RAW modifier for transpiration
    if(max_transpire_mm <= zone_2_raw_mm) // Case where transpiration is not limited by readily available water
    {
        trans_avail_mod = 1.0; // Use up all transpiration potential
    }
    else
    {
        trans_avail_mod = fmax(0.0, (zone_2_taw_mm - max_transpire_mm) / fmax(FLOAT_EPS, zone_2_taw_mm - zone_2_raw_mm)); // Use up all RAW and fractional TAW
    }
    double root_avail_mm = fmin(fmax(0.0, soil_state->zone_water_mm[1] - zone_2_max_wp_mm), fmax(0.0, zone_2_taw_mm - max_transpire_mm)); // Water available to roots, limited by water above weeping potential
    double trans_adj_mm  = fmin(root_avail_mm, trn_max * trans_avail_mod); // Adjusted transpiration from max, capped by root availability

    // FINALLY remove ET for the day
    if(insp_vals) insp_vals->evap_loss_mm = evap_adjusted_mm;
    if(insp_vals) insp_vals->tran_loss_mm = trans_adj_mm;
    soil_state->zone_water_mm[0] -= evap_adjusted_mm;
    soil_state->zone_water_mm[1] -= trans_adj_mm;
}

// Process unsaturated capillary moving into surface zone
void process_capillary_action(soil_column_state * soil_state, const environ_update * environ, const calibration_factors * cal_factors)
{
    // No frozen capillary flow
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if (mean_temp_degC <= 0.0) return;

    // Geometry of first two zones
    const zone_parameters * zp = soil_state->zone_params;
    double zone_1_depth_mm = zp->lower_depth_mm[0] - zp->upper_depth_mm[0];
    double zone_2_depth_mm  = zp->lower_depth_mm[1] - zp->upper_depth_mm[1];
    double zone_center_diff_mm = 0.5 * (zone_1_depth_mm + zone_2_depth_mm); // Distance between center of each zone

    // Volumetric water
    double zone_1_water_vol = soil_state->zone_water_mm[0] / zone_1_depth_mm;
    double zone_2_water_vol = soil_state->zone_water_mm[1] / zone_2_depth_mm;

    // Campbell (1974) matric potential from water volume, solve for b 
    // psi = psi_e * (v / v_sat) ^ -b
    double wp_pressure_kPa     = 1500.0; // Wilting point matric potential (root uptake prohibitive pressure)
    double fc_pressure_kPa     = 33.0;   // Field capacity matric potential
    double zone_1_pressure_exp = log(wp_pressure_kPa/fc_pressure_kPa) / log(fmax(1.01, zp->v_field_cap[0] / fmax(FLOAT_EPS, zp->v_wilt_point[0])));
    double zone_2_pressure_exp = log(wp_pressure_kPa/fc_pressure_kPa) / log(fmax(1.01, zp->v_field_cap[1] / fmax(FLOAT_EPS, zp->v_wilt_point[1])));

    // Can now use pressure from mm H2O
    double fc_pressure_mmH2O     = 3365.0; // mm H20 (water height equivalent of field capacity pressure)
    double zone_1_pressure_mmH2O = -fc_pressure_mmH2O * pow(fmax(zone_1_water_vol, 0.5 * zp->v_wilt_point[0]) / zp->v_field_cap[0], -zone_1_pressure_exp);
    double zone_2_pressure_mmH2O = -fc_pressure_mmH2O * pow(fmax(zone_2_water_vol, 0.5 * zp->v_wilt_point[1]) / zp->v_field_cap[1], -zone_2_pressure_exp);
    double pressure_gradient     = (zone_2_pressure_mmH2O - zone_1_pressure_mmH2O) / zone_center_diff_mm - 1.0; // pressure_gradient from Darcy
    if (pressure_gradient <= 0.0) return; // Invalid capillary pressure

    // Campbell unsaturated hydraulic conductivity K = Ksat * (v / v_sat)^(2b + 3)
    double zone_1_k_sat_mm_day   = fmax(0.0, zp->k_saturated[0] * (S_PER_DAY / UM_PER_MM));
    double zone_2_k_sat_mm_day   = fmax(0.0, zp->k_saturated[1] * (S_PER_DAY / UM_PER_MM));
    double zone_1_k_unsat_mm_day = zone_1_k_sat_mm_day * pow(fmin(zone_1_water_vol, zp->v_saturated[0]) / zp->v_saturated[0], 2.0 * zone_1_pressure_exp + 3.0);
    double zone_2_k_unsat_mm_day = zone_2_k_sat_mm_day * pow(fmin(zone_2_water_vol, zp->v_saturated[1]) / zp->v_saturated[1], 2.0 * zone_2_pressure_exp + 3.0);

    // Get equivalent conductivity to find capillary flow rate
    double path_k_equivalent    = zone_center_diff_mm / ((0.5 * zone_1_depth_mm) / fmax(1e-12, zone_1_k_unsat_mm_day) + (0.5 * zone_2_depth_mm) / fmax(1e-12, zone_2_k_unsat_mm_day));
    double cap_flow_rate_mm_day = path_k_equivalent * pressure_gradient * cal_factors->cap_rate_scale;

    // Hydrostatic equilibrium: find water extent that would balance capillary and atmospheric pressure
    double zone_1_vol_stat_frac = fmin(zp->v_saturated[0], zp->v_field_cap[0] * pow((-zone_2_pressure_mmH2O + zone_center_diff_mm) / fc_pressure_mmH2O, -1.0 / zone_1_pressure_exp));
    // Actually capillary flow: cap potential water extent by flow rate and empty space available
    double capillary_flow_mm    = fmin(cap_flow_rate_mm_day, fmin(fmax(0.0, (zone_1_vol_stat_frac - zone_1_water_vol) * zone_1_depth_mm),
                                    fmax(0.0, soil_state->zone_water_mm[1] - zp->v_wilt_point[1] * zone_2_depth_mm)));

    // Move the water
    soil_state->zone_water_mm[1] -= capillary_flow_mm;
    soil_state->zone_water_mm[0] += capillary_flow_mm;

}

// Process and update soil column state for current timestep
void process_water_state(soil_column_state * soil_state, const environ_update * environ, const tile_geometry * tile_geom, const locality_data * locality, const calibration_factors * cal_factors, inspection_vals * insp_vals)
{
    // Initialize tracked inspection struct values
    if (insp_vals) *insp_vals = (inspection_vals){0};
    
    // Update soil column state for this timestep
    // Ordering is NOT commutative
    process_snow_melt(soil_state, environ, MELT_THRESH, cal_factors->melt_factor);
    process_precipitation(soil_state, environ);
    process_infiltration(soil_state, cal_factors); // Only occurs with standing water (non-freezing)
    process_percolation(soil_state, environ, cal_factors, insp_vals);
    if(tile_geom->tiled)
    {
        process_tile_drainage(soil_state, environ, tile_geom, cal_factors, insp_vals);
    }
    process_evapotranspiration(soil_state, environ, locality, cal_factors, insp_vals);
    process_capillary_action(soil_state, environ, cal_factors);

    // Retain calibrated runoff amount
    double runoff_mm = (soil_state->surface_water_mm > cal_factors->max_surf_pond_mm) ? (soil_state->surface_water_mm - cal_factors->max_surf_pond_mm) : 0.0;
    if(insp_vals) insp_vals->surf_loss_mm = runoff_mm;
    soil_state->surface_water_mm -= runoff_mm;
}

// Create timeline of simulated tile drained and undrained values for a single site
void create_td_ud_timeline(int day_count, const soil_column_state * soil_state, const environ_update * environ_array, const locality_data * locality, wb_outputs * outputs, const calibration_factors * cal_factors)
{
    // Tile geometry
    const tile_geometry td_tile_geom = {    // td = Tile Drained
        .d_cl    = TILE_DEPTH,
        .d_eq    = TILE_D_EQ,
        .l_space = TILE_SPACE,
        .r_eff   = TILE_R_EFF,
        .r_outer = TILE_RADIUS,
        .tiled   = true
    };
    const tile_geometry ud_tile_geom = {0}; // ud = Undrained - .tiled becomes false, and no other values matter

    // Soil states should be identical at start but diverge due to drained/undrained behavior
    soil_column_state td_soil_state = *soil_state; // Copy of struct, not pointer
    soil_column_state ud_soil_state = *soil_state; // Copy of struct, not pointer

    if(day_count <= 1)
    {
        fprintf(stderr, "Drainage simulation timeline requires multiple days.\n");
        return;
    }

    /*
    ** Create paired tiled/undrained timelines
    */
    for( int day = 0; day < day_count; day++)
    {
        /*
        ** Process tiled and undrained states for this day
        */
        process_water_state(&td_soil_state, &environ_array[day], &td_tile_geom, locality, cal_factors, NULL); // Process tiled state with new inputs
        process_water_state(&ud_soil_state, &environ_array[day], &ud_tile_geom, locality, cal_factors, NULL); // Process undrained state with new inputs
        
        /*
        ** Calculate saturation fraction for paired states
        */
        const zone_parameters * zp = td_soil_state.zone_params; // Convenient pointer
        // Surface height
        double surface_h_mm        = zp->lower_depth_mm[0] - zp->upper_depth_mm[0];
        // Get tiled/undrained volumetric water
        double water_vol_frac_td   = td_soil_state.zone_water_mm[0] / surface_h_mm; // mm^3/mm^3
        double water_vol_frac_ud   = ud_soil_state.zone_water_mm[0] / surface_h_mm; // mm^3/mm^3
        // Store difference in outputs
        outputs[day].surf_sat_delt = fmax(0.0, water_vol_frac_ud - water_vol_frac_td);

        /*
        ** Calculate water table depth for paired states
        */
        int _tbl_zone;
        double wt_depth_mm_td = get_water_table_depth_mm(&td_soil_state, &_tbl_zone);
        double wt_depth_mm_ud = get_water_table_depth_mm(&ud_soil_state, &_tbl_zone);

        // Record tiled/undrained water table spread
        outputs[day].table_d_delt_m = fmax(0.0, (wt_depth_mm_td - wt_depth_mm_ud)/1000.0); // Converts to meters. Tiled table depth should always be greater.
    }
}
