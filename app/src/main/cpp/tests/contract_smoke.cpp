#include "common/neon_math.h"
#include "common/plut_format.h"
#include "common/thread_pool.h"

int main() {
    float result = 0;
    {
        presetcam::ThreadPool pool(1);
        pool.submit([&result] {
            constexpr float values[]{1, 2, 3, 4};
            result = presetcam::sumFour(values);
        });
    }
    return result == 10 ? 0 : 1;
}
