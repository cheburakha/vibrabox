// #include <stdio.h>
// #include <stdint.h>
// #include <stddef.h>
// #include <string.h>
// #include <math.h>
// #include "esp_system.h"
// #include "FFT.h"

// /* These values can be changed in order to evaluate the functions */
// #define samples 64	// This value MUST ALWAYS be a power of 2
// #define signalFrequency 1000
// #define samplingFrequency 5000
// #define amplitude 100

// /* These are the input and output vectors that receive computed results from FFT */
// double vReal[samples], vImag[samples];

// #define SCL_INDEX 0x00
// #define SCL_TIME 0x01
// #define SCL_FREQUENCY 0x02

// void PrintVector(double *vData, uint16_t bufferSize, uint8_t scaleType) {
// 	for (uint16_t i = 0; i < bufferSize; i++) {
// 		double abscissa;
// 		/* Print abscissa value */
// 		switch (scaleType) {
// 			case SCL_INDEX:
// 				abscissa = (i * 1.0);
// 				printf("%g %g\n", abscissa, vData[i]);
// 				break;
// 			case SCL_TIME:
// 				abscissa = ((i * 1.0) / samplingFrequency);
// 				printf("%g %g\n", abscissa, vData[i]);
// 				break;
// 			case SCL_FREQUENCY:
// 				abscissa = ((i * 1.0 * samplingFrequency) / samples);
// 				printf("%g %g\n", abscissa, vData[i]);
// 				break;
// 		}
// 		// printf("%g %g\n", abscissa, vData[i]);
// 	}
// 	printf("\n");
// }


/*
  In this example, the Arduino simulates the sampling of a sinusoidal 1000 Hz
  signal with an amplitude of 100, sampled at 5000 Hz. Samples are stored
  inside the vReal array. The samples are windowed according to Hamming
  function. The FFT is computed using the windowed samples. Then the magnitudes
  of each of the frequencies that compose the signal are calculated. Finally,
  the frequency with the highest peak is obtained, being that the main frequency
  present in the signal.
*/
// void loop() {
// 	/* Build raw data */
// 	// Number of signal cycles that the sampling will read
// 	double cycles = (((samples-1) * signalFrequency) / samplingFrequency);
// 	for (uint16_t i = 0; i < samples; i++) {
// 		vReal[i] = (int8_t) ((amplitude * (sin((i * (twoPi * cycles)) / samples))) / 2.0);
// 		/* Build data with positive and negative values*/
// 		//vReal[i] = uint8_t((amplitude * (sin((i * (twoPi * cycles)) / samples) + 1.0)) / 2.0);/* Build data displaced on the Y axis to include only positive values*/
// 		vImag[i] = 0.0; //Imaginary part must be zeroed in case of looping to avoid wrong calculations and overflows
// 	}
// 	/* Print the results of the simulated sampling according to time */
// 	printf("Data:\n");
// 	PrintVector(vReal, samples, SCL_TIME);
// 	arduinoFFT_Windowing(vReal, samples, FFT_WIN_TYP_HAMMING, FFT_FORWARD);	/* Weigh data */
// 	printf("Weighed data:\n");
// 	PrintVector(vReal, samples, SCL_TIME);
// 	arduinoFFT_Compute(vReal, vImag, samples, FFT_FORWARD); /* Compute FFT */
// 	printf("Computed Real values:\n");
// 	PrintVector(vReal, samples, SCL_INDEX);
// 	printf("Computed Imaginary values:\n");
// 	PrintVector(vImag, samples, SCL_INDEX);
// 	arduinoFFT_ComplexToMagnitude(vReal, vImag, samples); /* Compute magnitudes */
// 	printf("Computed magnitudes:\n");
// 	PrintVector(vReal, (samples >> 1), SCL_FREQUENCY);
// 	double x = arduinoFFT_MajorPeak(vReal, samples, samplingFrequency);
// 	printf("%g\n", x);
// 	while(1); /* Run Once */
// 	// delay(2000); /* Repeat after delay */
// }
