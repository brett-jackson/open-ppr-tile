#include <stdio.h>
#include <eccodes.h>
#include "saxton_rawls.h"
#include "hooghoudt.h"

int main(void)
{
    FILE *f = fopen(DATA_PATH, "rb");
    int err = 0;
    codes_handle *h = codes_handle_new_from_file(NULL, f, PRODUCT_GRIB, &err);
    size_t n = 0;
    codes_get_size(h, "values", &n);
    printf("Size = %zu\n",n);
    double *vals = malloc(n * sizeof(double));
    codes_get_double_array(h, "values", vals, &n);
    // ... look up precomputed flat indices vals[flat_idx[q]] ...
    codes_handle_delete(h);
    fclose(f);
    return 0;
}