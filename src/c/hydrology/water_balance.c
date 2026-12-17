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
void process_infiltration(soil_column_state * soil_state)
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
        double rate_cap_mm   = zone_params->k_saturated[zone] * (S_PER_DAY/UM_PER_MM);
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
void process_percolation(soil_column_state * soil_state, const environ_update * environ)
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
        double conduct_mm   = fmax(0.0, zp->k_saturated[zone] * (S_PER_DAY / UM_PER_MM)); // mm/day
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
            double percolate_mm = fmin(drainage_mm, DEEP_DRAIN); // Amount that percolates
            soil_state->zone_water_mm[zone]     -= percolate_mm; // Percolate out of current zone
        }
    }

}

// Use Hooghoudt to find tile effect
void process_tile_drainage(soil_column_state * soil_state, const environ_update * environ, const tile_geometry * tile_geom)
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
    double k_mm_day = zp->k_saturated[drain_zone] * (S_PER_DAY/UM_PER_MM);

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
    soil_state->zone_water_mm[drain_zone] -= fmin(drainable_mm, drain_mm_day);
}

// Following FAO-56 and Hargreaves & Samani, 1985
void process_evapotranspiration(soil_column_state * soil_state, const environ_update * environ, const locality_data * locality)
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
    double crop_ET        = ref_ET * crop_Kc;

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
    double surf_d = zp->lower_depth_mm[0] - zp->upper_depth_mm[0]; // Surface depth
    double f_cap1 = zp->v_field_cap[0] * surf_d; // Field capacity mm
    double wp_hf1 = 0.5 * zp->v_wilt_point[0] * surf_d; // (73)
    double tew    = fmax(FLOAT_EPS, f_cap1 - wp_hf1); // Total evaporable water
    double rew    = fmin(9.0, 0.4 * tew); // loam/clay-loam FAO-56 Table 19, readily evaporable water
    double evp_d  = fmax(0.0, f_cap1 - soil_state->zone_water_mm[0]); // Water evaporated in day
    double coef1  = (evp_d <= rew) ? 1.0 : fmax(0.0, (tew - evp_d) / fmax(FLOAT_EPS, tew - rew)); // Evap reduction coefficient
    double e_adj  = fmin(fmax(0.0, soil_state->zone_water_mm[0] - wp_hf1), evp_max * coef1); // Adjusted evap from max, capped by water evaporability

    // FAO-56 (82-84): Root-zone transpiration
    double root_d = zr_interp(locality->state, environ->crop, environ->day_of_year) * MM_PER_M;// Root depth interpolation, millimeters
    double sub_h  = zp->lower_depth_mm[1] - zp->upper_depth_mm[1]; // Zone 2 height
    double root_f = fmin(fmax(0.0, (root_d - zp->upper_depth_mm[1]) / sub_h), 1.0); // Fraction of top zone occupied by root depth
    double f_cap2 = zp->v_field_cap[1]  * sub_h; // Potential water up to field capacity in zone 2
    double wp_hf2 = zp->v_wilt_point[1] * sub_h; // Potential water up to weeping point in zone 2
    double taw    = fmax(FLOAT_EPS, f_cap2 - wp_hf2) * root_f; // Total available water, modified by expected root depth
    double raw    = p_depl * taw;
    double trn_d  = fmax(0.0, f_cap2 - soil_state->zone_water_mm[1]); // Depletion from transpiration of root zone mm
    double coef2  = 0.0; // RAW modifier for transpiration
    if(trn_d <= raw) // Case where transpiration is not limited by readily available water
    {
        coef2 = 1.0; // Use up all transpiration potential
    }
    else
    {
        coef2 = fmax(0.0, (taw - trn_d) / fmax(FLOAT_EPS, taw - raw)); // Use up all RAW and fractional TAW
    }
    double root_avail = fmin(fmax(0.0, soil_state->zone_water_mm[1] - wp_hf2), fmax(0.0, taw - trn_d)); // Water available to roots, limited by water above weeping potential
    double t_adj      = fmin(root_avail, trn_max * coef2); // Adjusted transpiration from max, capped by root availability

    // FINALLY remove ET for the day
    soil_state->zone_water_mm[0] -= e_adj;
    soil_state->zone_water_mm[1] -= t_adj;
}

// Process unsaturated capillary moving into surface zone
void process_capillary_action(soil_column_state * soil_state, const environ_update * environ)
{
    // No frozen capillary flow
    double mean_temp_degC = (environ->min_temp_degC + environ->max_temp_degC) / 2.0;
    if (mean_temp_degC <= 0.0) return;

    // Geometry of first two zones
    const zone_parameters * zp = soil_state->zone_params;
    double surf_d = zp->lower_depth_mm[0] - zp->upper_depth_mm[0];
    double sub_d  = zp->lower_depth_mm[1] - zp->upper_depth_mm[1];
    double avg_d = 0.5 * (surf_d + sub_d); // Distance between center of each zone

    // Volumetric water
    double v_1 = soil_state->zone_water_mm[0] / surf_d;
    double v_2 = soil_state->zone_water_mm[1] / sub_d;

    // Campbell (1974) matric potential from water volume, solve for b 
    // psi = psi_e * (v / v_sat) ^ -b
    double psi    = 1500.0; // Wilting point matric potential
    double psi_e  = 33.0;   // Field capacity matric potential
    double b_surf = log(psi/psi_e) / log(fmax(1.01, zp->v_field_cap[0] / fmax(FLOAT_EPS, zp->v_wilt_point[0])));
    double b_sub  = log(psi/psi_e) / log(fmax(1.01, zp->v_field_cap[1] / fmax(FLOAT_EPS, zp->v_wilt_point[1])));

    // Can now use pressure from mm H2O
    double psi_e_fc =  3365.0; // mm H20
    double psi_surf = -psi_e_fc * pow(fmax(v_1, 0.5 * zp->v_wilt_point[0]) / zp->v_field_cap[0], -b_surf);
    double psi_sub  = -psi_e_fc * pow(fmax(v_2, 0.5 * zp->v_wilt_point[1]) / zp->v_field_cap[1], -b_sub);
    double gradient = (psi_sub - psi_surf) / avg_d - 1.0; // gradient from Darcy
    if (gradient <= 0.0) return;

    // Campbell unsaturated hydraulic conductivity K = Ksat * (v / v_sat)^(2b + 3)
    double k1_sat = fmax(0.0, zp->k_saturated[0] * (S_PER_DAY / UM_PER_MM));
    double k2_sat = fmax(0.0, zp->k_saturated[1] * (S_PER_DAY / UM_PER_MM));
    double k_uns1 = k1_sat * pow(fmin(v_1, zp->v_saturated[0]) / zp->v_saturated[0], 2.0 * b_surf + 3.0);
    double k_uns2 = k2_sat * pow(fmin(v_2, zp->v_saturated[1]) / zp->v_saturated[1], 2.0 * b_sub + 3.0);

    // Get equivalent conductivity
    double k_eq = avg_d / ((0.5 * surf_d) / fmax(1e-12, k_uns1) + (0.5 * sub_d) / fmax(1e-12, k_uns2));
    double q_up = k_eq * gradient;

    // Hydrostatic equilibrium
    double v_1_eq  = fmin(zp->v_saturated[0], zp->v_field_cap[0] * pow((-psi_sub + avg_d) / psi_e_fc, -1.0 / b_surf));
    double cap_mm = fmin(q_up, fmin(fmax(0.0, (v_1_eq - v_1) * surf_d),
                                    fmax(0.0, soil_state->zone_water_mm[1] - zp->v_wilt_point[1] * sub_d)));

    soil_state->zone_water_mm[1] -= cap_mm;
    soil_state->zone_water_mm[0] += cap_mm;

}

// Process and update soil column state for current timestep
void process_water_state(soil_column_state * soil_state, const environ_update * environ, const tile_geometry * tile_geom, const locality_data * locality)
{
    // Update soil column state for this timestep
    // Ordering is NOT commutative
    process_snow_melt(soil_state, environ, MELT_THRESH, MELT_FACTOR);
    process_precipitation(soil_state, environ);
    process_infiltration(soil_state); // Only occurs with standing water (non-freezing)
    process_percolation(soil_state, environ);
    if(tile_geom->tiled)
    {
        process_tile_drainage(soil_state, environ, tile_geom);
    }
    process_evapotranspiration(soil_state, environ, locality);
    process_capillary_action(soil_state, environ);

    // Remove runoff here, since it is more visible in case I want to do something with it later
    soil_state->surface_water_mm = 0.0;
}

// Create timeline of simulated tile drained and undrained values for a single site
void create_td_ud_timeline(int day_count, const soil_column_state * soil_state, const environ_update * environ_array, const locality_data * locality, wb_outputs * outputs)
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
        process_water_state(&td_soil_state, &environ_array[day], &td_tile_geom, locality); // Process tiled state with new inputs
        process_water_state(&ud_soil_state, &environ_array[day], &ud_tile_geom, locality); // Process undrained state with new inputs
        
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
