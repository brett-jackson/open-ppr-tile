#include "water_balance.h"
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <stdbool.h> 

// Calculate daily snow melt in mm
void process_snow_melt(soil_column_state * soil_state, weather_timestep * weather, double melt_threshold_deg_C, double melt_factor)
{
    double max_snow_melt_mm = 0.0;
    double delta_temp_degC  = weather->mean_temp_degC - melt_threshold_deg_C; // Amount daily temp is above melt threshold on average

    // Calculate snow melt above threshold
    if(delta_temp_degC > 0.0 && weather->mean_temp_degC > 0.0)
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
void process_precipitation(soil_column_state * soil_state, weather_timestep * weather)
{
    // Calculate change in SWE. Can explore intraday temperature variations eventually, but this suffices for now.
    if(weather->mean_temp_degC <= 0.0) // All precip in freezing mean daily temperatures added as snow water equivalent
    {
        soil_state->snow_water_eq_mm += weather->precip_mm;
        soil_state->snow_water_eq_mm += soil_state->surface_water_mm; // Freeze surface water
        soil_state->surface_water_mm = 0.0;
    }
    else // Mean temp greater than 0.0
    {
        soil_state->surface_water_mm += weather->precip_mm; // Liquid water available for infiltration
    }
}

// Get infiltration and runoff using current surface water state
void process_infiltration(soil_column_state * soil_state, zone_parameters * zone_params)
{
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
void process_percolation(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params)
{
    // Short circuit if frozen, for now
    if(weather->mean_temp_degC <= 0.0) return;
    for(uint8_t zone = 0; zone < zone_params->zone_count; zone++)
    {
        // Get zone height, mm
        int zone_height_mm = zone_params->lower_depth_mm[zone] - zone_params->upper_depth_mm[zone];
        if(zone_height_mm <= 0)
        {
            fprintf(stderr, "Error: zone height must be positive\n");
            return;
        }
        // Get water in excess of field capacity for zone
        double field_cap_mm = zone_params->v_field_cap[zone] * zone_height_mm;
        double drainable_mm = fmax(0.0, soil_state->zone_water_mm[zone] - field_cap_mm);
        if (drainable_mm <= 0.0) continue; // Nothing to do
        // Get day's worth of drainage from Neitsch et al., 2011
        double sat_cap_mm   = zone_params->v_saturated[zone] * zone_height_mm;
        double conduct_mm   = fmax(0.0, zone_params->k_saturated[zone] * (S_PER_DAY / UM_PER_MM)); // mm/day
        double drain_cap_mm = fmax(1e-6, sat_cap_mm - field_cap_mm);                               // mm
        double drainage_mm  = drainable_mm * (1.0 - exp(-fmin(20.0, conduct_mm / drain_cap_mm)));  // fmin to prevent divide by tiny number
        // Process percolation out of zone
        if(zone + 1 < zone_params->zone_count)
        {
            // Find how much drainage the next zone can accept
            int next_zone_height_mm = zone_params->lower_depth_mm[zone + 1] - zone_params->upper_depth_mm[zone + 1];
            double next_sat_cap_mm  = zone_params->v_saturated[zone + 1] * next_zone_height_mm;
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
void process_tile_drainage(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params)
{
    // Short circuit if frozen, for now
    if(weather->mean_temp_degC <= 0.0) return;
    // Find water table depth in last zone
    uint8_t drain_zone_idx = zone_params->zone_count - 1;
    int zone_height_mm  = zone_params->lower_depth_mm[drain_zone_idx] - zone_params->upper_depth_mm[drain_zone_idx];
    double field_cap_mm = zone_params->v_field_cap[drain_zone_idx] * zone_height_mm;
    double water_tbl_mm = fmax(0.0, soil_state->zone_water_mm[drain_zone_idx] - field_cap_mm); 
    double tbl_depth_mm = (zone_height_mm - water_tbl_mm) + zone_params->upper_depth_mm[drain_zone_idx];
    double hydr_head_mm = TILE_DEPTH - tbl_depth_mm;
    // double flow_rate    = 8 * zone_params->k_saturated[drain_zone_idx] * 
    // Q = 8 Kb d (Dd - Dw) + 4 Ka (Dd - Dw)2 / L
}

// Process and update soil column state for current timestep
void process_water_state(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params, bool tiled)
{
    // Update soil column state for this timestep
    // Ordering is NOT commutative
    process_snow_melt(soil_state, weather, MELT_THRESH, MELT_FACTOR);
    process_precipitation(soil_state, weather);
    process_infiltration(soil_state, zone_params); // Only occurs with standing water (non-freezing)
    process_percolation(soil_state, weather, zone_params);
    if(tiled)
    {
        process_tile_drainage(soil_state, weather, zone_params);
    }

    // Remove runoff here, since it is more visible in case we want to do something with it later
    soil_state->surface_water_mm = 0.0;
}