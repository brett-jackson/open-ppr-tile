#ifndef CONSTANTS_H
#define CONSTANTS_H

// Standard values and sources
#define MELT_FACTOR 3.0          // mm/degC/day | Rough estimate from: Corps of Engineers, 1956. Summary report of the snow investigations, snow hydrology. 
#define MELT_THRESH 0.0          // degC        | Almost always close enough
#define DEEP_DRAIN  1.5          // mm/day      | Simple linear drainage, roughly derived from Transforming Drainage data
#define TILE_DEPTH  1050         // mm          | Round number in center of range 36-48 in recommended in Minnesota Drainage Guide
#define TILE_SPACE  15000        // mm          | Just over 50 ft, well centered in range recommended in Minnesota Drainge Guide
#define TILE_RADIUS 57.0         // mm          | Typical, outer radius of 4 inch diameter corrugated pipe
#define TILE_R_EFF  5.1          // mm          | Effective radius. Completely permeable equivalent of perforated pipe of TILE_RADIUS. Default in DRAINMOD, close to MN guide.
#define TILE_D_EQ   500          // mm          | Equivalent depth, good starting estimate but needs better sourcing.
// Useful constants (some are mostly for demonstrating how equations derive final units)
#define PI          3.14159265358979323846
#define UM_PER_MM   1000.0                        // Number of micrometers in a millimeter
#define MM_PER_M    1000.0                        // Number of millimeters in a meter
#define S_PER_DAY   (24.0*3600.0)                 // Conversion to days from second
#define FLOAT_EPS   (1e-6)                        // Epsilon for float equality
#define SOLAR_FLUX  ((24.0 * 60.0 / PI) * 0.0820) // (MJ * m^-2 * min^-1) * (hr/day) * (min/hr) / pi
#define RAD_PER_DEG (PI / 180.0)                  // pi rad / 180 deg
#define RAD_PER_DAY (2.0 * PI / 365.0)            // 2*pi rad / 365 days
#define LAT_HT_VAP  2.45                          // Latent heat of vaporatization at STP, MJ/kg
#define RHO_WATER   1000.0                        // kg * m^-3          
#define RHO_W_MM_A  (RHO_WATER / MM_PER_M)        // kg * m^-2 * mm^-1, number of kg for every mm height extrusion of 1 square meter of water
#define FLUX_TO_VAP (LAT_HT_VAP * RHO_W_MM_A)     // MJ*kg^-1 * kg * m^-2 * mm^-1 -> MJ * m^-2 * mm^-1, energy per area require to evaporate 1 mm of water
// Better to configure these in a static way and do separate runs. Much simpler than allowing to be variable.
#define ZONE_COUNT   2
#define ZONE_1_INDEX 0    // Index for accessing arrays containing zone config data
#define ZONE_1_HI_MM 0    // Starts at surface
#define ZONE_1_LO_MM 100  // Ends 10 cm below surface
#define ZONE_2_INDEX 1    // Index for accessing arrays containing zone config data
#define ZONE_2_HI_MM 100  // Starts 10 cm below the surface
#define ZONE_2_LO_MM 1200 // End 1.2 m below the surface

#endif