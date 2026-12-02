// 1500 kPa/wilting point moisture, %v. Close to the volume of micropore space in soil.
float calc_theta_wp(float sand_fraction, float clay_fraction, float organic_matter_percentage)
{
    // Solve for first solution
    float theta_wp_first = -0.024f * sand_fraction + 0.487f * clay_fraction + 0.006f * organic_matter_percentage
        + 0.005f * sand_fraction * organic_matter_percentage - 0.013f * clay_fraction * organic_matter_percentage
        + 0.068f * sand_fraction * clay_fraction + 0.031f;

    // Return full solution
    return 1.14f * theta_wp_first - 0.02f;
}

// 33 kPa/field capacity moisture, %v. Close to the volume of mesopore and micropore space in soil.
float calc_theta_fc(float sand_fraction, float clay_fraction, float organic_matter_percentage)
{
    // Solve for first solution
    float theta_fc_first = -0.251f * sand_fraction + 0.195f * clay_fraction + 0.011f * organic_matter_percentage
        + 0.006f * sand_fraction * organic_matter_percentage - 0.027f * clay_fraction * organic_matter_percentage
        + 0.452f * sand_fraction * clay_fraction + 0.299f;

    // Return full solution
    return 1.283f * theta_fc_first * theta_fc_first - 0.626f * theta_fc_first - 0.015f;
}

// SAT-33 kPa moisture, %v. Close to the volume of only macropore space in soil.
float calc_theta_sat_minus_33(float sand_fraction, float clay_fraction, float organic_matter_percentage)
{
    // Solve for first solution
    float theta_sat_minus_33_first = 0.278f * sand_fraction + 0.034f * clay_fraction + 0.022f * organic_matter_percentage
        - 0.018f * sand_fraction * organic_matter_percentage - 0.027f * clay_fraction * organic_matter_percentage
        - 0.584f * sand_fraction * clay_fraction + 0.078f;

    // Return full solution
    return 1.636f * theta_sat_minus_33_first + -0.107f;
}

// 0 kPa/saturated moisture, %v. Close to the volume of all pore space in soil.
float calc_theta_sat(float sand_fraction, float clay_fraction, float organic_matter_percentage)
{
    // Solve for theta_fc and theta_sat_minus_33
    float theta_fc           = calc_theta_fc(sand_fraction, clay_fraction, organic_matter_percentage);
    float theta_sat_minus_33 = calc_theta_sat_minus_33(sand_fraction, clay_fraction, organic_matter_percentage);


    // Return theta_sat
    return theta_fc + theta_sat_minus_33 - 0.097f * sand_fraction + 0.043f;
}

// Saturated conductivity, mm/h.
float k_sat(float sand_fraction, float clay_fraction, float organic_matter_percentage)
{
    // Calculate theta_fc, theta_wp, and theta_sat
    float theta_fc = calc_theta_fc(sand_fraction, clay_fraction, organic_matter_percentage);
    float theta_wp = calc_theta_wp(sand_fraction, clay_fraction, organic_matter_percentage);
    float theta_sat = calc_theta_sat(sand_fraction, clay_fraction, organic_matter_percentage);

    // Solve for coefficient of moisture tension B
    float coeff_B = (log(1500.0f) - log(33.0f)) / (log(theta_fc) - log(theta_wp));
    
    // Solve for lambda
    float lambda = 1.0f / coeff_B;

    // Return saturated conductivity
    return 1930.0f * pow(theta_sat - theta_fc, 3.0f - lambda);
}