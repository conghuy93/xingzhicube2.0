/*
 * Vietnam weather (Open-Meteo, free, no API key).
 *
 * Fetches current temperature + weather condition for a location and exposes a
 * short Vietnamese summary string, e.g. "Hà Nội 28°C, Có mây".
 *
 * Open-Meteo endpoint (HTTPS, no key required):
 *   https://api.open-meteo.com/v1/forecast?latitude=..&longitude=..&current=temperature_2m,weather_code
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Start the background weather fetch task (idempotent). city is a display name
 * (UTF-8) such as "Hà Nội". Coordinates default Vietnam timezone. */
void WeatherVn_Start(double lat, double lon, const char* city);

/* Copy the latest Vietnamese summary into out (UTF-8). Returns 1 if a valid
 * result is available, 0 otherwise (out gets a "đang tải" placeholder). */
int WeatherVn_Get(char* out, int out_size);

/* Latest temperature in °C (or -999 if not available yet). */
int WeatherVn_GetTemp(void);

/* Request an immediate refresh (non-blocking). */
void WeatherVn_Refresh(void);

/* Change the active location, persist to NVS, and refresh immediately. */
void WeatherVn_SetLocation(double lat, double lon, const char* city);

/* Get the current location (city UTF-8 + coordinates). */
void WeatherVn_GetLocation(char* city, int city_size, double* lat, double* lon);

/* Auto-detect location from the public IP (ip-api.com). Applies + saves on
 * success. Returns 1 on success, 0 on failure. May block a few seconds. */
int WeatherVn_AutoLocateByIP(void);

#ifdef __cplusplus
}
#endif
