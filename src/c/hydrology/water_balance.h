#ifndef WATER_BALANCE_H
#define WATER_BALANCE_H
#include <stdbool.h> 

// Standard values and sources
#define MELT_FACTOR 3.0          // mm/degC/day | Rough estimate from: Corps of Engineers, 1956. Summary report of the snow investigations, snow hydrology. 
#define MELT_THRESH 0.0          // degC        | Almost always close enough
#define DEEP_DRAIN  1.5          // mm/day      | Simple linear drainage, roughly derived from Transforming Drainage data
#define TILE_DEPTH  1050         // mm
#define TILE_SPACE  15000        // mm
// Useful constants
#define UM_PER_MM   1000.0       // Conversion to millimeters from micrometers
#define S_PER_DAY  (24.0*3600.0) // Conversion to days from second

// Better to configure these in a static way and do separate runs. Much simpler than allowing to be variable.
#define ZONE_COUNT   2
#define ZONE_1_INDEX 0    // Index for accessing arrays containing zone config data
#define ZONE_1_HI_MM 0    // Starts at surface
#define ZONE_1_LO_MM 100  // Ends 10 cm below surface
#define ZONE_2_INDEX 1    // Index for accessing arrays containing zone config data
#define ZONE_2_HI_MM 100  // Starts 10 cm below the surface
#define ZONE_2_LO_MM 1200 // End 1.2 m below the surface

/*
** Structs
*/

// Soil parameters per zone
typedef struct zone_parameters {
    // NRCS derived values for zones
    double v_wilt_point[ZONE_COUNT]; // Volumetric wilting point
    double v_field_cap[ZONE_COUNT];  // Volumetric field capacity
    double v_saturated[ZONE_COUNT];  // Volumetric saturation point
    double k_saturated[ZONE_COUNT];  // Equivalent hydraulic conductivity
    // Zone geometry
    int upper_depth_mm[ZONE_COUNT];  // Depth from surface of highest part of zone
    int lower_depth_mm[ZONE_COUNT];  // Depth from surface of lowest part of zone
    int zone_count;                  // Number of zones
} zone_parameters;

// Weather state for timestep
typedef struct weather_timestep {
    double precip_mm;      // Rain/snow water equivalent in millimeters
    double mean_temp_degC; // Mean temperature for timestep, degrees Celsius
} weather_timestep;

// Soil state values that need to persist between timesteps
typedef struct soil_column_state {
    zone_parameters * soil_data_ptr;  // Struct holding soil horizon parameters
    double surface_water_mm;          // Standing water on surface
    double snow_water_eq_mm;          // Snow remaining on surface
    double zone_water_mm[ZONE_COUNT]; // Water contained in each zone in mm.
} soil_column_state;

void process_snow_melt(soil_column_state * soil_state, weather_timestep * weather, double melt_threshold_deg_C, double melt_factor);

void process_precipitation(soil_column_state * soil_state, weather_timestep * weather);

void process_infiltration(soil_column_state * soil_state, zone_parameters * zone_params); // zone_params should be passed after slicing, from Luo et al. (2012)

void process_percolation(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params);

void process_tile_drainage(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params);

void process_water_state(soil_column_state * soil_state, weather_timestep * weather, zone_parameters * zone_params, bool tiled);

#endif