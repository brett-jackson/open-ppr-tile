#ifndef SAXTON_RAWLS_H
#define SAXTON_RAWLS_H

/*
** Declarations for functions used in Saxton-Rawls calculations
** Note, organic matter is used as a percentage in Saxton-Rawls, while sand and clay are fractions
*/

/* Moisture Regressions */
// 1500 kPa/wilting point moisture, %v. Close to the volume of micropore space in soil.
double calc_theta_wp(double sand_fraction, double clay_fraction, double organic_matter_percentage);

// 33 kPa/field capacity moisture, %v. Close to the volume of mesopore and micropore space in soil.
double calc_theta_fc(double sand_fraction, double clay_fraction, double organic_matter_percentage);

// SAT-33 kPa moisture, %v. Close to the volume of only macropore space in soil.
double calc_theta_sat_minus_33(double sand_fraction, double clay_fraction, double organic_matter_percentage);

// 0 kPa/saturated moisture, %v. Close to the volume of all pore space in soil.
double calc_theta_sat(double sand_fraction, double clay_fraction, double organic_matter_percentage);

// Saturated conductivity, mm/h.
double calc_k_sat(double sand_fraction, double clay_fraction, double organic_matter_percentage);

// Fast calculation for three major soil moisture parameters (theta_wp, theta_fc, theta_sat) and saturated conductivity (k_sat)
void calc_soil_params(double sand_fraction, double clay_fraction, double organic_matter_percentage,
                      double *theta_wp_ptr, double *theta_fc_ptr, double *theta_sat_ptr, double *k_sat_ptr);

int ut_calc_soil_params(void);

void sr_unit_tests(void);

#endif