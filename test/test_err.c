#include <assert.h>
#include <string.h>
#include "err.h"

static void
test_err_to_string(void) {
    assert(strcmp(pxl_err_to_string(PXL_SUCCESS), "Success") == 0);
    assert(strcmp(pxl_err_to_string(PXL_E_INVALID_PARAM), "Invalid parameter") == 0);
    assert(strcmp(pxl_err_to_string(PXL_E_OUT_OF_MEM), "Out of memory") == 0);
    assert(strcmp(pxl_err_to_string(PXL_E_BACKEND_INIT),
                  "Backend initialization failed") == 0);
    assert(strcmp(pxl_err_to_string(PXL_E_BACKEND_FRAME),
                  "Backend frame failed") == 0);
    assert(strcmp(pxl_err_to_string(PXL_E_NO_DISPLAY),
                  "No display available") == 0);
    assert(strcmp(pxl_err_to_string((pxl_err_t)999), "Unknown error") == 0);
}

static void
test_log_fn(void) {
    pxl_set_log_fn(NULL);  /* silent by default, must not crash */
    pxl_log("test message");
    pxl_set_log_fn(NULL);
}

int
main(void) {
    test_err_to_string();
    test_log_fn();

    return 0;
}
