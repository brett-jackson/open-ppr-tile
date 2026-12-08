#ifndef PENMAN_MONTEITH_H
#define PENMAN_MONTEITH_H


// Crop enum
typedef enum CROP_OPTIONS {
    // Small vegetables
    CROP_BROCCOLI,
    CROP_BRUSSEL_SPROUTS,
    //
    //
    CROP_COUNT
} CROP_OPTIONS;

typedef struct KC_ROW {
    double kc_ini;
    double kc_mid;
    double kc_end;
    double max_height;
} KC_ROW;

// Crop lookup table:
// Single (time-averaged) crop coefficients, Kc, and mean maximum plant heights for non stressed, 
// well-managed crops in subhumid climates (RHmin ≈≈≈≈ 45%, u2 ≈≈≈≈ 2 m/s) for use with the FAO 
// Penman-Monteith ETo.
const KC_ROW KC_CROP_LOOKUP[] = {
    /*     CROP NAME     */   /* Kc ini | Kc mid | Kc end | Max ht (m) */
    [CROP_BROCCOLI        ] = {  0.7,     1.05,    0.95,    0.3         },
};

#endif