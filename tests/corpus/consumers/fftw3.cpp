#include <fftw3.h>

int main() {
    fftw_complex *in = fftw_alloc_complex(4);
    fftw_complex *out = fftw_alloc_complex(4);
    fftw_plan p = fftw_plan_dft_1d(4, in, out, FFTW_FORWARD, FFTW_ESTIMATE);
    fftw_execute(p);
    fftw_destroy_plan(p);
    fftw_free(in);
    fftw_free(out);
    return 0;
}
