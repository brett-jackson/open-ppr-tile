#include <stdio.h>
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
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <lat> <lon>\n", argv[0]);
        return -1;
    }
    switch (atoi(argv[1])) {
        case POINT_TABLE:
            break;
        case PRECIP_BATCH:
            break;
        case COUNTY_HYDROLOGY:
            break;
        Case NONE:
            break;
        default:
            fprintf(stderr, "Invalid task type.\n");
            return -1;
    }

    return 0;
}
