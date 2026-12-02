/*
** Declarations for functions used in Saxton-Rawls calculations
** Note, organic matter is used as a percentage in Saxton-Rawls, while sand and clay are fractions
*/

/* Moisture Regressions */
// 1500 kPa/wilting point moisture, %v. Close to the volume of micropore space in soil.
float calc_theta_wp(float sand_fraction, float clay_fraction, float organic_matter_percentage);

// 33 kPa/field capacity moisture, %v. Close to the volume of mesopore and micropore space in soil.
float calc_theta_fc(float sand_fraction, float clay_fraction, float organic_matter_percentage);

// SAT-33 kPa moisture, %v. Close to the volume of only macropore space in soil.
float calc_theta_sat_minus_33(float sand_fraction, float clay_fraction, float organic_matter_percentage);

// 0 kPa/saturated moisture, %v. Close to the volume of all pore space in soil.
float calc_theta_sat(float sand_fraction, float clay_fraction, float organic_matter_percentage);

// Saturated conductivity, mm/h.
float calc_k_sat(float sand_fraction, float clay_fraction, float organic_matter_percentage);

// Fast calculation for three major soil moisture parameters (theta_wp, theta_fc, theta_sat) and saturated conductivity (k_sat)
void calc_soil_params(float sand_fraction, float clay_fraction, float organic_matter_percentage,
                      float *theta_wp_ptr, float *theta_fc_ptr, float *theta_sat_ptr, float *k_sat_ptr);

int ut_calc_soil_params(void);