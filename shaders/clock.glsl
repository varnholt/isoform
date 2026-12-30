float time_of_day = 36500.0;  // seconds since midnight; mainImage sets it

// the turn in degrees of a part that goes round once in the period, clockwise; the same rule as clockTurn in geartrain.cpp
float clockTurn(float period, float ticks_per_second)
{
   float shown = (ticks_per_second > 0.0) ? (floor(time_of_day * ticks_per_second) / ticks_per_second) : time_of_day;
   return -360.0 * shown / period;
}

