#ifndef GRIB_EXTRACT_H
#define GRIB_EXTRACT_H

#include <stdint.h>

#define START_DATE "2002-05-01"
#define END_DATE   "2024-12-31"
#define OUT_PATH_MAX 1024
typedef enum TASK_TYPE
{
    NONE,
    PRECIP_BATCH,
    COUNTY_HYDROLOGY
} TASK_TYPE;

typedef struct __attribute__((packed)) INTERP_TBL_HDR
{
    uint32_t point_count;
    uint32_t grib_dim_x;
    uint32_t grib_dim_y;
} INTERP_TBL_HDR;

typedef struct __attribute__((packed)) INTERP_POINT
{
    uint32_t point_flat_idx;
    float    x_frac;
    float    y_frac;
} INTERP_POINT;

int main(int argc, char **argv);

int task_precip_batch(char * interp_table, int file_count, char **filepaths, char* out_dir);

int bilinear_interp(double * grib, char * outfile, uint32_t * flat_idx, float * x_frac, float * y_frac, INTERP_TBL_HDR * interp_hdr);

#endif