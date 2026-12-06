#include "water_balance.h"
#include <math.h>

// Calculate daily snow melt in mm
double snow_melt(double min_temp_deg_C, double max_temp_deg_C, double melt_threshold_deg_C, double melt_factor)
{
    double snow_melt = 0.0;
    double mean_temp_deg_C = (min_temp_deg_C + max_temp_deg_C) / 2.0;
    double delta_temp = mean_temp_deg_C - melt_threshold_deg_C; // Amount daily temp is above melt threshold on average

    // Calculate snow melt above threshold
    if(delta_temp > 0.0 && mean_temp_deg_C > 0.0)
    {
        snow_melt += melt_factor*delta_temp;
    }

    return snow_melt;
}

// Adjusts current snow water equivalent, return liquid water inputs in mm from liquid precip and snowmelt
double precip_balance(double precip_mm, double * snow_water_eq_mm, double min_temp_deg_C, double max_temp_deg_C, double melt_threshold_deg_C, double melt_factor)
{
    // Track liquid water inputs
    double liquid_water_in_mm = 0.0;
    // Calculate change in SWE. Can explore intraday variation, but this suffices for now.
    double mean_temp_deg_C = (min_temp_deg_C + max_temp_deg_C) / 2.0;
    if(mean_temp_deg_C < 0.0) // All precip in freezing mean daily temperatures added as snow water equivalent
    {
        *snow_water_eq_mm += precip_mm;
    }
    else // Mean temp greater than 0.0
    {
        double snow_melt_mm = fmin(snow_melt(min_temp_deg_C, max_temp_deg_C, MELT_THRESH, MELT_FACTOR),*snow_water_eq_mm);
        *snow_water_eq_mm -= snow_melt_mm; // New snowmelt equivalent
        liquid_water_in_mm = precip_mm + snow_melt_mm; // Liquid water available for infiltration
    }

    return liquid_water_in_mm;
}

// Get infiltration and runoff from:
//     liquid water inputs (mm)
//     initial surface water table mm above depth of 100 mm
//     initial subsurface water table mm above depth of 1200 mm (1100 mm below surface transition)
//     soil horizon surface conductivity (mm/day)
//     soil horizon subsurface conductivity (mm/day)
double surface_water(double liquid_water_in, double surface_water_table, double subsurface_water_table)
{
    return 0.0;
}