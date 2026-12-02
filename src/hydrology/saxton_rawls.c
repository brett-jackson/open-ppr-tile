#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "saxton_rawls.h"

// 1500 kPa/wilting point moisture, %v. Close to the volume of micropore space in soil.
double calc_theta_wp(double sand_fraction, double clay_fraction, double organic_matter_percentage)
{
    // Solve for first solution
    double theta_wp_first = -0.024f * sand_fraction + 0.487f * clay_fraction + 0.006f * organic_matter_percentage
        + 0.005f * sand_fraction * organic_matter_percentage - 0.013f * clay_fraction * organic_matter_percentage
        + 0.068f * sand_fraction * clay_fraction + 0.031f;

    // Return full solution
    return 1.14f * theta_wp_first - 0.02f;
}

// 33 kPa/field capacity moisture, %v. Close to the volume of mesopore and micropore space in soil.
double calc_theta_fc(double sand_fraction, double clay_fraction, double organic_matter_percentage)
{
    // Solve for first solution
    double theta_fc_first = -0.251f * sand_fraction + 0.195f * clay_fraction + 0.011f * organic_matter_percentage
        + 0.006f * sand_fraction * organic_matter_percentage - 0.027f * clay_fraction * organic_matter_percentage
        + 0.452f * sand_fraction * clay_fraction + 0.299f;

    // Return full solution
    return 1.283f * theta_fc_first * theta_fc_first + 0.626f * theta_fc_first - 0.015f;
}

// SAT-33 kPa moisture, %v. Close to the volume of only macropore space in soil.
double calc_theta_sat_minus_33(double sand_fraction, double clay_fraction, double organic_matter_percentage)
{
    // Solve for first solution
    double theta_sat_minus_33_first = 0.278f * sand_fraction + 0.034f * clay_fraction + 0.022f * organic_matter_percentage
        - 0.018f * sand_fraction * organic_matter_percentage - 0.027f * clay_fraction * organic_matter_percentage
        - 0.584f * sand_fraction * clay_fraction + 0.078f;

    // Return full solution
    return 1.636f * theta_sat_minus_33_first + -0.107f;
}

// 0 kPa/saturated moisture, %v. Close to the volume of all pore space in soil.
double calc_theta_sat(double sand_fraction, double clay_fraction, double organic_matter_percentage)
{
    // Solve for theta_fc and theta_sat_minus_33
    double theta_fc           = calc_theta_fc(sand_fraction, clay_fraction, organic_matter_percentage);
    double theta_sat_minus_33 = calc_theta_sat_minus_33(sand_fraction, clay_fraction, organic_matter_percentage);


    // Return theta_sat
    return theta_fc + theta_sat_minus_33 - 0.097f * sand_fraction + 0.043f;
}

// Saturated conductivity, mm/h.
double calc_k_sat(double sand_fraction, double clay_fraction, double organic_matter_percentage)
{
    // Calculate theta_fc, theta_wp, and theta_sat
    double theta_fc = calc_theta_fc(sand_fraction, clay_fraction, organic_matter_percentage);
    double theta_wp = calc_theta_wp(sand_fraction, clay_fraction, organic_matter_percentage);
    double theta_sat = calc_theta_sat(sand_fraction, clay_fraction, organic_matter_percentage);

    // Solve for coefficient of moisture tension B
    double coeff_B = (log(1500.0f) - log(33.0f)) / (log(theta_fc) - log(theta_wp));
    
    // Solve for lambda
    double lambda = 1.0f / coeff_B;

    // Return saturated conductivity
    return 1930.0f * pow(theta_sat - theta_fc, 3.0f - lambda);
}

// Fast calculation for three major soil moisture parameters (theta_wp, theta_fc, theta_sat) and saturated conductivity (k_sat)
void calc_soil_params(double sand_fraction, double clay_fraction, double organic_matter_percentage,
                      double *theta_wp_ptr, double *theta_fc_ptr, double *theta_sat_ptr, double *k_sat_ptr)
{
    // Convenient renaming, compiled out
    double s = sand_fraction;
    double c = clay_fraction;
    double om = organic_matter_percentage;
    // Calculate interaction terms once
    double som = sand_fraction * organic_matter_percentage;
    double com = clay_fraction * organic_matter_percentage;
    double sc = sand_fraction * clay_fraction;

    // Simplified wilting point
    *theta_wp_ptr = 0.01534f - 0.02736f * s + 0.55518f * c + 0.00684f * om + 0.00570f * som - 0.01482f * com + 0.07752f * sc;

    // Intermediate calculation
    double theta_fc_first = 0.299f + -0.251f * s + 0.195f * c + 0.011f * om + 0.006f * som - 0.027f * com + 0.452f * sc;

    // delta = saturation - field capacity
    double delta_s_fc = 0.063608f + 0.357808f * s + 0.055624f * c + 0.035992f * om - 0.029448f * som - 0.044172f * com - 0.955424f * sc;

    // Simplified field capacity
    *theta_fc_ptr = theta_fc_first * (1.283f * theta_fc_first + 0.626f) - 0.015f;

    // Simplified saturation
    *theta_sat_ptr = *theta_fc_ptr + delta_s_fc;

    // Simplified saturated conductivity
    *k_sat_ptr = 1930.0f * pow(delta_s_fc,3 - 0.2620055649f * log(*theta_fc_ptr / *theta_wp_ptr));

    return;
} 

// Unit test for verifying simplified and standard calculations
int ut_calc_soil_params(void)
{
    int    ret_val  = 0; // Return value (0 = pass, -1 = fail)
    double theta_wp = 0.0f, theta_fc = 0.0f, theta_sat = 0.0f, k_sat = 0.0f; // Set by calc_soil_params
    double epsilon  = 0.00001; // Used for checking pseudoequality
    double s  = 0.74; // Sand test fraction
    double c  = 0.25; // Clay test fraction
    double om = 1;    // Organic matter test percenrage

    calc_soil_params(s, c, om, &theta_wp, &theta_fc, &theta_sat, &k_sat);

    double _theta_wp = calc_theta_wp(s,c,om);
    if(fabs(theta_wp - _theta_wp) > epsilon)
    {
        printf("Epsilon exceded for theta_wp (%f, %f).\n", theta_wp, _theta_wp);
        ret_val = -1;
    }

    double _theta_fc = calc_theta_fc(s,c,om);
    if(fabs(theta_fc - _theta_fc) > epsilon)
    {
        printf("Epsilon exceded for theta_fc (%f, %f).\n", theta_fc, _theta_fc);
        ret_val = -1;
    }

    double _theta_sat = calc_theta_sat(s,c,om);
    if(fabs(theta_sat - _theta_sat) > epsilon)
    {
        printf("Epsilon exceded for theta_sat (%f, %f).\n", theta_sat, _theta_sat);
        ret_val = -1;
    }

    double _k_sat = calc_k_sat(s,c,om);
    if(fabs(k_sat - _k_sat) > epsilon)
    {
        printf("Epsilon exceded for k_sat (%f, %f).\n", k_sat, _k_sat);
        ret_val = -1;
    }

    return ret_val;
}

// Entry point, use for unit tests
int main(int argc, char **argv)
{
    // Run unit tests
    printf("ut_calc_soil_params %s\n",ut_calc_soil_params()>=0? "passed" : "failed");
}