#ifndef EXTENDED_MATH_H_
    #define EXTENDED_MATH_H_

	#include <math.h>

	// MATH - MIN/MAX/ABS etc. macros
	#define MATH_MIN(a,b)			((a<b)?(a):(b))
	#define MATH_MAX(a,b)			((a>b)?(a):(b))
	#define ABS(x)				((x>0)?(x):(-x))
	#define sq(x) ((x)*(x))
	#define constrain(amt,low,high) ((amt)<(low)?(low):((amt)>(high)?(high):(amt)))

	#define COUNT(x) (int) (sizeof(x) / sizeof((x)[0]))
	#define DIAGONAL(x,y,z) (float) (sqrt(x*x + y*y + z*z))	// vector length as dimensional diagonal for three orthogonal axis

	// MATH - constants
    #define M_PI 	3.14159265358979323846
	#define PI		3.14159265359
	#define twoPi 	6.28318531
	#define fourPi 	12.56637061


#endif
