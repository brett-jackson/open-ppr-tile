#include "crop_et.h"
#include <stddef.h>
#include <stdio.h>
#include <math.h>
#include "constants.h"

const KC_ROW * kc_row_lookup(CROP_OPTIONS crop)
{
    // Crop lookup table from FAO-56 Table 12 & Table 11*:
    // "Single (time-averaged) crop coefficients, Kc, and mean maximum plant heights for non-stressed,
    //  well-managed crops in subhumid climates (RHmin ~= 45%, u2 ~= 2 m/s) for use with the FAO
    //  Penman-Monteith ETo."
    // * Entries with asterisks estimate fractions from Table 11 to fill in missing FAO-56 data.
    static const KC_ROW KC_CROP_LOOKUP[CROP_COUNT] = {
                                                         /*|--------- FAO-56 TABLE 12 ---------|--------- FAO-56 TABLE 11 ---------|    |-------- NASS STATES --------|-------------------- COMMENTS -------------------|*/
      /*|                  CROP NAME                   |   | Kc ini | Kc mid | Kc end | Hmax m | fL ini | fL dev | fL mid | fL lt  |    | IA | MN | MT | NE | ND | SD | FAO-56 T11 Basis     | Notes                    |*/

        // a. Small Vegetables (group Kc_ini = 0.7)
        [CROP_BROCCOLI                                 ] = { 0.70   , 1.05   , 0.95   , 0.30   , 0.259  , 0.334  , 0.296  , 0.111  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_BRUSSEL_SPROUTS                          ] = { 0.70   , 1.05   , 0.95   , 0.40   , 0.250  , 0.375  , 0.250  , 0.125  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CABBAGE                                  ] = { 0.70   , 1.05   , 0.95   , 0.40   , 0.242  , 0.364  , 0.303  , 0.091  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CARROTS                                  ] = { 0.70   , 1.05   , 0.95   , 0.30   , 0.200  , 0.267  , 0.400  , 0.133  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CAULIFLOWER                              ] = { 0.70   , 1.05   , 0.95   , 0.40   , 0.250  , 0.357  , 0.286  , 0.107  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CELERY                                   ] = { 0.70   , 1.05   , 1.00   , 0.60   , 0.200  , 0.320  , 0.360  , 0.120  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GARLIC                                   ] = { 0.70   , 1.00   , 0.70   , 0.30   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_LETTUCE                                  ] = { 0.70   , 1.00   , 0.95   , 0.30   , 0.267  , 0.400  , 0.200  , 0.133  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_ONIONS_DRY                               ] = { 0.70   , 1.05   , 0.75   , 0.40   , 0.100  , 0.166  , 0.467  , 0.267  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_ONIONS_GREEN                             ] = { 0.70   , 1.00   , 1.00   , 0.30   , 0.357  , 0.429  , 0.143  , 0.071  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_ONIONS_SEED                              ] = { 0.70   , 1.05   , 0.80   , 0.50   , 0.073  , 0.164  , 0.600  , 0.163  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SPINACH                                  ] = { 0.70   , 1.00   , 0.95   , 0.30   , 0.333  , 0.333  , 0.250  , 0.084  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_RADISH                                   ] = { 0.70   , 0.90   , 0.85   , 0.30   , 0.143  , 0.286  , 0.428  , 0.143  }, /*|    |    |    |    |    |    |                      |*/

        // b. Vegetables - Solanum Family (Solanaceae) (group Kc_ini = 0.6)
        [CROP_EGG_PLANT                                ] = { 0.60   , 1.05   , 0.90   , 0.80   , 0.214  , 0.321  , 0.286  , 0.179  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SWEET_PEPPERS                            ] = { 0.60   , 1.05   , 0.90   , 0.70   , 0.240  , 0.280  , 0.320  , 0.160  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TOMATO                                   ] = { 0.60   , 1.15   , 0.80   , 0.60   , 0.226  , 0.258  , 0.323  , 0.193  }, /*|    |    |    |    |    |    |                      |*/ // Kc_end: 0.70-0.90

        // c. Vegetables - Cucumber Family (Cucurbitaceae) (group Kc_ini = 0.5)
        [CROP_CANTALOUPE                               ] = { 0.50   , 0.85   , 0.60   , 0.30   , 0.250  , 0.375  , 0.292  , 0.083  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CUCUMBER_FRESH_MARKET                    ] = { 0.60   , 1.00   , 0.75   , 0.30   , 0.190  , 0.286  , 0.381  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CUCUMBER_MACHINE_HARVEST                 ] = { 0.50   , 1.00   , 0.90   , 0.30   , 0.190  , 0.286  , 0.381  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PUMPKIN_WINTER_SQUASH                    ] = { 0.50   , 1.00   , 0.80   , 0.40   , 0.208  , 0.292  , 0.292  , 0.208  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SQUASH_ZUCCHINI                          ] = { 0.50   , 0.95   , 0.75   , 0.30   , 0.222  , 0.333  , 0.278  , 0.167  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SWEET_MELONS                             ] = { 0.50   , 1.05   , 0.75   , 0.40   , 0.208  , 0.292  , 0.333  , 0.167  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_WATERMELON                               ] = { 0.40   , 1.00   , 0.75   , 0.40   , 0.182  , 0.273  , 0.273  , 0.272  }, /*|    |    |    |    |    |    |                      |*/

        // d. Roots and Tubers (group Kc_ini = 0.5)
        [CROP_BEETS_TABLE                              ] = { 0.50   , 1.05   , 0.95   , 0.40   , 0.214  , 0.357  , 0.286  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CASSAVA_YEAR_1                           ] = { 0.30   , 0.80   , 0.30   , 1.00   , 0.095  , 0.190  , 0.429  , 0.286  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CASSAVA_YEAR_2                           ] = { 0.30   , 1.10   , 0.50   , 1.50   , 0.417  , 0.111  , 0.305  , 0.167  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PARSNIP                                  ] = { 0.50   , 1.05   , 0.95   , 0.40   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_POTATO                                   ] = { 0.50   , 1.15   , 0.75   , 0.60   , 0.192  , 0.231  , 0.346  , 0.231  }, /*|    |  X |  X |    |  X |    | Continental Climate  |*/
        [CROP_SWEET_POTATO                             ] = { 0.50   , 1.15   , 0.65   , 0.40   , 0.133  , 0.200  , 0.400  , 0.267  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TURNIP_RUTABAGA                          ] = { 0.50   , 1.10   , 0.95   , 0.60   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SUGAR_BEET                               ] = { 0.35   , 1.20   , 0.70   , 0.50   , 0.278  , 0.222  , 0.278  , 0.222  }, /*|    |  X |  X |  X |  X |    | Idaho, USA           |*/

        // e. Legumes (Leguminosae) (group Kc_ini = 0.4)
        [CROP_BEANS_GREEN                              ] = { 0.50   , 1.05   , 0.90   , 0.40   , 0.222  , 0.334  , 0.333  , 0.111  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_BEANS_DRY_PULSES                         ] = { 0.40   , 1.15   , 0.35   , 0.40   , 0.182  , 0.273  , 0.363  , 0.182  }, /*|    |  X |  X |  X |  X |    | Continental Climates |*/
        [CROP_CHICK_PEA                                ] = { 0.40   , 1.00   , 0.35   , 0.40   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_FABABEAN_FRESH                           ] = { 0.50   , 1.15   , 1.10   , 0.80   , 0.167  , 0.278  , 0.389  , 0.166  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_FABABEAN_DRY_SEED                        ] = { 0.50   , 1.15   , 0.30   , 0.80   , 0.383  , 0.192  , 0.170  , 0.255  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GARBANZO                                 ] = { 0.40   , 1.15   , 0.35   , 0.80   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GREEN_GRAM_COWPEAS                       ] = { 0.40   , 1.05   , 0.475  , 0.40   , 0.200  , 0.300  , 0.300  , 0.200  }, /*|    |    |    |    |    |    |                      |*/ // Kc_end: 0.60-0.35
        [CROP_GROUNDNUT_PEANUT                         ] = { 0.40   , 1.15   , 0.60   , 0.40   , 0.250  , 0.250  , 0.250  , 0.250  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_LENTIL                                   ] = { 0.40   , 1.10   , 0.30   , 0.50   , 0.133  , 0.200  , 0.400  , 0.267  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PEAS_FRESH                               ] = { 0.50   , 1.15   , 1.10   , 0.50   , 0.318  , 0.227  , 0.273  , 0.182  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PEAS_DRY_SEED                            ] = { 0.40   , 1.15   , 0.30   , 0.50   , 0.318  , 0.227  , 0.273  , 0.182  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SOYBEANS                                 ] = { 0.40   , 1.15   , 0.50   , 0.75   , 0.143  , 0.250  , 0.428  , 0.179  }, /*|  X |  X |    |  X |  X |  X | Central USA          |*/ // Hmax: 0.5-1.0

        // f. Perennial Vegetables (group Kc_ini = 0.5)
        [CROP_ARTICHOKES                               ] = { 0.50   , 1.00   , 0.95   , 0.70   , 0.062  , 0.077  , 0.769  , 0.092  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_ASPARAGUS                                ] = { 0.50   , 0.95   , 0.30   , 0.50   , 0.217  , 0.131  , 0.435  , 0.217  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 0.2-0.8
        [CROP_MINT                                     ] = { 0.60   , 1.15   , 1.10   , 0.70   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 0.6-0.8
        [CROP_STRAWBERRIES                             ] = { 0.40   , 0.85   , 0.75   , 0.20   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/

        // g. Fibre Crops (group Kc_ini = 0.35)
        [CROP_COTTON                                   ] = { 0.35   , 1.175  , 0.60   , 1.35   , 0.167  , 0.278  , 0.305  , 0.250  }, /*|    |    |    |    |    |    |                      |*/ // Kc_mid: 1.15-1.20; Kc_end: 0.70-0.50; Hmax: 1.2-1.5
        [CROP_FLAX                                     ] = { 0.35   , 1.10   , 0.25   , 1.20   , 0.167  , 0.233  , 0.333  , 0.267  }, /*|    |    |    |    |  X |    | Europe               |*/
        [CROP_SISAL                                    ] = { 0.35   , 0.55   , 0.55   , 1.50   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Kc_mid: 0.4-0.7; Kc_end: 0.4-0.7

        // h. Oil Crops (group Kc_ini = 0.35)
        [CROP_CASTORBEAN                               ] = { 0.35   , 1.15   , 0.55   , 0.30   , 0.139  , 0.222  , 0.361  , 0.278  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_RAPESEED_CANOLA                          ] = { 0.35   , 1.075  , 0.35   , 0.60   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Kc_mid: 1.0-1.15
        [CROP_SAFFLOWER                                ] = { 0.35   , 1.075  , 0.25   , 0.80   , 0.173  , 0.241  , 0.379  , 0.207  }, /*|    |    |    |    |    |    |                      |*/ // Kc_mid: 1.0-1.15
        [CROP_SESAME                                   ] = { 0.35   , 1.10   , 0.25   , 1.00   , 0.182  , 0.273  , 0.363  , 0.182  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SUNFLOWER                                ] = { 0.35   , 1.075  , 0.35   , 2.00   , 0.193  , 0.269  , 0.346  , 0.192  }, /*|    |  X |    |  X |  X |  X | Medit.; California   |*/ // Kc_mid: 1.0-1.15

        // i. Cereals (group Kc_ini = 0.3)
        [CROP_BARLEY                                   ] = { 0.30   , 1.15   , 0.25   , 1.00   , 0.148  , 0.185  , 0.445  , 0.222  }, /*|    |  X |  X |    |  X |  X | 35-45 deg L          |*/
        [CROP_OATS                                     ] = { 0.30   , 1.15   , 0.25   , 1.00   , 0.148  , 0.185  , 0.445  , 0.222  }, /*|  X |  X |  X |  X |  X |  X | 35-45 deg L          |*/
        [CROP_SPRING_WHEAT                             ] = { 0.30   , 1.15   , 0.325  , 1.00   , 0.148  , 0.185  , 0.445  , 0.222  }, /*|    |  X |  X |    |  X |  X | 35-45 deg L          |*/ // Kc_end: 0.25-0.4
        [CROP_WINTER_WHEAT_FROZEN                      ] = { 0.40   , 1.15   , 0.325  , 1.00   , 0.477  , 0.224  , 0.224  , 0.075  }, /*|  X |  X |  X |  X |  X |  X | Idaho, USA           |*/ // Kc_end: 0.25-0.4
        [CROP_WINTER_WHEAT_NON_FROZEN                  ] = { 0.70   , 1.15   , 0.325  , 1.00   , 0.111  , 0.333  , 0.389  , 0.167  }, /*|    |    |    |    |    |    |                      |*/ // Kc_end: 0.25-0.4
        [CROP_MAIZE_FIELD                              ] = { 0.30   , 1.20   , 0.35   , 2.00   , 0.177  , 0.235  , 0.294  , 0.294  }, /*|  X |  X |  X |  X |  X |  X | Idaho, USA           |*/ // Kc_end: 0.60 (high moisture) / 0.35 (dry grain)
        [CROP_MAIZE_SWEET                              ] = { 0.30   , 1.15   , 1.05   , 1.50   , 0.300  , 0.300  , 0.300  , 0.100  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_MILLET                                   ] = { 0.30   , 1.00   , 0.30   , 1.50   , 0.143  , 0.214  , 0.393  , 0.250  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SORGHUM_GRAIN                            ] = { 0.30   , 1.05   , 0.55   , 1.50   , 0.160  , 0.280  , 0.320  , 0.240  }, /*|    |    |    |  X |    |  X | USA, Pakis., Med.    |*/ // Kc_mid: 1.00-1.10; Hmax: 1-2
        [CROP_SORGHUM_SWEET                            ] = { 0.30   , 1.20   , 1.05   , 3.00   , 0.160  , 0.280  , 0.320  , 0.240  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 2-4
        [CROP_RICE                                     ] = { 1.05   , 1.20   , 0.75   , 1.00   , 0.200  , 0.200  , 0.400  , 0.200  }, /*|    |    |    |    |    |    |                      |*/ // Kc_end: 0.90-0.60

        // j. Forages
        [CROP_ALFALFA_HAY_AVG                          ] = { 0.40   , 0.95   , 0.90   , 0.70   , 0.061  , 0.182  , 0.696  , 0.061  }, /*|  X |  X |  X |  X |  X |  X | Total season (var.)* |*/ // * Est. 10/30/115/10 d (Table 11 lists 10/30/var./var.)
        [CROP_ALFALFA_HAY_INDIVIDUAL                   ] = { 0.40   , 1.20   , 1.15   , 0.70   , 0.134  , 0.400  , 0.333  , 0.133  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_ALFALFA_SEED                             ] = { 0.40   , 0.50   , 0.50   , 0.70   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_BERMUDA_HAY_AVG                          ] = { 0.55   , 1.00   , 0.85   , 0.35   , 0.074  , 0.111  , 0.556  , 0.259  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_BERMUDA_SEED                             ] = { 0.35   , 0.90   , 0.65   , 0.40   , 0.095  , 0.238  , 0.334  , 0.333  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CLOVER_HAY_AVG                           ] = { 0.40   , 0.90   , 0.85   , 0.60   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CLOVER_HAY_INDIVIDUAL                    ] = { 0.40   , 1.15   , 1.10   , 0.60   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_RYE_GRASS_HAY_AVG                        ] = { 0.95   , 1.05   , 1.00   , 0.30   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SUDAN_GRASS_HAY_AVG                      ] = { 0.50   , 0.90   , 0.85   , 1.20   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_SUDAN_GRASS_HAY_INDIVIDUAL               ] = { 0.50   , 1.15   , 1.10   , 1.20   , 0.333  , 0.333  , 0.200  , 0.134  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GRAZING_PASTURE_ROTATED                  ] = { 0.40   , 0.95   , 0.85   , 0.225  , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Kc_mid: 0.85-1.05; Hmax: 0.15-0.30
        [CROP_GRAZING_PASTURE_EXTENSIVE                ] = { 0.30   , 0.75   , 0.75   , 0.10   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TURF_GRASS_COOL                          ] = { 0.90   , 0.95   , 0.95   , 0.10   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TURF_GRASS_WARM                          ] = { 0.80   , 0.85   , 0.85   , 0.10   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/

        // k. Sugar Cane
        [CROP_SUGAR_CANE                               ] = { 0.40   , 1.25   , 0.75   , 3.00   , 0.087  , 0.148  , 0.469  , 0.296  }, /*|    |    |    |    |    |    |                      |*/

        // l. Tropical Fruits and Trees
        [CROP_BANANA_YEAR_1                            ] = { 0.50   , 1.10   , 1.00   , 3.00   , 0.308  , 0.231  , 0.307  , 0.154  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_BANANA_YEAR_2                            ] = { 1.00   , 1.20   , 1.10   , 4.00   , 0.329  , 0.164  , 0.493  , 0.014  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CACAO                                    ] = { 1.00   , 1.05   , 1.05   , 3.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_COFFEE_BARE                              ] = { 0.90   , 0.95   , 0.95   , 2.50   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 2-3
        [CROP_COFFEE_WEEDS                             ] = { 1.05   , 1.10   , 1.10   , 2.50   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 2-3
        [CROP_DATE_PALMS                               ] = { 0.90   , 0.95   , 0.95   , 8.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PALM_TREES                               ] = { 0.95   , 1.00   , 1.00   , 8.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_PINEAPPLE_BARE                           ] = { 0.50   , 0.30   , 0.30   , 0.90   , 0.076  , 0.152  , 0.759  , 0.013  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 0.6-1.2
        [CROP_PINEAPPLE_GRASS                          ] = { 0.50   , 0.50   , 0.50   , 0.90   , 0.076  , 0.152  , 0.759  , 0.013  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 0.6-1.2
        [CROP_RUBBER_TREES                             ] = { 0.95   , 1.00   , 1.00   , 10.00  , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TEA_NON_SHADED                           ] = { 0.95   , 1.00   , 1.00   , 1.50   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_TEA_SHADED                               ] = { 1.10   , 1.15   , 1.15   , 2.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/

        // m. Grapes and Berries
        [CROP_BERRIES_BUSHES                           ] = { 0.30   , 1.05   , 0.50   , 1.50   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GRAPES_TABLE_RAISIN                      ] = { 0.30   , 0.85   , 0.45   , 2.00   , 0.111  , 0.278  , 0.500  , 0.111  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_GRAPES_WINE                              ] = { 0.30   , 0.70   , 0.45   , 1.75   , 0.143  , 0.286  , 0.190  , 0.381  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 1.5-2
        [CROP_HOPS                                     ] = { 0.30   , 1.05   , 0.85   , 5.00   , 0.161  , 0.258  , 0.516  , 0.065  }, /*|    |    |    |    |    |    |                      |*/

        // n. Fruit Trees
        [CROP_ALMONDS_NO_COVER                         ] = { 0.40   , 0.90   , 0.65   , 5.00   , 0.095  , 0.333  , 0.429  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_APPLES_CHERRIES_PEARS_NO_COVER_FROST     ] = { 0.45   , 0.95   , 0.70   , 4.00   , 0.095  , 0.333  , 0.429  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_APPLES_CHERRIES_PEARS_NO_COVER_NO_FROST  ] = { 0.60   , 0.95   , 0.75   , 4.00   , 0.074  , 0.259  , 0.445  , 0.222  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_APPLES_CHERRIES_PEARS_COVER_FROST        ] = { 0.50   , 1.20   , 0.95   , 4.00   , 0.095  , 0.333  , 0.429  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_APPLES_CHERRIES_PEARS_COVER_NO_FROST     ] = { 0.80   , 1.20   , 0.85   , 4.00   , 0.074  , 0.259  , 0.445  , 0.222  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_STONE_FRUIT_NO_COVER_FROST               ] = { 0.45   , 0.90   , 0.65   , 3.00   , 0.095  , 0.333  , 0.429  , 0.143  }, /*|    |    |    |    |    |    |                      |*/ // Apricots, Peaches, Stone Fruit
        [CROP_STONE_FRUIT_NO_COVER_NO_FROST            ] = { 0.55   , 0.90   , 0.65   , 3.00   , 0.074  , 0.259  , 0.445  , 0.222  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_STONE_FRUIT_COVER_FROST                  ] = { 0.50   , 1.15   , 0.90   , 3.00   , 0.095  , 0.333  , 0.429  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_STONE_FRUIT_COVER_NO_FROST               ] = { 0.80   , 1.15   , 0.85   , 3.00   , 0.074  , 0.259  , 0.445  , 0.222  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_AVOCADO_NO_COVER                         ] = { 0.60   , 0.85   , 0.75   , 3.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_NO_COVER_70                       ] = { 0.70   , 0.65   , 0.70   , 4.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_NO_COVER_50                       ] = { 0.65   , 0.60   , 0.65   , 3.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_NO_COVER_20                       ] = { 0.50   , 0.45   , 0.55   , 2.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_COVER_70                          ] = { 0.75   , 0.70   , 0.75   , 4.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_COVER_50                          ] = { 0.80   , 0.80   , 0.80   , 3.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CITRUS_COVER_20                          ] = { 0.85   , 0.85   , 0.85   , 2.00   , 0.164  , 0.247  , 0.329  , 0.260  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CONIFER_TREES                            ] = { 1.00   , 1.00   , 1.00   , 10.00  , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_KIWI                                     ] = { 0.40   , 1.05   , 1.05   , 3.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_OLIVES                                   ] = { 0.65   , 0.70   , 0.70   , 4.00   , 0.111  , 0.334  , 0.222  , 0.333  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 3-5
        [CROP_PISTACHIOS_NO_COVER                      ] = { 0.40   , 1.10   , 0.45   , 4.00   , 0.133  , 0.400  , 0.200  , 0.267  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 3-5
        [CROP_WALNUT_ORCHARD                           ] = { 0.50   , 1.10   , 0.65   , 4.50   , 0.105  , 0.053  , 0.684  , 0.158  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 4-5

        // o. Wetlands - temperate climate
        [CROP_CATTAILS_BULRUSHES_FROST                 ] = { 0.30   , 1.20   , 0.30   , 2.00   , 0.071  , 0.214  , 0.572  , 0.143  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_CATTAILS_BULRUSHES_NO_FROST              ] = { 0.60   , 1.20   , 0.60   , 2.00   , 0.493  , 0.164  , 0.247  , 0.096  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_WETLAND_SHORT_VEG_NO_FROST               ] = { 1.05   , 1.10   , 1.10   , 0.30   , 0.493  , 0.164  , 0.247  , 0.096  }, /*|    |    |    |    |    |    |                      |*/
        [CROP_REED_SWAMP_STANDING_WATER                ] = { 1.00   , 1.20   , 1.00   , 2.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 1-3
        [CROP_REED_SWAMP_MOIST_SOIL                    ] = { 0.90   , 1.20   , 0.70   , 2.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // Hmax: 1-3

        // p. Special
        [CROP_OPEN_WATER_SHALLOW                       ] = { 1.05   , 1.05   , 1.05   , 0.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // <2 m depth; Kc_ini & Hmax blank in FAO-56
        [CROP_OPEN_WATER_DEEP                          ] = { 0.65   , 0.65   , 1.25   , 0.00   , 0.000  , 0.000  , 0.000  , 0.000  }, /*|    |    |    |    |    |    |                      |*/ // >5 m clear; Kc_ini blank (0.65 spring/summer, 1.25 fall/winter)
    };

    // Get crop entry
    const KC_ROW * lookup = NULL;
    if((crop >= 0) && (crop < CROP_COUNT))
    {
        lookup = &KC_CROP_LOOKUP[crop];
    }

    return lookup;
}

const STATE_CROP_ROW * state_crop_row_lookup(PPR_STATES state, CROP_OPTIONS crop)
{
    int table_size = 0;
    const STATE_CROP_ROW * state_table = state_crop_table_lookup(state, &table_size);
    if(state_table != NULL)
    {
        for(int i = 0; i < table_size; i++)
        {
            if(state_table[i].crop == crop)
            {
                return &state_table[i];
            }
        }
    }
    return NULL;
}

const STATE_CROP_ROW * state_crop_table_lookup(PPR_STATES state, int * table_size)
{
    // USDA NASS Agricultural Handbook No. 628 (October 2010)*
    // DOY_NA indicates (NA) in NASS table.
    // * Alfalfa rows marked with asterisk populate P_15 = P_85 = H_5 - 40

    // Iowa (p. 39)
    static const STATE_CROP_ROW IA_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_MAIZE_FIELD          , 13400000U  , 109 , 115  , 138  , 146 , 264 , 278  , 313  , 325 }, // Corn for grain
        // { CROP_MAIZE_SILAGE      ,   220000U  , 109 , 115  , 138  , 174 , 227 , 237  , 263  , 268 }, // Corn for silage (no separate FAO-56 Table 12 enum)
        { CROP_ALFALFA_HAY_AVG      ,   920000U  ,   0 , 104  , 104  ,   0 , 144 , 272  , 272  , 272 }, // Hay, alfalfa* (NASS P=NA, H_15/85=150/258)
        // { CROP_HAY_OTHER         ,   300000U  ,   0 ,   0  ,   0  ,   0 , 156 , 165  , 229  , 246 }, // Hay, other (no separate FAO-56 Table 12 enum)
        { CROP_OATS                 ,    95000U  ,  84 ,  92  , 122  , 133 , 190 , 198  , 217  , 223 }, // Oats, spring
        { CROP_SOYBEANS             ,  9530000U  , 122 , 128  , 153  , 167 , 264 , 271  , 293  , 304 }, // Soybeans
        { CROP_WINTER_WHEAT_FROZEN  ,    22000U  , 249 , 269  , 288  , 303 , 175 , 187  , 203  , 219 }, // Wheat, winter
    };

    // Minnesota (p. 41)
    static const STATE_CROP_ROW MN_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_BARLEY               ,    80000U  , 105 , 113  , 145  , 154 , 207 , 213  , 246  , 261 }, // Barley, spring
        { CROP_BEANS_DRY_PULSES     ,   140000U  , 127 , 134  , 158  , 169 , 241 , 248  , 282  , 290 }, // Beans, dry edible
        { CROP_MAIZE_FIELD          ,  7150000U  , 112 , 116  , 139  , 149 , 270 , 281  , 312  , 327 }, // Corn for grain
        // { CROP_MAIZE_SILAGE      ,   380000U  , 112 , 116  , 139  , 149 , 239 , 247  , 278  , 287 }, // Corn for silage
        { CROP_ALFALFA_HAY_AVG      ,  1300000U  ,   0 , 105  , 105  ,   0 , 145 , 267  , 267  , 267 }, // Hay, alfalfa* (NASS P=NA, H_15/85=NA)
        // { CROP_HAY_OTHER         ,   750000U  ,   0 ,   0  ,   0  ,   0 , 156 ,   0  ,   0  , 242 }, // Hay, other
        { CROP_OATS                 ,   170000U  , 101 , 109  , 135  , 146 , 202 , 207  , 236  , 247 }, // Oats, spring
        { CROP_POTATO               ,    45000U  , 110 , 115  , 150  , 161 , 227 , 241  , 285  , 293 }, // Potatoes, fall
        { CROP_SOYBEANS             ,  7120000U  , 122 , 128  , 153  , 164 , 263 , 270  , 293  , 304 }, // Soybeans
        { CROP_SUGAR_BEET           ,   449000U  , 108 , 114  , 138  , 146 , 259 , 273  , 292  , 300 }, // Sugarbeets
        { CROP_SUNFLOWER            ,    64000U  , 127 , 136  , 158  , 166 , 269 , 277  , 312  , 329 }, // Sunflower, all
        { CROP_SPRING_WHEAT         ,  1550000U  , 104 , 113  , 143  , 152 , 211 , 217  , 252  , 265 }, // Wheat, spring
        { CROP_WINTER_WHEAT_FROZEN  ,    45000U  , 237 , 244  , 263  , 268 , 201 , 213  , 237  , 253 }, // Wheat, winter
    };

    // Montana (p. 42)
    static const STATE_CROP_ROW MT_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_BARLEY               ,   720000U  ,  93 , 103  , 131  , 140 , 208 , 215  , 245  , 253 }, // Barley, spring
        { CROP_BEANS_DRY_PULSES     ,    11500U  , 125 , 130  , 154  , 160 , 239 , 246  , 275  , 284 }, // Beans, dry edible
        { CROP_MAIZE_FIELD          ,    26000U  , 116 , 124  , 148  , 155 , 277 , 298  , 337  , 342 }, // Corn for grain
        // { CROP_MAIZE_SILAGE      ,    45000U  , 116 , 124  , 148  , 155 , 238 , 249  , 274  , 283 }, // Corn for silage
        { CROP_ALFALFA_HAY_AVG      ,  1700000U  ,   0 , 129  , 129  ,   0 , 169 , 266  , 266  , 266 }, // Hay, alfalfa* (NASS P=NA, H_15/85=NA)
        // { CROP_HAY_OTHER         ,   800000U  ,   0 ,   0  ,   0  ,   0 , 171 ,   0  ,   0  , 280 }, // Hay, other
        { CROP_OATS                 ,    32000U  , 108 , 116  , 148  , 156 , 220 , 227  , 252  , 265 }, // Oats, spring
        { CROP_POTATO               ,     9700U  , 127 , 137  , 158  , 164 , 262 , 265  , 296  , 304 }, // Potatoes, fall
        { CROP_SUGAR_BEET           ,    33600U  , 104 , 110  , 132  , 138 , 271 , 282  , 300  , 308 }, // Sugarbeets
        // { CROP_DURUM_WHEAT       ,   535000U  , 115 , 121  , 152  , 166 , 223 , 231  , 265  , 277 }, // Wheat, Durum (no separate FAO-56 Table 12 enum)
        { CROP_SPRING_WHEAT         ,  2350000U  ,  96 , 104  , 132  , 138 , 211 , 219  , 249  , 256 }, // Wheat, spring
        { CROP_WINTER_WHEAT_FROZEN  ,  2420000U  , 249 , 255  , 280  , 289 , 203 , 207  , 224  , 229 }, // Wheat, winter
    };

    // Nebraska (p. 42)
    static const STATE_CROP_ROW NE_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_BEANS_DRY_PULSES     ,   115000U  , 141 , 147  , 167  , 172 , 246 , 256  , 282  , 292 }, // Beans, dry edible
        { CROP_MAIZE_FIELD          ,  8850000U  , 109 , 117  , 135  , 141 , 261 , 277  , 314  , 324 }, // Corn for grain
        { CROP_ALFALFA_HAY_AVG      ,   950000U  ,   0 ,  99  ,  99  ,   0 , 139 , 288  , 288  , 288 }, // Hay, alfalfa* (NASS P=NA, H_15/85=NA)
        // { CROP_HAY_OTHER         ,  1750000U  ,   0 ,   0  ,   0  ,   0 , 156 ,   0  ,   0  , 263 }, // Hay, other
        { CROP_OATS                 ,    30000U  ,  85 ,  91  , 114  , 123 , 185 , 191  , 211  , 219 }, // Oats, spring
        { CROP_SORGHUM_GRAIN        ,   140000U  , 129 , 136  , 160  , 167 , 269 , 281  , 312  , 321 }, // Sorghum for grain
        { CROP_SOYBEANS             ,  4760000U  , 125 , 131  , 151  , 159 , 266 , 272  , 297  , 306 }, // Soybeans
        { CROP_SUGAR_BEET           ,    52600U  ,  91 , 100  , 120  , 125 , 278 , 283  , 303  , 309 }, // Sugarbeets
        { CROP_SUNFLOWER            ,    47000U  , 152 , 156  , 181  , 186 , 274 , 278  , 298  , 309 }, // Sunflower, all
        { CROP_WINTER_WHEAT_FROZEN  ,  1600000U  , 246 , 252  , 275  , 285 , 179 , 184  , 202  , 208 }, // Wheat, winter
    };

    // North Dakota (p. 44)
    static const STATE_CROP_ROW ND_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_BARLEY               ,  1130000U  , 109 , 116  , 145  , 154 , 209 , 216  , 246  , 259 }, // Barley, spring
        { CROP_BEANS_DRY_PULSES     ,   580000U  , 134 , 139  , 157  , 164 , 242 , 250  , 284  , 299 }, // Beans, dry edible
        { CROP_MAIZE_FIELD          ,  1740000U  , 116 , 122  , 148  , 155 , 271 , 281  , 323  , 340 }, // Corn for grain
        // { CROP_MAIZE_SILAGE      ,   170000U  , 116 , 122  , 148  , 155 , 239 , 249  , 278  , 287 }, // Corn for silage
        { CROP_FLAX                 ,   293000U  , 120 , 127  , 154  , 163 , 229 , 238  , 276  , 288 }, // Flaxseed
        { CROP_ALFALFA_HAY_AVG      ,  1780000U  ,   0 , 121  , 121  ,   0 , 161 , 249  , 249  , 249 }, // Hay, alfalfa* (NASS P=NA, H_15/85=NA)
        // { CROP_HAY_OTHER         ,  1180000U  ,   0 ,   0  ,   0  ,   0 , 170 ,   0  ,   0  , 245 }, // Hay, other
        { CROP_OATS                 ,   165000U  , 109 , 116  , 145  , 154 , 209 , 217  , 248  , 261 }, // Oats, spring
        { CROP_POTATO               ,    75000U  , 118 , 125  , 150  , 157 , 245 , 253  , 280  , 289 }, // Potatoes, fall
        { CROP_SOYBEANS             ,  3870000U  , 127 , 134  , 154  , 162 , 260 , 267  , 294  , 309 }, // Soybeans
        { CROP_SUGAR_BEET           ,   218000U  , 109 , 114  , 138  , 146 , 260 , 273  , 290  , 298 }, // Sugarbeets
        { CROP_SUNFLOWER            ,   868000U  , 134 , 139  , 159  , 166 , 274 , 282  , 314  , 327 }, // Sunflower, all
        // { CROP_DURUM_WHEAT       ,  1570000U  , 113 , 122  , 151  , 159 , 219 , 227  , 266  , 278 }, // Wheat, Durum
        { CROP_SPRING_WHEAT         ,  6300000U  , 106 , 114  , 145  , 154 , 213 , 220  , 256  , 268 }, // Wheat, spring
        { CROP_WINTER_WHEAT_FROZEN  ,   545000U  , 249 , 253  , 268  , 275 , 196 , 201  , 210  , 222 }, // Wheat, winter
    };

    // South Dakota (p. 46)
    static const STATE_CROP_ROW SD_SC[] = {
    /*  | CROP                      | ACRES 2009 | P_5 | P_15 | P_85 | P_95| H_5 | H_15 | H_85 | H_95| */
        { CROP_BARLEY               ,    22000U  ,  96 , 104  , 137  , 144 , 201 , 208  , 231  , 239 }, // Barley, spring
        { CROP_MAIZE_FIELD          ,  4680000U  , 116 , 122  , 147  , 161 , 267 , 279  , 320  , 337 }, // Corn for grain
        // { CROP_MAIZE_SILAGE      ,   250000U  , 116 , 122  , 147  , 161 , 236 , 246  , 278  , 287 }, // Corn for silage
        { CROP_ALFALFA_HAY_AVG      ,  2500000U  ,   0 , 109  , 109  ,   0 , 149 , 263  , 263  , 263 }, // Hay, alfalfa* (NASS P=NA, H_15/85=156/255)
        // { CROP_HAY_OTHER         ,  1300000U  ,   0 ,   0  ,   0  ,   0 , 162 , 171  , 226  , 236 }, // Hay, other
        { CROP_OATS                 ,    90000U  ,  93 , 100  , 135  , 143 , 195 , 202  , 227  , 235 }, // Oats, spring
        { CROP_SORGHUM_GRAIN        ,   120000U  , 131 , 140  , 171  , 181 , 264 , 274  , 310  , 321 }, // Sorghum for grain
        // { CROP_SORGHUM_SILAGE    ,    15000U  , 131 , 140  , 171  , 181 , 232 , 245  , 284  , 294 }, // Sorghum for silage
        { CROP_SOYBEANS             ,  4190000U  , 128 , 135  , 162  , 172 , 265 , 271  , 297  , 307 }, // Soybeans
        { CROP_SUNFLOWER            ,   558000U  , 136 , 144  , 172  , 180 , 268 , 276  , 314  , 325 }, // Sunflower, all
        // { CROP_DURUM_WHEAT       ,     9000U  ,  90 ,  98  , 132  , 141 , 201 , 208  , 232  , 241 }, // Wheat, Durum
        { CROP_SPRING_WHEAT         ,  1470000U  ,  90 ,  98  , 132  , 141 , 201 , 208  , 232  , 241 }, // Wheat, spring
        { CROP_WINTER_WHEAT_FROZEN  ,  1530000U  , 244 , 252  , 278  , 289 , 189 , 195  , 217  , 225 }, // Wheat, winter
    };

    static const int CROP_COUNT_LOOKUP[PPR_STATE_COUNT] = {
        [IOWA]         = (int)(sizeof(IA_SC) / sizeof(IA_SC[0])),
        [MINNESOTA]    = (int)(sizeof(MN_SC) / sizeof(MN_SC[0])),
        [MONTANA]      = (int)(sizeof(MT_SC) / sizeof(MT_SC[0])),
        [NEBRASKA]     = (int)(sizeof(NE_SC) / sizeof(NE_SC[0])),
        [NORTH_DAKOTA] = (int)(sizeof(ND_SC) / sizeof(ND_SC[0])),
        [SOUTH_DAKOTA] = (int)(sizeof(SD_SC) / sizeof(SD_SC[0])),
    };

    static const STATE_CROP_ROW * const STATE_LOOKUP[PPR_STATE_COUNT] = {
        [IOWA]         = IA_SC,
        [MINNESOTA]    = MN_SC,
        [MONTANA]      = MT_SC,
        [NEBRASKA]     = NE_SC,
        [NORTH_DAKOTA] = ND_SC,
        [SOUTH_DAKOTA] = SD_SC,
    };

    // Get state entry
    const STATE_CROP_ROW * lookup = NULL;
    if((state >= 0) && (state < PPR_STATE_COUNT))
    {
        lookup = STATE_LOOKUP[state];
        if(table_size != NULL)
        {
            *table_size = CROP_COUNT_LOOKUP[state];
        }
    }
    else if(table_size != NULL)
    {
        *table_size = 0;
    }

    return lookup;
}

double kc_interp(PPR_STATES state, CROP_OPTIONS crop, int doy)
{
    double kc_est = 0.0;
    if(doy > 365) doy = 365;
    if(doy < 1) doy = 1;
    // Look up crop planting/harvesting times for a state and crop
    const STATE_CROP_ROW * sc_row = state_crop_row_lookup(state, crop);
    if(!sc_row)
    {
        // Try every other state for decent estimate of same crop
        const STATE_CROP_ROW * fallback = NULL;
        for(int state_try = 0; state_try < PPR_STATE_COUNT; state_try++)
        {
            if(state == (PPR_STATES)state_try) continue;
            const STATE_CROP_ROW * row_try = state_crop_row_lookup((PPR_STATES)state_try, crop);
            if (row_try && (!fallback || row_try->acres_2009 > fallback->acres_2009)) fallback = row_try;
        }
        sc_row = fallback;
        if(!sc_row) sc_row = state_crop_row_lookup(state, CROP_SPRING_WHEAT);
        if(!sc_row) sc_row = state_crop_row_lookup(state, CROP_MAIZE_FIELD);
        if(!sc_row) return KC_DEFAULT;
    }
    // Interpolate start/end date
    int start_doy  = (sc_row->planted_15_pct + sc_row->planted_85_pct) / 2.0; // Probably most accurate without tail distributions
    int end_doy    = (sc_row->harvested_15_pct + sc_row->harvested_85_pct) / 2.0; 
    int span_days = 1;
    int doy_span = -1;
    if(end_doy >= start_doy) // No wrap
    {
        span_days = end_doy - start_doy;
        doy_span  = ((doy >= start_doy) && (doy <= end_doy)) ? (doy - start_doy) : -1;
    }
    else // Wrap
    {
        span_days = 365 - start_doy + end_doy;
        doy_span  = ((doy >= start_doy) || (doy <= end_doy)) ? ((doy + (365 - start_doy)) % 365) : -1;
    }
    double doy_frac = (span_days > 0) ? ((double) doy_span / span_days) : 0.0;
    
    /* Short circuit to default for bare soil if outside of span */
    if(doy_span < 0)
    {
        return KC_DEFAULT;
    }
    
    // Look up Kc development throughout the season
    const KC_ROW * kc_row = kc_row_lookup(crop);
    if(!kc_row)
    {
        return KC_DEFAULT;
    }

    // Fallback to generic annual fractions if Table 11 had no entry (e.g., canola, pasture)
    double fL_ini  = kc_row->fL_ini;
    double fL_dev  = kc_row->fL_dev;
    double fL_mid  = kc_row->fL_mid;
    double fL_late = kc_row->fL_late;
    if((fL_late <= FLOAT_EPS) ||
        (fL_ini + fL_dev + fL_mid + fL_late <= FLOAT_EPS))
    { // Average of values from Maize, Soybeans, Spring Wheat / Barley / Oats, Sunflower, Dry Beans, Potato
        fL_ini  = 0.18;
        fL_dev  = 0.25;
        fL_mid  = 0.37;
        fL_late = 0.20;
    }

    // Find Kc interp range
    if(doy_frac < fL_ini)
    {
        kc_est = kc_row->kc_ini;
    }
    else if(doy_frac < fL_ini + fL_dev)
    {
        kc_est = (fL_dev > FLOAT_EPS)
            ? fmin(kc_row->kc_ini + (doy_frac - fL_ini) * (kc_row->kc_mid - kc_row->kc_ini) / fL_dev, kc_row->kc_mid)
            : kc_row->kc_mid;
    }
    else if(doy_frac < fL_ini + fL_dev + fL_mid)
    {
        kc_est = kc_row->kc_mid;
    }
    else
    {
        kc_est = fmax(kc_row->kc_mid + (doy_frac - (fL_ini + fL_dev + fL_mid)) * (kc_row->kc_end - kc_row->kc_mid) / fL_late, kc_row->kc_end);
    }
    
    
    
    return kc_est;
}

