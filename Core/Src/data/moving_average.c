#include "data/moving_average.h"

void MovingAverage_Init(MovingAverage_Data_t* ma, uint8_t window_size)
{

    if (ma == NULL || window_size == 0) {
        return;
    }

    ma->weight = 2.0f / ((float)window_size + 1.0f);
    ma->filtered_val = 0.0f;
    ma->initialized = false;

}

int32_t MovingAverage_Update(MovingAverage_Data_t* ma, int32_t new_val)
{
    if (ma == NULL) {
        return new_val;
    }

    if (!ma->initialized) {
        ma->filtered_val = (float)new_val;
        ma->initialized = true;
    } else {
        ma->filtered_val =
            ((1.0f - ma->weight) * ma->filtered_val) +
            (ma->weight * (float)new_val);
    }

    return (int32_t)ma->filtered_val;

}
