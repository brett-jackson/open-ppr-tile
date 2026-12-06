#ifndef WATER_BALANCE_H
#define WATER_BALANCE_H

// Standard values and sources
#define MELT_FACTOR 3.0 // mm/degC/day | Rough estimate from: Corps of Engineers, 1956. Summary report of the snow investigations, snow hydrology. 
#define MELT_THRESH 0.0 // degC        | Almost always close enough
double snow_melt(double min_temp_deg_C, double max_temp_deg_C, double melt_threshold_deg_C, double melt_factor);

double precip_balance(double precip_mm, double * snow_water_eq_mm, double min_temp_deg_C, double max_temp_deg_C, double melt_threshold_deg_C, double melt_factor);

double surface_water(double liquid_water_in, double surface_water_table, double subsurface_water_table);

// Luo et al. (2012)
double percolation();
#endif