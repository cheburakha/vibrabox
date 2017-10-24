// constants
#define PI		3.14159265359

//Math
#define sq(x) ((x)*(x))
#define constrain(amt,low,high) ((amt)<(low)?(low):((amt)>(high)?(high):(amt)))

#ifndef arduinoFFT_h
	#define arduinoFFT_h

	#define FFT_LIB_REV 0x02c
	/* Custom constants */
	#define FFT_FORWARD 0x01
	#define FFT_REVERSE 0x00
	/* Windowing type */
	#define FFT_WIN_TYP_RECTANGLE 0x00 /* rectangle (Box car) */
	#define FFT_WIN_TYP_HAMMING 0x01 /* hamming */
	#define FFT_WIN_TYP_HANN 0x02 /* hann */
	#define FFT_WIN_TYP_TRIANGLE 0x03 /* triangle (Bartlett) */
	#define FFT_WIN_TYP_BLACKMAN 0x04 /* blackmann */
	#define FFT_WIN_TYP_FLT_TOP 0x05 /* flat top */
	#define FFT_WIN_TYP_WELCH 0x06 /* welch */
	/*Mathematial constants*/
	#define twoPi 6.28318531
	#define fourPi 12.56637061

	/* Functions */
	void arduinoFFT_ComplexToMagnitude(double *vReal, double *vImag, uint16_t samples);
	void arduinoFFT_Compute_powered(double *vReal, double *vImag, uint16_t samples, uint8_t power, uint8_t dir);
	void arduinoFFT_Compute(double *vReal, double *vImag, uint16_t samples, uint8_t dir);
	double arduinoFFT_MajorPeak(double *vD, uint16_t samples, double samplingFrequency);
	uint8_t arduinoFFT_Revision(void);
	void arduinoFFT_Windowing(double *vData, uint16_t samples, uint8_t windowType, uint8_t dir);
	uint8_t arduinoFFT_Exponent(uint16_t value);
	void arduinoFFT_Swap(double *x, double *y);
#endif
