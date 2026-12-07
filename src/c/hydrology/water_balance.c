#include "water_balance.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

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
    for(uint8_t zone = 0; zone < zone_params->zone_count; zone++)
    {
        // Get zone height, mm
        int8_t zone_height_mm = zone_params->lower_depth_mm[zone] - zone_params->upper_depth_mm[zone];
        if(zone_height_mm <= 0)
        {
            printf("Error: zone height must be positive\n");
        }
        // Find how much water this zone can conduct during this timestep, mm per day
        double rate_cap_mm   = zone_params->k_saturated[zone] * (S_PER_DAY/UM_PER_MM);
        // Get saturation capacity of zone, mm equivalent
        double sat_cap_mm    = zone_params->v_saturated[zone] * (zone_height_mm);
        // Get current water in zone, mm equivalent
        double water_now_mm  = soil_state->zone_water_mm[zone];
        // Water that can be added before full saturation
        double gap_to_sat_mm = fmax(0.0, sat_cap_mm - water_now_mm);
        // Find how much water infiltrates, which may be limited by conductivity or availability
        double water_in_mm   = fmin(rate_cap_mm, excess_water_mm);
        /*
        ** Water state bookkepping
        */        
        // Remove exfiltrated water from previous zone
        if(zone == 0)
        {
            soil_state->surface_water_mm -= water_in_mm;
        }
        else
        {
            soil_state->zone_water_mm[zone-1] -= water_in_mm;
        }
        // Move infiltrated water to current zone up to saturation. The rest is excess.
        excess_water_mm = fmax(0.0, water_in_mm - gap_to_sat_mm); // Excess is either 0 or the water that exceeded saturation capacity
        soil_state->zone_water_mm[zone] = fmin(sat_cap_mm, water_now_mm + water_in_mm); // Water input either fills to saturation, or is less than saturation
    }
    // Leftover excess couldn't find a zone to reside in, never made it below the surface
    soil_state->surface_water_mm += excess_water_mm;
}

// After Luo et al. (2012)
// I would love to use Richards' equation for this, but it isn't justified by the time resolution (even at 1 hour probably)
void process_percolation(soil_column_state * soil_state, zone_parameters * zone_params)
{
}

// Process and update soil column state for current timestep
void process_water_state(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params)
{
    // Update soil column state for this timestep
    // Ordering is NOT commutative
    process_snow_melt(soil_state, weather, MELT_THRESH, MELT_FACTOR);
    process_precipitation(soil_state, weather);
    process_infiltration(soil_state, zone_params); // NOTE: current model cannot have 
    process_percolation(soil_state, zone_params);

    // Remove runoff here, since it is more visible in case we want to do something with it later
    soil_state->surface_water_mm = 0.0;
}