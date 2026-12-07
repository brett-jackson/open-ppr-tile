#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <string.h>
#include <math.h>
#include <eccodes.h>
#include <unistd.h>
#include "grib_extract.h"
#include "saxton_rawls.h"
#include "water_balance.h"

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
                if (argc < 5) {
                    fprintf(stderr, "Usage: %s %s <interp table> <output dir> <file 1> <file 2> ... <file n>\n", argv[0], argv[1]);
                    return -1;
                }
                return task_precip_batch(argv[2], argc - 4, &argv[4], argv[3]);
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

/*
** NOTE: All hourly data for the same day/source MUST be passed contiguously in filepaths
*/
int task_precip_batch(char * interp_table, int file_count, char **filepaths, char* out_dir)
{
    // Static outfile for ease of use
    char outfile[OUT_PATH_MAX] = {0};
    size_t outdir_len = strnlen(out_dir, OUT_PATH_MAX/2);
    if(outdir_len >= OUT_PATH_MAX/2 || outdir_len == 0)
    {
        fprintf(stderr, "Bad output directory string\n");
        return -1;
    }
    strcpy(&outfile[0],out_dir); // Already checked length for safety
    if(outfile[outdir_len-1] != '/')
    {
        outfile[outdir_len] = '/';
        outdir_len++;
    }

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

    // Allocate summing array and working array
    size_t grib_expected_size = (size_t)interp_hdr.grib_dim_x * (size_t)interp_hdr.grib_dim_y;
    double *grib_daily = malloc(grib_expected_size * sizeof(double)); // Used for summing sub-day data prior to saving
    double *grib_vals  = malloc(grib_expected_size * sizeof(double)); // Used to hold data from the current GRIB in question
    if (!grib_daily || !grib_vals) {
        fprintf(stderr, "Failed to allocate memory for grib processing\n");
        if(grib_daily) free(grib_daily);
        if(grib_vals) free(grib_vals);
        fclose(fd);
        return -1;
    }
    memset(grib_daily,0,grib_expected_size * sizeof(double));
    memset(grib_vals,0,grib_expected_size * sizeof(double));

    // Compare file length to header and point count
    fseek(fd, 0, SEEK_END);
    uint32_t file_len = ftell(fd);
    if (file_len != sizeof(INTERP_TBL_HDR) + interp_hdr.point_count * sizeof(INTERP_POINT)) {
        fprintf(stderr, "File length/point count mismatch in interpolation table %s\n", interp_table);
        free(grib_daily); free(grib_vals);
        fclose(fd);
        return -1;
    }
    // Return pointer to just after header
    fseek(fd, sizeof(INTERP_TBL_HDR), SEEK_SET);

    // malloc arrays for interpolation flat indices
    uint32_t * flat_idx = malloc(interp_hdr.point_count * sizeof(uint32_t));
    if (!flat_idx) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for interpolation flat index arrays\n", errno);
        fclose(fd); free(flat_idx); free(grib_daily); free(grib_vals);
        return -1;
    }

    // malloc arrays for interpolation fractions for x
    float * x_frac = malloc(interp_hdr.point_count * sizeof(float));
    if (!x_frac) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for x fraction interpolation arrays\n", errno);
        fclose(fd); free(flat_idx); free(x_frac); free(grib_daily); free(grib_vals);
        return -1;
    }

    // malloc arrays for interpolation fractions for y
    float * y_frac = malloc(interp_hdr.point_count * sizeof(float));
    if (!y_frac) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for y fraction interpolation arrays\n", errno);
        fclose(fd); free(flat_idx); free(x_frac); free(y_frac); free(grib_daily); free(grib_vals);
        return -1;
    }

    // Read interpolation table values into memory
    if (fread(flat_idx, sizeof(uint32_t), interp_hdr.point_count, fd) != interp_hdr.point_count ||
        fread(x_frac,   sizeof(float),    interp_hdr.point_count, fd) != interp_hdr.point_count ||
        fread(y_frac,   sizeof(float),    interp_hdr.point_count, fd) != interp_hdr.point_count) 
    {
        fprintf(stderr, "Failed to read interpolation table values into memory from %s\n", interp_table);
        fclose(fd); free(flat_idx); free(x_frac); free(y_frac); free(grib_daily); free(grib_vals);
        return -1;
    }
    // Close interpolation table file
    fclose(fd);

    /*
    ** Loop through each filepath and:
    ** 1) Create ecCodes handle from GRIB file
    ** 2) Ensure that the GRIB data dimensions match those indicated by the interpolation table header
    ** 3) Store GRIB values to array
    ** 4) Check date coverage of GRIB data
    ** 5) Delete ecCodes handle
    ** 6) Sum sub-day data with previous loop's same-day data.
    ** 7) Calculate interpolations on prior different-day data.
    ** 8) Save interpolated values to a binary file with same name as GRIB file but with .bin extension
    */
    long last_date_utc     = 0; // Track previously read date
    long coverage_hrs      = 0; // Hours of coverage for a given GRIB
    long last_coverage_hrs = 0; // Track coverage hours of previous file
    int  intra_day_count   = 1; // Track number of readings from the current date
    int  file_idx          = 0; // Current file index
    for(file_idx = 0; file_idx < file_count; file_idx++) {
        // Status updates
        if(file_idx % (file_count / 4) == 0)
        {
            printf("%d: %d percent finished with batch.\n",getpid(), (100 * file_idx) / file_count);
        }
        // 1) Create ecCodes handle from GRIB file
        char * filepath = filepaths[file_idx];
        int grib_error = CODES_SUCCESS;
        size_t grib_point_count = 0;
        FILE *grib_fd = fopen(filepath, "rb");
        if(!grib_fd)
        {
            fprintf(stderr, "Failed to open grib file %s\n", filepath);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }
        codes_handle *codes_hdl = codes_handle_new_from_file(NULL, grib_fd, PRODUCT_GRIB, &grib_error);
        fclose(grib_fd); // File can be closed once handle is created
        if(!codes_hdl || grib_error != CODES_SUCCESS) {
            fprintf(stderr, "Error %d: ecCodes returned an error when creating codes handle %s\n", grib_error, filepath);
            codes_handle_delete(codes_hdl);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 2) Ensure that the GRIB data dimensions match those indicated by the interpolation table header
        if(codes_get_size(codes_hdl, "values", &grib_point_count) != CODES_SUCCESS)
        {
            fprintf(stderr, "Failed to get point count from GRIB\n");
            codes_handle_delete(codes_hdl);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }
        if (grib_point_count != grib_expected_size) {
            fprintf(stderr, "Point count mismatch: GRIB file %s has %zu points, interpolation table has %zu points\n", filepath, grib_point_count, grib_expected_size);
            codes_handle_delete(codes_hdl);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 3) Store GRIB values to array
        if(codes_get_double_array(codes_hdl, "values", grib_vals, &grib_point_count) != CODES_SUCCESS)
        {
            fprintf(stderr, "Failed to store GRIB values to array (%s)\n",filepath);
            codes_handle_delete(codes_hdl);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 4) Check date coverage of GRIB data
        last_coverage_hrs = coverage_hrs; // Hold onto this value to ensure continuity between sources
        if(codes_get_long(codes_hdl, "lengthOfTimeRange", &coverage_hrs) != CODES_SUCCESS)
        {
            // References: 
            // https://www.nco.ncep.noaa.gov/pmb/docs/grib2/grib2_doc/grib2_temp4-8.shtml
            // https://www.nssl.noaa.gov/projects/mrms/operational/tables.php
            // libeccodes
            long ed = 0;
            long tri = 0;
            long centre = 0;
            long disc = 0;
            long pc = 0;
            long pn = 0;
            long p1 = 0;
            long p2 = 0;
            codes_get_long(codes_hdl, "editionNumber", &ed); // First edition
            codes_get_long(codes_hdl, "timeRangeIndicator", &tri); // 4 = Accumulation (reference time + P1 to reference time + P2) product considered valid at reference time + P2
            codes_get_long(codes_hdl, "centre", &centre);   // 161 for US NOAA Office of Oceanic and Atmospheric Research, 7 for NCEP
            codes_get_long(codes_hdl, "discipline", &disc); // 209 for MRMS
            codes_get_long(codes_hdl, "parameterCategory", &pc); // 6 for multisensor or radar meas.
            codes_get_long(codes_hdl, "parameterNumber", &pn); // MultiSensor_QPE_01H_Pass2 = 37, GaugeCorr_QPE_01H = 9 (legacy)
            codes_get_long(codes_hdl, "P1", &p1); // Accumulation reference time 1
            codes_get_long(codes_hdl, "P2", &p2); // Accumulation reference time 2
            if(ed == 1 && tri == 4 && (p2 - p1) > 0 && (p2-p1) <= 24) // Accumulation flags and time period
            {
                coverage_hrs = p2-p1;

            }
            else if(centre == 161 && disc == 209 && pc == 6 && (pn == 9 || pn == 37)) // Horrible but functional way to ensure GaugeCorr_QPE_01H or MultiSensor_QPE_01H_Pass2
            {
                coverage_hrs = 1;
            }
            else
            {
                fprintf(stderr, "Couldn't decipher GRIB file time resolution for %s\n", filepath);
                codes_handle_delete(codes_hdl);
                free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
                return -1;
            }
        }
        long curr_date_utc = 0;
        long curr_hour_utc = 0;
        if(
            codes_get_long(codes_hdl, "validityDate", &curr_date_utc) != CODES_SUCCESS ||
            codes_get_long(codes_hdl, "validityTime", &curr_hour_utc) != CODES_SUCCESS
        ){
            fprintf(stderr, "Couldn't get date or time from GRIB file %s\n", filepath);
            codes_handle_delete(codes_hdl);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }

        // 5) Delete ecCodes handle
        codes_handle_delete(codes_hdl);

        // Standardize date for hourly data
        if(curr_hour_utc > 1200 && coverage_hrs == 1)
        {
            struct tm curr_date = {0};
            curr_date.tm_year = (int)(curr_date_utc / 10000) - 1900;    // YYYYMMDD -> YYYY-1900
            curr_date.tm_mon  = (int)((curr_date_utc / 100) % 100) - 1; // YYYYMMDD -> YYYYMM -> MM - 1
            curr_date.tm_mday = (int)(curr_date_utc % 100) + 1;         // YYYYMMDD -> DD with consistent timezone (minutia between MRMS/StageIV)
            // Cute rollover trick
            time_t unix_sec = timegm(&curr_date);
            gmtime_r(&unix_sec, &curr_date);
            curr_date_utc = (curr_date.tm_year + 1900) * 10000 + (curr_date.tm_mon + 1) * 100 + curr_date.tm_mday;
        }

        if(curr_date_utc == last_date_utc) // Case where data is hourly and still in same day as the previous data
        {
            if(coverage_hrs == 24) // Previous date should never be the same if current coverage is 24 hours
            {
                fprintf(stderr, "Overlapping data period found in %s\n", filepath);
                free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
                return -1;
            }
            // 6) Sum sub-day data with previous loop's same-date data.
            for(uint32_t i = 0; i < grib_point_count; i++)
            {
                if(grib_vals[i] >= 0.0 && grib_vals[i] < 1000.0) // Simple bounds check
                {
                    grib_daily[i] += grib_vals[i];
                }
                else
                {
                    grib_daily[i] = NAN; // Ensure that bilinear interpolation ignores this invalid reading
                }
            }
            // Indicate that the number of readings from this day increased
            intra_day_count++;
        }
        else // Case where daily data resets
        {
            // 0 for last date signals that daily does not need to be saved
            // Also, the intra_day_count is used here to exclude dates with missing hours
            if(last_date_utc != 0 && file_idx > 0 && !(last_coverage_hrs == 1 && intra_day_count < 24))
            {
                // Interpolate daily data and save to filepath binary with previous filename
                snprintf(&outfile[outdir_len], sizeof(outfile) - outdir_len, "%ld.bin", last_date_utc);
                if(bilinear_interp(grib_daily, &outfile[0], flat_idx, x_frac, y_frac, &interp_hdr) < 0)
                {
                    fprintf(stderr, "Failed in bilinear interpolation for %s\n", &outfile[0]);
                    free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
                    return -1;
                }
            }
            
            // Format data for new day, and move current day data to accumulating daily grib
            for(uint32_t i = 0; i < grib_point_count; i++)
            {
                grib_daily[i] = (grib_vals[i] >= 0.0 && grib_vals[i] < 1000.0) ? grib_vals[i] : NAN; // Filter invalid data, NAN will propagate nicely
            }
            last_date_utc = curr_date_utc; // Set last date to this loop's date 
            intra_day_count = 1; // Reset number of readings from this day
        }
    }
    // Save last file if data is present and complete
    if((last_date_utc != 0) && !(coverage_hrs == 1 && intra_day_count < 24))
    {
        snprintf(&outfile[outdir_len], sizeof(outfile) - outdir_len, "%ld.bin", last_date_utc);
        if(bilinear_interp(grib_daily, &outfile[0], flat_idx, x_frac, y_frac, &interp_hdr) < 0)
        {
            fprintf(stderr, "Failed in bilinear interpolation for %s\n", &outfile[0]);
            free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);
            return -1;
        }
    }

    free(grib_daily); free(grib_vals); free(flat_idx); free(x_frac); free(y_frac);

    return 0;
}

int bilinear_interp(double * grib, char * outfile, uint32_t * flat_idx, float * x_frac, float * y_frac, INTERP_TBL_HDR * interp_hdr)
{
    // 7) Loop through the interpolation table and calculate interpolated values for each point.
    uint16_t *interpolations = malloc(interp_hdr->point_count * sizeof(uint16_t)); // uint16_t to save file space
    if(!interpolations)
    {
        fprintf(stderr, "Failed to allocate interpolation array\n");
        return -1;
    }
    for(uint32_t tbl_idx = 0; tbl_idx < interp_hdr->point_count; tbl_idx++) {
        // Get values surrounding the interpolation point and calculate the bilinear interpolation
        double x0y0 = grib[flat_idx[tbl_idx]];
        double x1y0 = grib[flat_idx[tbl_idx] + 1];
        double x0y1 = grib[flat_idx[tbl_idx] + interp_hdr->grib_dim_x];
        double x1y1 = grib[flat_idx[tbl_idx] + interp_hdr->grib_dim_x + 1]; 
        double grib_points[4] = {x0y0, x1y0, x0y1, x1y1};
        double intrp_coefs[4] = {
            (1 - x_frac[tbl_idx])*(1 - y_frac[tbl_idx]),
            (x_frac[tbl_idx])*(1 - y_frac[tbl_idx]),
            (1 - x_frac[tbl_idx])*(y_frac[tbl_idx]),
            (x_frac[tbl_idx])*(y_frac[tbl_idx])
        };
        
        // Coefficient sum
        double coeff_sum = 0.0;
        double interp_val = 0.0;
        for(int i = 0; i < 4; i++)
        {
            if(intrp_coefs[i] >= 0.0 && intrp_coefs[i] <= 1.0 &&
                grib_points[i] >= 0.0 && grib_points[i] < 1000.0)
            {
                coeff_sum += intrp_coefs[i];
                interp_val += grib_points[i] * intrp_coefs[i];
            }
        }
        if(coeff_sum < 0.01)
        {
            interpolations[tbl_idx] = 0xFFFF; // max uint16 for NAN
        }
        else
        {
            // Convert to 10ths of mm uint16 from double
            interpolations[tbl_idx] = lround((interp_val / coeff_sum) * 10.0);
        }
    }

    // 8) Save interpolated values to a binary file
    FILE *bin_fd = fopen(outfile, "wb");
    if (!bin_fd) {
        fprintf(stderr, "Failed to create binary file %s\n", outfile);
        free(interpolations);
        return -1;
    }

    if(fwrite(interpolations, sizeof(uint16_t), interp_hdr->point_count, bin_fd) != interp_hdr->point_count)
    {
        fprintf(stderr, "Failed to write to binary file %s\n", outfile);
        fclose(bin_fd); free(interpolations);
        return -1;
    }

    fclose(bin_fd); free(interpolations);

    return 0;
}
