#include "water_balance.h"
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
    if(weather->mean_temp_degC < 0.0) // All precip in freezing mean daily temperatures added as snow water equivalent
    {
        soil_state->snow_water_eq_mm += weather->precip_mm;
    }
    else // Mean temp greater than 0.0
    {
        soil_state->surface_water_mm = weather->precip_mm; // Liquid water available for infiltration
    }
}

// Get infiltration and runoff using current surface water state
void process_infiltration(soil_column_state * soil_state, zone_parameters * zone_params)
{
    // Calculate infiltration per zone.
    // Excess water from each zone is either moved to the next zone or the surface. No water leaves the lowest zone in this step.
    for(int zone = 0; zone < zone_params->zone_count; zone++)
    {
        // Find how much water this zone can conduct in timestep, mm per day
        double zone_infil = zone_params->k_saturated[zone] * (S_PER_DAY/UM_PER_MM);
        // CONTINUE HERE
    }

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
}