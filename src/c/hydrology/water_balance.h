#ifndef WATER_BALANCE_H
#define WATER_BALANCE_H
#include <stdbool.h> 

// Standard values and sources
#define MELT_FACTOR 3.0          // mm/degC/day | Rough estimate from: Corps of Engineers, 1956. Summary report of the snow investigations, snow hydrology. 
#define MELT_THRESH 0.0          // degC        | Almost always close enough
#define DEEP_DRAIN  1.5          // mm/day      | Simple linear drainage, roughly derived from Transforming Drainage data
#define TILE_DEPTH  1050         // mm          | Round number in center of range 36-48 in recommended in Minnesota Drainage Guide
#define TILE_SPACE  15000        // mm          | Just over 50 ft, well centered in range recommended in Minnesota Drainge Guide
#define TILE_RADIUS 57.0         // mm          | Typical, outer radius of 4 inch diameter corrugated pipe
#define TILE_R_EFF  5.1          // mm          | Effective radius. Completely permeable equivalent of perforated pipe of TILE_RADIUS. Default in DRAINMOD, close to MN guide.
#define TILE_D_EQ   500          // mm          | Equivalent depth, good starting estimate but needs better sourcing.
// Useful constants
#define UM_PER_MM   1000.0       // Conversion to millimeters from micrometers
#define S_PER_DAY  (24.0*3600.0) // Conversion to days from second
#define FLOAT_EPS  (1e-6)        // Epsilon for float equality
#define SOLAR_FLUX  37.5860314   // (0.0820 MJ/m^2/min)*(24*60)/pi
#define RAD_PER_DEG 0.01745329   // pi rad / 180 deg
#define RAD_PER_DAY 0.01721421   // 2*pi rad / 365 days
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
    double min_temp_degC;  // Minimum temperature for timestep, degrees Celsius
    double max_temp_degC;  // Maximum temperature for timestep, degrees Celsius
} weather_timestep;

// Soil state values that need to persist between timesteps
typedef struct soil_column_state {
    zone_parameters * zone_params;    // Struct holding soil horizon parameters
    double surface_water_mm;          // Standing water on surface
    double snow_water_eq_mm;          // Snow remaining on surface
    double zone_water_mm[ZONE_COUNT]; // Water contained in each zone in mm.
} soil_column_state;

// Tile geometry parameters
typedef struct tile_geometry {
    double r_outer; // Outer radius of pipe, indicates soil displacement
    double r_eff;   // Effective radius of perforated pipe if it were completely permeable
    double d_cl;    // Centerline depth of tile
    double d_eq;    // Equivalent depth from drain centerline to impermeable barrier
    double l_space; // Spacing between tile lines
    bool   tiled;   // Presence or absence of tile, convenient for using handling logic consistently
} tile_geometry;

// Stored values
typedef struct wb_outputs {
    double surf_sat_delt;
    double table_d_delt_m;
} wb_outputs;

/*
** Functions
*/

double get_saturated_fraction(const soil_column_state * soil_state, int zone);

double get_water_table_depth_mm(const soil_column_state * soil_state, int * zone_ptr);

void process_snow_melt(soil_column_state * soil_state, const weather_timestep * weather, const double melt_threshold_deg_C, const double melt_factor);

void process_precipitation(soil_column_state * soil_state, const weather_timestep * weather);

void process_infiltration(soil_column_state * soil_state); // zone_params should be passed after slicing, from Luo et al. (2012)

void process_percolation(soil_column_state * soil_state, const weather_timestep * weather);

void process_tile_drainage(soil_column_state * soil_state, const weather_timestep * weather, const tile_geometry * tile_geom);

void process_evapotranspiration(const weather_timestep * weather, int day_of_year, double latitude_deg);

void process_water_state(soil_column_state * soil_state, const weather_timestep * weather_array, const tile_geometry * tile_geom);

void create_td_ud_timeline(int day_count, const soil_column_state * soil_state, const weather_timestep * weather_array, wb_outputs * outputs);

#endif