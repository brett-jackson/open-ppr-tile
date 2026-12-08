#ifndef PENMAN_MONTEITH_H
#define PENMAN_MONTEITH_H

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

typedef struct KC_ROW {
    double kc_ini;
    double kc_mid;
    double kc_end;
    double max_height;
} KC_ROW;

// Crop lookup table (FAO-56 Table 12):
// Single (time-averaged) crop coefficients, Kc, and mean maximum plant heights for non-stressed,
// well-managed crops in subhumid climates (RHmin ~= 45%, u2 ~= 2 m/s) for use with the FAO
// Penman-Monteith ETo.
const KC_ROW KC_CROP_LOOKUP[CROP_COUNT] = {
  /*|                   CROP NAME                  |   | Kc ini | Kc mid | Kc end | Hmax m |*/

    // a. Small Vegetables (group Kc_ini = 0.7)
    [CROP_BROCCOLI                                 ] = { 0.70   , 1.05   , 0.95   , 0.30   },
    [CROP_BRUSSEL_SPROUTS                          ] = { 0.70   , 1.05   , 0.95   , 0.40   },
    [CROP_CABBAGE                                  ] = { 0.70   , 1.05   , 0.95   , 0.40   },
    [CROP_CARROTS                                  ] = { 0.70   , 1.05   , 0.95   , 0.30   },
    [CROP_CAULIFLOWER                              ] = { 0.70   , 1.05   , 0.95   , 0.40   },
    [CROP_CELERY                                   ] = { 0.70   , 1.05   , 1.00   , 0.60   },
    [CROP_GARLIC                                   ] = { 0.70   , 1.00   , 0.70   , 0.30   },
    [CROP_LETTUCE                                  ] = { 0.70   , 1.00   , 0.95   , 0.30   },
    [CROP_ONIONS_DRY                               ] = { 0.70   , 1.05   , 0.75   , 0.40   },
    [CROP_ONIONS_GREEN                             ] = { 0.70   , 1.00   , 1.00   , 0.30   },
    [CROP_ONIONS_SEED                              ] = { 0.70   , 1.05   , 0.80   , 0.50   },
    [CROP_SPINACH                                  ] = { 0.70   , 1.00   , 0.95   , 0.30   },
    [CROP_RADISH                                   ] = { 0.70   , 0.90   , 0.85   , 0.30   },

    // b. Vegetables - Solanum Family (Solanaceae) (group Kc_ini = 0.6)
    [CROP_EGG_PLANT                                ] = { 0.60   , 1.05   , 0.90   , 0.80   },
    [CROP_SWEET_PEPPERS                            ] = { 0.60   , 1.05   , 0.90   , 0.70   },
    [CROP_TOMATO                                   ] = { 0.60   , 1.15   , 0.80   , 0.60   }, // Kc_end: 0.70-0.90

    // c. Vegetables - Cucumber Family (Cucurbitaceae) (group Kc_ini = 0.5)
    [CROP_CANTALOUPE                               ] = { 0.50   , 0.85   , 0.60   , 0.30   },
    [CROP_CUCUMBER_FRESH_MARKET                    ] = { 0.60   , 1.00   , 0.75   , 0.30   },
    [CROP_CUCUMBER_MACHINE_HARVEST                 ] = { 0.50   , 1.00   , 0.90   , 0.30   },
    [CROP_PUMPKIN_WINTER_SQUASH                    ] = { 0.50   , 1.00   , 0.80   , 0.40   },
    [CROP_SQUASH_ZUCCHINI                          ] = { 0.50   , 0.95   , 0.75   , 0.30   },
    [CROP_SWEET_MELONS                             ] = { 0.50   , 1.05   , 0.75   , 0.40   },
    [CROP_WATERMELON                               ] = { 0.40   , 1.00   , 0.75   , 0.40   },

    // d. Roots and Tubers (group Kc_ini = 0.5)
    [CROP_BEETS_TABLE                              ] = { 0.50   , 1.05   , 0.95   , 0.40   },
    [CROP_CASSAVA_YEAR_1                           ] = { 0.30   , 0.80   , 0.30   , 1.00   },
    [CROP_CASSAVA_YEAR_2                           ] = { 0.30   , 1.10   , 0.50   , 1.50   },
    [CROP_PARSNIP                                  ] = { 0.50   , 1.05   , 0.95   , 0.40   },
    [CROP_POTATO                                   ] = { 0.50   , 1.15   , 0.75   , 0.60   },
    [CROP_SWEET_POTATO                             ] = { 0.50   , 1.15   , 0.65   , 0.40   },
    [CROP_TURNIP_RUTABAGA                          ] = { 0.50   , 1.10   , 0.95   , 0.60   },
    [CROP_SUGAR_BEET                               ] = { 0.35   , 1.20   , 0.70   , 0.50   },

    // e. Legumes (Leguminosae) (group Kc_ini = 0.4)
    [CROP_BEANS_GREEN                              ] = { 0.50   , 1.05   , 0.90   , 0.40   },
    [CROP_BEANS_DRY_PULSES                         ] = { 0.40   , 1.15   , 0.35   , 0.40   },
    [CROP_CHICK_PEA                                ] = { 0.40   , 1.00   , 0.35   , 0.40   },
    [CROP_FABABEAN_FRESH                           ] = { 0.50   , 1.15   , 1.10   , 0.80   },
    [CROP_FABABEAN_DRY_SEED                        ] = { 0.50   , 1.15   , 0.30   , 0.80   },
    [CROP_GARBANZO                                 ] = { 0.40   , 1.15   , 0.35   , 0.80   },
    [CROP_GREEN_GRAM_COWPEAS                       ] = { 0.40   , 1.05   , 0.475  , 0.40   }, // Kc_end: 0.60-0.35
    [CROP_GROUNDNUT_PEANUT                         ] = { 0.40   , 1.15   , 0.60   , 0.40   },
    [CROP_LENTIL                                   ] = { 0.40   , 1.10   , 0.30   , 0.50   },
    [CROP_PEAS_FRESH                               ] = { 0.50   , 1.15   , 1.10   , 0.50   },
    [CROP_PEAS_DRY_SEED                            ] = { 0.40   , 1.15   , 0.30   , 0.50   },
    [CROP_SOYBEANS                                 ] = { 0.40   , 1.15   , 0.50   , 0.75   }, // Hmax: 0.5-1.0

    // f. Perennial Vegetables (group Kc_ini = 0.5)
    [CROP_ARTICHOKES                               ] = { 0.50   , 1.00   , 0.95   , 0.70   },
    [CROP_ASPARAGUS                                ] = { 0.50   , 0.95   , 0.30   , 0.50   }, // Hmax: 0.2-0.8
    [CROP_MINT                                     ] = { 0.60   , 1.15   , 1.10   , 0.70   }, // Hmax: 0.6-0.8
    [CROP_STRAWBERRIES                             ] = { 0.40   , 0.85   , 0.75   , 0.20   },

    // g. Fibre Crops (group Kc_ini = 0.35)
    [CROP_COTTON                                   ] = { 0.35   , 1.175  , 0.60   , 1.35   }, // Kc_mid: 1.15-1.20; Kc_end: 0.70-0.50; Hmax: 1.2-1.5
    [CROP_FLAX                                     ] = { 0.35   , 1.10   , 0.25   , 1.20   },
    [CROP_SISAL                                    ] = { 0.35   , 0.55   , 0.55   , 1.50   }, // Kc_mid: 0.4-0.7; Kc_end: 0.4-0.7

    // h. Oil Crops (group Kc_ini = 0.35)
    [CROP_CASTORBEAN                               ] = { 0.35   , 1.15   , 0.55   , 0.30   },
    [CROP_RAPESEED_CANOLA                          ] = { 0.35   , 1.075  , 0.35   , 0.60   }, // Kc_mid: 1.0-1.15
    [CROP_SAFFLOWER                                ] = { 0.35   , 1.075  , 0.25   , 0.80   }, // Kc_mid: 1.0-1.15
    [CROP_SESAME                                   ] = { 0.35   , 1.10   , 0.25   , 1.00   },
    [CROP_SUNFLOWER                                ] = { 0.35   , 1.075  , 0.35   , 2.00   }, // Kc_mid: 1.0-1.15

    // i. Cereals (group Kc_ini = 0.3)
    [CROP_BARLEY                                   ] = { 0.30   , 1.15   , 0.25   , 1.00   },
    [CROP_OATS                                     ] = { 0.30   , 1.15   , 0.25   , 1.00   },
    [CROP_SPRING_WHEAT                             ] = { 0.30   , 1.15   , 0.325  , 1.00   }, // Kc_end: 0.25-0.4
    [CROP_WINTER_WHEAT_FROZEN                      ] = { 0.40   , 1.15   , 0.325  , 1.00   }, // Kc_end: 0.25-0.4
    [CROP_WINTER_WHEAT_NON_FROZEN                  ] = { 0.70   , 1.15   , 0.325  , 1.00   }, // Kc_end: 0.25-0.4
    [CROP_MAIZE_FIELD                              ] = { 0.30   , 1.20   , 0.35   , 2.00   }, // Kc_end: 0.60 (high moisture) / 0.35 (dry grain)
    [CROP_MAIZE_SWEET                              ] = { 0.30   , 1.15   , 1.05   , 1.50   },
    [CROP_MILLET                                   ] = { 0.30   , 1.00   , 0.30   , 1.50   },
    [CROP_SORGHUM_GRAIN                            ] = { 0.30   , 1.05   , 0.55   , 1.50   }, // Kc_mid: 1.00-1.10; Hmax: 1-2
    [CROP_SORGHUM_SWEET                            ] = { 0.30   , 1.20   , 1.05   , 3.00   }, // Hmax: 2-4
    [CROP_RICE                                     ] = { 1.05   , 1.20   , 0.75   , 1.00   }, // Kc_end: 0.90-0.60

    // j. Forages
    [CROP_ALFALFA_HAY_AVG                          ] = { 0.40   , 0.95   , 0.90   , 0.70   },
    [CROP_ALFALFA_HAY_INDIVIDUAL                   ] = { 0.40   , 1.20   , 1.15   , 0.70   },
    [CROP_ALFALFA_SEED                             ] = { 0.40   , 0.50   , 0.50   , 0.70   },
    [CROP_BERMUDA_HAY_AVG                          ] = { 0.55   , 1.00   , 0.85   , 0.35   },
    [CROP_BERMUDA_SEED                             ] = { 0.35   , 0.90   , 0.65   , 0.40   },
    [CROP_CLOVER_HAY_AVG                           ] = { 0.40   , 0.90   , 0.85   , 0.60   },
    [CROP_CLOVER_HAY_INDIVIDUAL                    ] = { 0.40   , 1.15   , 1.10   , 0.60   },
    [CROP_RYE_GRASS_HAY_AVG                        ] = { 0.95   , 1.05   , 1.00   , 0.30   },
    [CROP_SUDAN_GRASS_HAY_AVG                      ] = { 0.50   , 0.90   , 0.85   , 1.20   },
    [CROP_SUDAN_GRASS_HAY_INDIVIDUAL               ] = { 0.50   , 1.15   , 1.10   , 1.20   },
    [CROP_GRAZING_PASTURE_ROTATED                  ] = { 0.40   , 0.95   , 0.85   , 0.225  }, // Kc_mid: 0.85-1.05; Hmax: 0.15-0.30
    [CROP_GRAZING_PASTURE_EXTENSIVE                ] = { 0.30   , 0.75   , 0.75   , 0.10   },
    [CROP_TURF_GRASS_COOL                          ] = { 0.90   , 0.95   , 0.95   , 0.10   },
    [CROP_TURF_GRASS_WARM                          ] = { 0.80   , 0.85   , 0.85   , 0.10   },

    // k. Sugar Cane
    [CROP_SUGAR_CANE                               ] = { 0.40   , 1.25   , 0.75   , 3.00   },

    // l. Tropical Fruits and Trees
    [CROP_BANANA_YEAR_1                            ] = { 0.50   , 1.10   , 1.00   , 3.00   },
    [CROP_BANANA_YEAR_2                            ] = { 1.00   , 1.20   , 1.10   , 4.00   },
    [CROP_CACAO                                    ] = { 1.00   , 1.05   , 1.05   , 3.00   },
    [CROP_COFFEE_BARE                              ] = { 0.90   , 0.95   , 0.95   , 2.50   }, // Hmax: 2-3
    [CROP_COFFEE_WEEDS                             ] = { 1.05   , 1.10   , 1.10   , 2.50   }, // Hmax: 2-3
    [CROP_DATE_PALMS                               ] = { 0.90   , 0.95   , 0.95   , 8.00   },
    [CROP_PALM_TREES                               ] = { 0.95   , 1.00   , 1.00   , 8.00   },
    [CROP_PINEAPPLE_BARE                           ] = { 0.50   , 0.30   , 0.30   , 0.90   }, // Hmax: 0.6-1.2
    [CROP_PINEAPPLE_GRASS                          ] = { 0.50   , 0.50   , 0.50   , 0.90   }, // Hmax: 0.6-1.2
    [CROP_RUBBER_TREES                             ] = { 0.95   , 1.00   , 1.00   , 10.00  },
    [CROP_TEA_NON_SHADED                           ] = { 0.95   , 1.00   , 1.00   , 1.50   },
    [CROP_TEA_SHADED                               ] = { 1.10   , 1.15   , 1.15   , 2.00   },

    // m. Grapes and Berries
    [CROP_BERRIES_BUSHES                           ] = { 0.30   , 1.05   , 0.50   , 1.50   },
    [CROP_GRAPES_TABLE_RAISIN                      ] = { 0.30   , 0.85   , 0.45   , 2.00   },
    [CROP_GRAPES_WINE                              ] = { 0.30   , 0.70   , 0.45   , 1.75   }, // Hmax: 1.5-2
    [CROP_HOPS                                     ] = { 0.30   , 1.05   , 0.85   , 5.00   },

    // n. Fruit Trees
    [CROP_ALMONDS_NO_COVER                         ] = { 0.40   , 0.90   , 0.65   , 5.00   },
    [CROP_APPLES_CHERRIES_PEARS_NO_COVER_FROST     ] = { 0.45   , 0.95   , 0.70   , 4.00   },
    [CROP_APPLES_CHERRIES_PEARS_NO_COVER_NO_FROST  ] = { 0.60   , 0.95   , 0.75   , 4.00   },
    [CROP_APPLES_CHERRIES_PEARS_COVER_FROST        ] = { 0.50   , 1.20   , 0.95   , 4.00   },
    [CROP_APPLES_CHERRIES_PEARS_COVER_NO_FROST     ] = { 0.80   , 1.20   , 0.85   , 4.00   },
    [CROP_STONE_FRUIT_NO_COVER_FROST               ] = { 0.45   , 0.90   , 0.65   , 3.00   }, // Apricots, Peaches, Stone Fruit
    [CROP_STONE_FRUIT_NO_COVER_NO_FROST            ] = { 0.55   , 0.90   , 0.65   , 3.00   },
    [CROP_STONE_FRUIT_COVER_FROST                  ] = { 0.50   , 1.15   , 0.90   , 3.00   },
    [CROP_STONE_FRUIT_COVER_NO_FROST               ] = { 0.80   , 1.15   , 0.85   , 3.00   },
    [CROP_AVOCADO_NO_COVER                         ] = { 0.60   , 0.85   , 0.75   , 3.00   },
    [CROP_CITRUS_NO_COVER_70                       ] = { 0.70   , 0.65   , 0.70   , 4.00   },
    [CROP_CITRUS_NO_COVER_50                       ] = { 0.65   , 0.60   , 0.65   , 3.00   },
    [CROP_CITRUS_NO_COVER_20                       ] = { 0.50   , 0.45   , 0.55   , 2.00   },
    [CROP_CITRUS_COVER_70                          ] = { 0.75   , 0.70   , 0.75   , 4.00   },
    [CROP_CITRUS_COVER_50                          ] = { 0.80   , 0.80   , 0.80   , 3.00   },
    [CROP_CITRUS_COVER_20                          ] = { 0.85   , 0.85   , 0.85   , 2.00   },
    [CROP_CONIFER_TREES                            ] = { 1.00   , 1.00   , 1.00   , 10.00  },
    [CROP_KIWI                                     ] = { 0.40   , 1.05   , 1.05   , 3.00   },
    [CROP_OLIVES                                   ] = { 0.65   , 0.70   , 0.70   , 4.00   }, // Hmax: 3-5
    [CROP_PISTACHIOS_NO_COVER                      ] = { 0.40   , 1.10   , 0.45   , 4.00   }, // Hmax: 3-5
    [CROP_WALNUT_ORCHARD                           ] = { 0.50   , 1.10   , 0.65   , 4.50   }, // Hmax: 4-5

    // o. Wetlands - temperate climate
    [CROP_CATTAILS_BULRUSHES_FROST                 ] = { 0.30   , 1.20   , 0.30   , 2.00   },
    [CROP_CATTAILS_BULRUSHES_NO_FROST              ] = { 0.60   , 1.20   , 0.60   , 2.00   },
    [CROP_WETLAND_SHORT_VEG_NO_FROST               ] = { 1.05   , 1.10   , 1.10   , 0.30   },
    [CROP_REED_SWAMP_STANDING_WATER                ] = { 1.00   , 1.20   , 1.00   , 2.00   }, // Hmax: 1-3
    [CROP_REED_SWAMP_MOIST_SOIL                    ] = { 0.90   , 1.20   , 0.70   , 2.00   }, // Hmax: 1-3

    // p. Special
    [CROP_OPEN_WATER_SHALLOW                       ] = { 1.05   , 1.05   , 1.05   , 0.00   }, // <2 m depth; Kc_ini & Hmax blank in FAO-56
    [CROP_OPEN_WATER_DEEP                          ] = { 0.65   , 0.65   , 1.25   , 0.00   }, // >5 m clear; Kc_ini blank (0.65 spring/summer, 1.25 fall/winter)
};

#endif