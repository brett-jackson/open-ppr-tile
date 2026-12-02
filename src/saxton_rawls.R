# Use Saxton-Rawls equations to estimate conductivity and water volumes

# c(v_wp, v_fc, v_sat, k_sat) <- function(pct_sand, pct_clay, pct_om)

# pct_v_1500       = pct_v_1500_first + (0:14 * pct_v_1500_first - 0.02)
# pct_v_1500_first = - 0.024 * pct_sand + 0.487 * pct_clay + 0.006 * pct_om
#                    + 0.005 * pct_sand * pct_om - 0.013 * pct_clay * pct_om
#                    + 0.068 * pct_sand * pct_clay + 0.031
