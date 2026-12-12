#pragma once
#include "windows.h"
constexpr UINT TIMERR_NOERROR = 0;
UINT timeBeginPeriod(UINT);
UINT timeEndPeriod(UINT);
