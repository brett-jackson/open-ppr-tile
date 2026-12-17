#ifndef CROP_ET_H
#define CROP_ET_H

#include <stdint.h>

// Standard values
#define KC_DEFAULT 0.3
#define ZR_DEFAULT 0.15

// FAO-56 Table 12 Crops
typedef enum CROP_OPTIONS {
    // a. Small Vegetables
    CROP_BROCCOLI,
    CROP_BRUSSEL_SPROUTS,
    CROP_CABBAGE,
    CROP_CARROTS,
    CROP_CAULIFLOWER,
    CROP_CELERY,
    CROP_GARLIC,
    CROP_LETTUCE,
    CROP_ONIONS_DRY,
    CROP_ONIONS_GREEN,
    CROP_ONIONS_SEED,
    CROP_SPINACH,
    CROP_RADISH,

    // b. Vegetables - Solanum Family (Solanaceae)
    CROP_EGG_PLANT,
    CROP_SWEET_PEPPERS,
    CROP_TOMATO,

    // c. Vegetables - Cucumber Family (Cucurbitaceae)
    CROP_CANTALOUPE,
    CROP_CUCUMBER_FRESH_MARKET,
    CROP_CUCUMBER_MACHINE_HARVEST,
    CROP_PUMPKIN_WINTER_SQUASH,
    CROP_SQUASH_ZUCCHINI,
    CROP_SWEET_MELONS,
    CROP_WATERMELON,

    // d. Roots and Tubers
    CROP_BEETS_TABLE,
    CROP_CASSAVA_YEAR_1,
    CROP_CASSAVA_YEAR_2,
    CROP_PARSNIP,
    CROP_POTATO,
    CROP_SWEET_POTATO,
    CROP_TURNIP_RUTABAGA,
    CROP_SUGAR_BEET,

    // e. Legumes (Leguminosae)
    CROP_BEANS_GREEN,
    CROP_BEANS_DRY_PULSES,
    CROP_CHICK_PEA,
    CROP_FABABEAN_FRESH,
    CROP_FABABEAN_DRY_SEED,
    CROP_GARBANZO,
    CROP_GREEN_GRAM_COWPEAS,
    CROP_GROUNDNUT_PEANUT,
    CROP_LENTIL,
    CROP_PEAS_FRESH,
    CROP_PEAS_DRY_SEED,
    CROP_SOYBEANS,

    // f. Perennial Vegetables (with winter dormancy and initially bare or mulched soil)
    CROP_ARTICHOKES,
    CROP_ASPARAGUS,
    CROP_MINT,
    CROP_STRAWBERRIES,

    // g. Fibre Crops
    CROP_COTTON,
    CROP_FLAX,
    CROP_SISAL,

    // h. Oil Crops
    CROP_CASTORBEAN,
    CROP_RAPESEED_CANOLA,
    CROP_SAFFLOWER,
    CROP_SESAME,
    CROP_SUNFLOWER,

    // i. Cereals
    CROP_BARLEY,
    CROP_OATS,
    CROP_SPRING_WHEAT,
    CROP_WINTER_WHEAT_FROZEN,
    CROP_WINTER_WHEAT_NON_FROZEN,
    CROP_MAIZE_FIELD,
    CROP_MAIZE_SWEET,
    CROP_MILLET,
    CROP_SORGHUM_GRAIN,
    CROP_SORGHUM_SWEET,
    CROP_RICE,

    // j. Forages
    CROP_ALFALFA_HAY_AVG,
    CROP_ALFALFA_HAY_INDIVIDUAL,
    CROP_ALFALFA_SEED,
    CROP_BERMUDA_HAY_AVG,
    CROP_BERMUDA_SEED,
    CROP_CLOVER_HAY_AVG,
    CROP_CLOVER_HAY_INDIVIDUAL,
    CROP_RYE_GRASS_HAY_AVG,
    CROP_SUDAN_GRASS_HAY_AVG,
    CROP_SUDAN_GRASS_HAY_INDIVIDUAL,
    CROP_GRAZING_PASTURE_ROTATED,
    CROP_GRAZING_PASTURE_EXTENSIVE,
    CROP_TURF_GRASS_COOL,
    CROP_TURF_GRASS_WARM,

    // k. Sugar Cane
    CROP_SUGAR_CANE,

    // l. Tropical Fruits and Trees
    CROP_BANANA_YEAR_1,
    CROP_BANANA_YEAR_2,
    CROP_CACAO,
    CROP_COFFEE_BARE,
    CROP_COFFEE_WEEDS,
    CROP_DATE_PALMS,
    CROP_PALM_TREES,
    CROP_PINEAPPLE_BARE,
    CROP_PINEAPPLE_GRASS,
    CROP_RUBBER_TREES,
    CROP_TEA_NON_SHADED,
    CROP_TEA_SHADED,

    // m. Grapes and Berries
    CROP_BERRIES_BUSHES,
    CROP_GRAPES_TABLE_RAISIN,
    CROP_GRAPES_WINE,
    CROP_HOPS,

    // n. Fruit Trees
    CROP_ALMONDS_NO_COVER,
    CROP_APPLES_CHERRIES_PEARS_NO_COVER_FROST,
    CROP_APPLES_CHERRIES_PEARS_NO_COVER_NO_FROST,
    CROP_APPLES_CHERRIES_PEARS_COVER_FROST,
    CROP_APPLES_CHERRIES_PEARS_COVER_NO_FROST,
    CROP_STONE_FRUIT_NO_COVER_FROST,
    CROP_STONE_FRUIT_NO_COVER_NO_FROST,
    CROP_STONE_FRUIT_COVER_FROST,
    CROP_STONE_FRUIT_COVER_NO_FROST,
    CROP_AVOCADO_NO_COVER,
    CROP_CITRUS_NO_COVER_70,
    CROP_CITRUS_NO_COVER_50,
    CROP_CITRUS_NO_COVER_20,
    CROP_CITRUS_COVER_70,
    CROP_CITRUS_COVER_50,
    CROP_CITRUS_COVER_20,
    CROP_CONIFER_TREES,
    CROP_KIWI,
    CROP_OLIVES,
    CROP_PISTACHIOS_NO_COVER,
    CROP_WALNUT_ORCHARD,

    // o. Wetlands - temperate climate
    CROP_CATTAILS_BULRUSHES_FROST,
    CROP_CATTAILS_BULRUSHES_NO_FROST,
    CROP_WETLAND_SHORT_VEG_NO_FROST,
    CROP_REED_SWAMP_STANDING_WATER,
    CROP_REED_SWAMP_MOIST_SOIL,

    // p. Special
    CROP_OPEN_WATER_SHALLOW,
    CROP_OPEN_WATER_DEEP,

    CROP_COUNT
} CROP_OPTIONS;

typedef enum PPR_STATES
{
    IOWA,
    MINNESOTA,
    MONTANA,
    NEBRASKA,
    NORTH_DAKOTA,
    SOUTH_DAKOTA,

    PPR_STATE_COUNT
} PPR_STATES;

#define DOY_NA 0U

typedef struct KC_ROW {
    // FAO-56 Table 12
    double kc_ini;
    double kc_mid;
    double kc_end;
    double max_height;
    // FAO-56 Table 11
    double fL_ini; // Fraction of development occupied by this state
    double fL_dev;
    double fL_mid;
    double fL_late;
    // FAO-56 Table 22
    double zr_min_m;
    double zr_max_m; 
    double p_depl;   // soil water depletion factor under no-stress conditions
} KC_ROW;

typedef struct STATE_CROP_ROW {
    CROP_OPTIONS crop;
    
    uint32_t acres_2009;

    uint16_t planted_5_pct;    // 5  % planted
    uint16_t planted_15_pct;   // 15 % planted
    uint16_t planted_85_pct;   // 85 % planted
    uint16_t planted_95_pct;   // 95 % planted

    uint16_t harvested_5_pct;  // 5  % harvested
    uint16_t harvested_15_pct; // 15 % harvested
    uint16_t harvested_85_pct; // 85 % harvested
    uint16_t harvested_95_pct; // 95 % harvested
} STATE_CROP_ROW;

/* Functions */
const KC_ROW * kc_row_lookup(CROP_OPTIONS crop);
const STATE_CROP_ROW * state_crop_table_lookup(PPR_STATES state, int * table_size);
const STATE_CROP_ROW * state_crop_row_lookup(PPR_STATES state, CROP_OPTIONS crop);
double kc_interp(PPR_STATES state, CROP_OPTIONS crop, int day_of_year);
double zr_interp(PPR_STATES state, CROP_OPTIONS crop, int day_of_year);

#endif