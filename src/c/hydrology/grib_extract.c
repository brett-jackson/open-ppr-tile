#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <string.h>
#include <math.h>
#include <eccodes.h>
#include "grib_extract.h"
#include "saxton_rawls.h"
#include "hooghoudt.h"

int main(int argc, char **argv)
{
    /*
    ** Depending on argv, run the following tasks 
    ** 1) Compute point table for MRMS, Stage IV GRIB1, and Stage IV GRIB2
    ** 2) Construct precip timeline for a batch of GRIB files (using the point table to quickly index and interpolate data)
    ** 3) Run tiles and untiled Hooghoudt with water balance for all quarters in a county
    */
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <task_type> <task_options>\n", argv[0]);
        return -1;
    }
    switch (atoi(argv[1])) {
        case PRECIP_BATCH:
                if (argc < 4) {
                    fprintf(stderr, "Usage: %s %s <interp table> <file 1> <file 2> ... <file n>\n", argv[0], argv[1]);
                    return -1;
                }
                return task_precip_batch(argv[2], argc - 3, &argv[3]);
            break;
        case COUNTY_HYDROLOGY:
            break;
        case NONE:
            break;
        default:
            fprintf(stderr, "Invalid task type.\n");
            return -1;
    }

    return 0;
}

int task_precip_batch(char * interp_table, int file_count, char **filepaths)
{
    // Read interpolation table
    FILE *fd = fopen(interp_table, "rb");
    if (!fd) {
        fprintf(stderr, "Failed to open interpolation table %s\n", interp_table);
        return -1;
    }

    // Read header into header struct
    INTERP_TBL_HDR interp_hdr;
    if (fread(&interp_hdr, sizeof(INTERP_TBL_HDR), 1, fd) != 1) {
        fprintf(stderr, "Failed to read interpolation table header %s\n", interp_table);
        fclose(fd);
        return -1;
    }

    // Compare file length to header and point count
    fseek(fd, 0, SEEK_END);
    uint32_t file_len = ftell(fd);
    if (file_len != sizeof(INTERP_TBL_HDR) + interp_hdr.point_count * sizeof(INTERP_POINT)) {
        fprintf(stderr, "File length/point count mismatch in interpolation table %s\n", interp_table);
        fclose(fd);
        return -1;
    }
    // Return pointer to just after header
    fseek(fd, sizeof(INTERP_TBL_HDR), SEEK_SET);

    // malloc arrays for interpolation flat indices
    uint32_t * flat_idx = malloc(interp_hdr.point_count * sizeof(uint32_t));
    if (!flat_idx) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for interpolation flat index arrays\n", errno);
        fclose(fd); free(flat_idx);
        return -1;
    }

    // malloc arrays for interpolation fractions for x
    float * x_frac = malloc(interp_hdr.point_count * sizeof(float));
    if (!x_frac) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for x fraction interpolation arrays\n", errno);
        fclose(fd); free(flat_idx); free(x_frac);
        return -1;
    }

    // malloc arrays for interpolation fractions for y
    float * y_frac = malloc(interp_hdr.point_count * sizeof(float));
    if (!y_frac) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for y fraction interpolation arrays\n", errno);
        fclose(fd); free(flat_idx); free(x_frac); free(y_frac);
        return -1;
    }

    // Read interpolation table values into memory
    if (fread(flat_idx, sizeof(uint32_t), interp_hdr.point_count, fd) != interp_hdr.point_count ||
        fread(x_frac,   sizeof(float),    interp_hdr.point_count, fd) != interp_hdr.point_count ||
        fread(y_frac,   sizeof(float),    interp_hdr.point_count, fd) != interp_hdr.point_count) 
    {
        fprintf(stderr, "Failed to read interpolation table values into memory from %s\n", interp_table);
        fclose(fd); free(flat_idx); free(x_frac); free(y_frac);
        return -1;
    }
    // Close interpolation table file
    fclose(fd);

    /*
    ** Loop through each filepath and:
    ** 1) Open GRIB file
    ** 2) Read GRIB data into memory
    ** 3) Close GRIB file
    ** 4) Ensure that the GRIB data dimensions match those indicated by the interpolation table header
    ** 5) Loop through the interpolation table and calculate interpolated values for each point.
    ** 6) Save interpolated values to a binary file with same name as GRIB file but with .bin extension
    */
    for(int file_idx = 0; file_idx < file_count; file_idx++) {
        // 1) Open GRIB file
        char * filepath = filepaths[file_idx];
        int grib_error = CODES_SUCCESS;
        size_t grib_point_count = 0;
        FILE *grib_fd = fopen(filepath, "rb");
        if(!grib_fd)
        {
            fprintf(stderr, "Failed to open grib file %s\n", filepath);
            free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }
        codes_handle *codes_hdl = codes_handle_new_from_file(NULL, grib_fd, PRODUCT_GRIB, &grib_error);
        if(!codes_hdl || grib_error != CODES_SUCCESS) {
            fprintf(stderr, "Error %d: ecCodes returned an error when creating codes handle %s\n", grib_error, filepath);
            fclose(grib_fd); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 2) Read GRIB data into memory
        codes_get_size(codes_hdl, "values", &grib_point_count);
        double *grib_vals = malloc(grib_point_count * sizeof(double));
        codes_get_double_array(codes_hdl, "values", grib_vals, &grib_point_count);

        // 3) Close GRIB file
        codes_handle_delete(codes_hdl);
        fclose(grib_fd);

        // 4) Ensure that the GRIB data dimensions match those indicated by the interpolation table header
        size_t expected_grid = (size_t)interp_hdr.grib_dim_x * (size_t)interp_hdr.grib_dim_y;
        if (grib_point_count != expected_grid) {
            fprintf(stderr, "Point count mismatch: GRIB file %s has %zu points, interpolation table has %zu points\n", filepath, grib_point_count, expected_grid);
            free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 5) Loop through the interpolation table and calculate interpolated values for each point.
        double *interpolations = malloc(interp_hdr.point_count * sizeof(double));
        for(uint32_t tbl_idx = 0; tbl_idx < interp_hdr.point_count; tbl_idx++) {
            // Get values surrounding the interpolation point and calculate the bilinear interpolation
            double x0y0 = grib_vals[flat_idx[tbl_idx]];
            double x1y0 = grib_vals[flat_idx[tbl_idx] + 1];
            double x0y1 = grib_vals[flat_idx[tbl_idx] + interp_hdr.grib_dim_x];
            double x1y1 = grib_vals[flat_idx[tbl_idx] + interp_hdr.grib_dim_x + 1]; 
            double grib_points[4] = {x0y0, x1y0, x0y1, x1y1};
            double intrp_coefs[4] = {
                (1 - x_frac[tbl_idx])*(1 - y_frac[tbl_idx]),
                (x_frac[tbl_idx])*(1 - y_frac[tbl_idx]),
                (1 - x_frac[tbl_idx])*(y_frac[tbl_idx]),
                (x_frac[tbl_idx])*(y_frac[tbl_idx])
            };
            
            // Coefficient sum
            double coeff_sum = 0.0;
            interpolations[tbl_idx] = 0;
            for(int i = 0; i < 4; i++)
            {
                if(intrp_coefs[i] >= 0.0 && intrp_coefs[i] <= 1.0 &&
                   grib_points[i] >= 0.0 && grib_points[i] < 1000.0)
                {
                    coeff_sum += intrp_coefs[i];
                    interpolations[tbl_idx] += grib_points[i]*intrp_coefs[i];
                }
            }
            if(coeff_sum < 0.01)
            {
                interpolations[tbl_idx] = NAN;
            }
            else
            {
                interpolations[tbl_idx] /= coeff_sum;
            }
        }

        // 6) Save interpolated values to a binary file with same name as GRIB file but with .bin extension
        char *bin_filepath = malloc(strlen(filepath) + strlen(".bin") + 1);
        sprintf(bin_filepath, "%s.bin", filepath);
        FILE *bin_fd = fopen(bin_filepath, "wb");
        if (!bin_fd) {
            fprintf(stderr, "Failed to create binary file %s\n", bin_filepath);
            free(bin_filepath); free(grib_vals); free(interpolations);
            free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }
        fwrite(interpolations, sizeof(double), interp_hdr.point_count, bin_fd);
        fclose(bin_fd); free(bin_filepath); free(grib_vals); free(interpolations);
    }

    free(flat_idx); free(x_frac); free(y_frac);

    return 0;
}