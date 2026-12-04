#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <eccodes.h>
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
                task_precip_batch(argv[2], argc - 3, &argv[3]);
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
    FILE *fd = fopen(interp_table, "r");
    if (!fd) {
        fprintf(stderr, "Failed to open interpolation table %s\n", interp_table);
        fclose(fd);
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

    // malloc array of INTERP_POINT structs of length point_count from header
    INTERP_POINT *interp_points = malloc(interp_hdr.point_count * sizeof(INTERP_POINT));
    if (!interp_points) {
        fprintf(stderr, "Error %d: Couldn't allocate memory for interpolation point array\n", errno);
        fclose(fd);
        return -1;
    }

    // Populate interpolation point array from file
    fseek(fd, sizeof(INTERP_TBL_HDR), SEEK_SET);
    if (fread(interp_points, sizeof(INTERP_POINT), interp_hdr.point_count, fd) != interp_hdr.point_count) {
        fprintf(stderr, "Failed to read interpolation table into memory%s\n", interp_table);
        fclose(fd);
        free(interp_points);
        return -1;
    };

    // Close interpolation table file
    fclose(fd);

    /*
    ** Loop through each filepath and:
    ** 1) Open GRIB file
    ** 2) Read GRIB data into memory
    ** 3) Close GRIB file
    ** 4) Ensure that the GRIB data dimensions match those indicated by the interpolation table header
    */


    // Free malloc memory
    free(interp_points);

    //

}