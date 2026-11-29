/* buf.c - pixel buffer stream export */

#include <stdio.h>

#include "buf.h"
#include "color.h"

int
pxl_buf_write_ppm(const pxl_buf_t *pb, FILE *out) {
    fprintf(out, "P6\n%d %d\n255\n", pb->width, pb->height);
    for (int y = 0; y < pb->height; y++) {
        const pxl_t *row = pb->data + y * pb->stride;
        for (int x = 0; x < pb->width; x++) {
            fputc(pxl_r(row[x]), out);
            fputc(pxl_g(row[x]), out);
            fputc(pxl_b(row[x]), out);
        }
    }
    if (fflush(out) != 0)  /* buffered writes may fail only at flush time */
        return -1;
    return ferror(out) ? -1 : 0;
}
