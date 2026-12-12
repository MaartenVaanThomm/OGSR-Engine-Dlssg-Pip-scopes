#pragma once
struct LARGE_INTEGER { long long QuadPart; };
extern long long test_tick;
inline int QueryPerformanceFrequency(LARGE_INTEGER* x) { x->QuadPart = 1000000; return 1; }
inline int QueryPerformanceCounter(LARGE_INTEGER* x) { x->QuadPart = ++test_tick; return 1; }
