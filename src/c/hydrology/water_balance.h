#ifndef WATER_BALANCE_H
#define WATER_BALANCE_H
#include <stdbool.h> 
#include <math.h>
#include "crop_et.h"
#include "constants.h"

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

// Locality data
typedef struct locality_data {
    double       lat_deg;
    double       long_deg;
    PPR_STATES   state;
} locality_data;

// Environ state for timestep
typedef struct environ_update {
    double precip_mm;      // Rain/snow water equivalent in millimeters
    double min_temp_degC;  // Minimum temperature for timestep, degrees Celsius
    double max_temp_degC;  // Maximum temperature for timestep, degrees Celsius
    int    day_of_year;    // 1->366
    CROP_OPTIONS crop;     // Dominant crop in quarter, variable over time
} environ_update;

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

// Calibration factors
typedef struct calibration_factors {
    double ksat_scale;       // Scales soil hydraulic conductivity universally (when not interacting with tile_ksat_scale)
    double et_scale;         // Scales crop evapotranspiration
    double cap_rate_scale;   // Scales capillary flow rate
    double tile_ksat_scale;  // Scales tile hydraulic conductivity
    double deep_perc_mm_day; // Varies deep percolation rate
    double melt_factor;      // Varies snow melt factor (mm/degC/day)
    double max_surf_pond_mm; // Varies how much surface water may persist betwen days
} calibration_factors;

// Value inspection for calibration or debugging
typedef struct inspection_vals {
    double tile_flow_mm; // Tile water outflow
    double deep_perc_mm; // Deep percolation outflow
    double evap_loss_mm; // Water lost to evaporation
    double tran_loss_mm; // Water lost to transpiration
    double surf_loss_mm; // Water lost to runoff
} inspection_vals;

/*
** Functions
*/

double get_saturated_fraction(const soil_column_state * soil_state, int zone);

double get_water_table_depth_mm(const soil_column_state * soil_state, int * zone_ptr);

void process_snow_melt(soil_column_state * soil_state, const environ_update * environ, const double melt_threshold_deg_C, const double melt_factor);

void process_precipitation(soil_column_state * soil_state, const environ_update * environ);

void process_infiltration(soil_column_state * soil_state, const calibration_factors * cal_fact); // zone_params should be passed after slicing, from Luo et al. (2012)

void process_percolation(soil_column_state * soil_state, const environ_update * environ, const calibration_factors * cal_fact, inspection_vals * insp_vals);

void process_tile_drainage(soil_column_state * soil_state, const environ_update * environ, const tile_geometry * tile_geom, const calibration_factors * cal_fact, inspection_vals * insp_vals);

void process_evapotranspiration(soil_column_state * soil_state, const environ_update * environ, const locality_data * locality, const calibration_factors * cal_fact, inspection_vals * insp_vals);

void process_capillary_action(soil_column_state * soil_state, const environ_update * environ, const calibration_factors * cal_fact);

void process_water_state(soil_column_state * soil_state, const environ_update * environ_array, const tile_geometry * tile_geom, const locality_data * locality, const calibration_factors * cal_fact, inspection_vals * insp_vals);

void create_td_ud_timeline(int day_count, const soil_column_state * soil_state, const environ_update * environ_array, const locality_data * locality, wb_outputs * outputs, const calibration_factors * cal_fact);

#endif