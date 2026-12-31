/*
 * Stellarium
 * Copyright (C) 2002 Fabien Chereau
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Suite 500, Boston, MA  02110-1335, USA.
 */

#ifndef STELUTILS_HPP
#define STELUTILS_HPP

#include <set>
#include <cmath>
#include <functional>
#include "VecMath.hpp"

#include <QtEndian>
#include <QVariantMap>
#include <QDateTime>
#include <QString>
#include <QStringList>

// astronomical unit (km)
#define AU 149597870.691
#define AUf 149597870.691f
#define AU_KM (1.0/149597870.691)
#define AU_KMf (1.0f/149597870.691f)
// Parsec (km)
#define PARSEC 30.857e12
// Parsec (LY)
#define PARSEC_LY 3.261563777
// speed of light (km/sec)
#define SPEED_OF_LIGHT 299792.458
// Ecliptic obliquity of J2000.0, degrees
#define EPS_0 23.4392803055555555555556
// Equatorial radius of the Earth in km (WGS-84)
#define EARTH_RADIUS 6378.1366
// Equatorial radius of the Sun in km
#define SUN_RADIUS 696000.
// Equatorial radius of the Moon in km
#define MOON_RADIUS 1738.
// 1 mas to 1 radian, is M_PI / (3600000. * 180.)
#define MAS2RAD 4.8481368110953594e-9
// julian year in seconds that is 365.25 * 86400.
#define JYEAR_SECONDS 31557600.0

// Add a few frequently used extra math-type literals
#ifndef M_PI_180
	#define M_PI_180    (M_PI/180.)
#endif
#ifndef M_180_PI
	#define M_180_PI    (180./M_PI)
#endif
// Add some math literals in float version to avoid many static_casts
#ifndef M_PIf
	#define M_PIf       3.14159265358979323846f   // pi
#endif
#ifndef M_PI_2f
	#define M_PI_2f     1.57079632679489661923f   // pi/2
#endif
#ifndef M_PI_4f
	#define M_PI_4f     0.785398163397448309616f  // pi/4
#endif
#ifndef M_1_PIf
	#define M_1_PIf     0.318309886183790671538f  // 1/pi
#endif
#ifndef M_2_PIf
	#define M_2_PIf     0.636619772367581343076f  // 2/pi
#endif
#ifndef M_PI_180f
	#define M_PI_180f   (M_PIf/180.f)
#endif
#ifndef M_180_PIf
	#define M_180_PIf   (180.f/M_PIf)
#endif

#ifndef M_RAD_ARCSECOND
	#define M_RAD_ARCSECOND (M_PI_180 / 3600.)
#endif

#define stelpow10f(x) std::exp((x) * 2.3025850930f)

#define L1S(x) QLatin1String(x)

// Allow parallel evaluation of std::transform_reduce(std::execution::par, ...) or
// std::sort(std::execution::par, ...) where known. Not all compilers know it.
// Use std::transform_reduce(STD_EXECUTION_PAR_COMMA ...) for the general case.
#if STD_EXECUTION_KNOWN
# define STD_EXECUTION_PAR_COMMA std::execution::par,
#else
# define STD_EXECUTION_PAR_COMMA
#endif

constexpr double DEFAULT_FONT_SIZE = 13;

//! @namespace StelUtils contains general purpose utility functions.
namespace StelUtils
{
	static inline constexpr double J2000 = 2451545.0;

	//! Return the full name of stellarium, i.e. "Stellarium 23.1"
	QString getApplicationName();

	//! Return the version of stellarium, i.e. "23.1.0"
	QString getApplicationVersion();

	//! Return whether the version of stellarium contains a revision id
	bool isApplicationVersionDetailed();

	//! Return the public version of stellarium, i.e. "23.1"
	QString getApplicationPublicVersion();

	//! Return the series of stellarium, i.e. "23.0"
	QString getApplicationSeries();

	//! Return the name and the version of operating system, i.e. "macOS 12.5"
	QString getOperatingSystemInfo();

	//! Return the user agent name, i.e. "Stellarium/0.15.0 (Linux)"
	QString getUserAgentString();

        //! Return the addressing mode string, i.e. "64-bit"
        QString getAddressingMode();

	/*! \brief Get a long integer from a JSON value
	 *
	 *  QJsonValue stores JSON numbers as double-precision floating-point values. This means
	 *  that numbers greater than 2^53-1 will be rounded, which is unacceptable for e.g. ids
	 *  like those of the Gaia catalog.
	 *  This function supports, in addition to normal JSON numbers, also representations of
	 *  numbers by JSON strings. If the value passed is a JSON string, it will be parsed to a
	 *  number. If it's a JSON number less than 2^53, it will be returned as is. Otherwise it
	 *  will return 0, as QJsonValue's getters would in case of a type mismatch.
	 */
	qint64 getLongLong(const class QJsonValue& v);

	inline const QString getEndLineChar() {
		#ifdef Q_OS_WIN
		const QString stelEndl="\r\n";
		#else
		const QString stelEndl="\n";
		#endif
		return stelEndl;
	}

	//! Convert hours, minutes, seconds to decimal hours
	inline double hmsToHours(const unsigned int h, const unsigned int m, const double s){
		return static_cast<double>(h)+static_cast<double>(m)/60.+s/3600.;
	}

	//! Convert an angle in hms format to radian.
	//! @param h hour component
	//! @param m minute component
	//! @param s second component
	//! @return angle in radian
	inline double hmsToRad(const unsigned int h, const unsigned int m, const double s){
		return hmsToHours(h, m, s)*M_PI/12.;
	}

	//! Convert an angle in +-dms format to radian.
	//! @param d degree component
	//! @param m arcmin component
	//! @param s arcsec component
	//! @return angle in radian
	inline double dmsToRad(const int d, const unsigned int m, const double s){
		double rad = M_PI_180*qAbs(d)+M_PI/10800.*m+s*M_PI/648000.;
		return (d<0 ? -rad : rad);
	}

	//! Convert an angle in radian to hms format.
	//! @param rad input angle in radian
	//! @param h hour component
	//! @param m minute component
	//! @param s second component
	void radToHms(double rad, unsigned int& h, unsigned int& m, double& s);

	//! Convert an angle in radian to +-dms format.
	//! @param rad input angle in radian
	//! @param sign true if positive, false otherwise
	//! @param d degree component
	//! @param m minute component
	//! @param s second component
	//! @param precision when 0 or more, the angle is rounded to this many decimals of a second
	//! before it is split, so the seconds never round up to 60 when shown with that precision.
	//! When negative (the default), seconds above 59.9 are carried into the minutes.
	void radToDms(double rad, bool& sign, unsigned int& d, unsigned int& m, double& s, int precision = -1);

	//! Convert an angle in radian to decimal degree.
	//! @param rad input angle in radian
	//! @param sign true if positive, false otherwise
	//! @param deg decimal degree
	Q_DECL_DEPRECATED_X("just use rad*M_180_PI instead")
	void radToDecDeg(double rad, bool& sign, double& deg);

	//! Convert an angle in radian to a decimal degree string.
	//! @param angle input angle in radian
	//! @param precision
	//! @param useD Define if letter "d" must be used instead of deg sign
	//! @param positive Define if function should use 0-360 degrees
	QString radToDecDegStr(const double angle, const int precision = 4, const bool useD=false, const bool positive=false);
	//! Convert an angle in radian to a decimal degree string for narration.
	//! @param angle input angle in radian
	//! @param precision
	//! @param useD (ignored)
	//! @param positive Define if function should use 0-360 degrees
	QString radToDecDegNarration(const double angle, const int precision = 4, const bool useD=false, const bool positive=false);

	//! Convert an angle in radian to a hms formatted string.
	//! If the second, minute part is == 0, it is not output
	//! @param angle input angle in radian
	QString radToHmsStrAdapt(const double angle);

	//! Convert an angle in radian to a hms formatted string.
	//! @param angle input angle in radian
	//! @param decimal output decimal second value
	QString radToHmsStr(const double angle, const bool decimal=false);
	//! Convert an angle in radian to a hms formatted string for narration.
	//! @param angle input angle in radian
	//! @param decimal output decimal second value
	QString radToHmsNarration(const double angle, const bool decimal=false);

	//! Convert an angle in radian to a dms formatted string.
	//! If the second, minute part is == 0, it is not output
	//! @param angle input angle in radian
	//! @param useD Define if letter "d" must be used instead of deg sign
	QString radToDmsStrAdapt(const double angle, const bool useD=false);

	//! Convert an angle in radian to a dms formatted string.
	//! @param angle input angle in radian	
	//! @param decimal output second value with decimal fraction
	//! @param useD Define if letter "d" must be used instead of deg sign
	QString radToDmsStr(const double angle, const bool decimal=false, const bool useD=false);
	//! Convert an angle in radian to a dms formatted string for narration.
	//! @param angle input angle in radian
	//! @param decimal output second value with decimal fraction
	//! @param useD (ignored)
	QString radToDmsNarration(const double angle, const bool decimal=false, const bool useD=false);

	//! Convert an angle in radian to a dms formatted string.
	//! @param angle input angle in radian
	//! @param precision
	//! @param useD Define if letter "d" must be used instead of deg sign
	QString radToDmsPStr(const double angle, const int precision = 0, const bool useD=false);
	//! Convert an angle in radian to a dms formatted string for narration.
	//! @param angle input angle in radian
	//! @param precision
	//! @param useD (ignored)
	QString radToDmsPNarration(const double angle, const int precision = 0, const bool useD=false);

	//! Convert an angle in decimal degree to +-dms format.
	//! @param angle input angle in decimal degree
	//! @param sign true if positive, false otherwise
	//! @param d degree component
	//! @param m minute component
	//! @param s second component
	//! @param precision when 0 or more, the angle is rounded to this many decimals of a second
	//! before it is split, so the seconds match what is shown with that precision.
	//! When negative (the default), seconds above 59.9 are carried into the minutes.
	void decDegToDms(double angle, bool& sign, unsigned int& d, unsigned int& m, double& s, int precision = -1);

	//! Convert an angle in decimal degrees to a dms formatted string.
	//! @param angle input angle in decimal degrees
	QString decDegToDmsStr(const double angle);
	//! Convert an angle in decimal degrees to a dms formatted string for narration.
	//! @param sayPlus true if the positivw sign really should be spoken
	QString decDegToDmsNarration(const double angle, bool sayPlus=false);

	//! Convert latitude in decimal degrees to a dms formatted string or use decimal values.
	//! @param latitude in decimal degrees
	//! @param dms set true to use DMS formatted string
	QString decDegToLatitudeStr(const double latitude, bool dms = true);
	//! Convert latitude in decimal degrees to a dms formatted string or use decimal values. Interface equals decDegToLatitudeStr().
	//! @param latitude in decimal degrees
	//! @param dms set true to use DMS formatted string
	QString decDegToLatitudeNarration(const double latitude, bool dms = true);


	//! Convert longitude in decimal degrees to a dms formatted string.
	//! @param longitude in decimal degrees
	//! @param eastPositive set true to counting East direction positive
	//! @param semiSphere set true to use -180..180 degrees range (0..360 degrees otherwise)
	//! @param dms set true to use DMS formatted string
	QString decDegToLongitudeStr(const double longitude, bool eastPositive = true, bool semiSphere = true, bool dms = true);
	//! Convert longitude in decimal degrees to a narration-ready string. Interface equals decDegToLongitudeStr().
	//! @param longitude in decimal degrees
	//! @param eastPositive set true to counting East direction positive
	//! @param semiSphere set true to use -180..180 degrees range (0..360 degrees otherwise)
	//! @param dms set true to use DMS formatted string
	QString decDegToLongitudeNarration(const double longitude, bool eastPositive = true, bool semiSphere = true, bool dms = true);

	//! Convert a dms formatted string to an angle in radian
	//! @param s The input string
	double dmsStrToRad(const QString& s);

	//! Convert from spherical coordinates to Rectangular direction.
	//! @param lng longitude in radian
	//! @param lat latitude in radian
	//! @param v the resulting 3D unit vector
	inline void spheToRect(const double lng, const double lat, Vec3d& v){
		const double cosLat = cos(lat);
		v.set(cos(lng) * cosLat, sin(lng) * cosLat, sin(lat));
	}

	//! Convert from spherical coordinates to Rectangular direction.
	//! @param lng longitude in radian
	//! @param lat latitude in radian
	//! @param v the resulting 3D unit vector
	inline void spheToRect(const float lng, const float lat, Vec3f& v){
		const double dlng = static_cast<double>(lng), dlat = static_cast<double>(lat), cosLat = cos(dlat);
		v.set(static_cast<float>(cos(dlng) * cosLat), static_cast<float>(sin(dlng) * cosLat), sinf(lat));
	}

	//! Convert from spherical coordinates to Rectangular direction.
	//! @param lng longitude in radian
	//! @param lat latitude in radian
	//! @param v the resulting 3D unit vector
	inline void spheToRect(const double lng, const double lat, Vec3f& v){
		const float cosLat = cos(static_cast<float>(lat));
		v.set(cos(static_cast<float>(lng)) * cosLat, sin(static_cast<float>(lng)) * cosLat, sin(static_cast<float>(lat)));
	}

	//! Convert from spherical coordinates to Rectangular direction.
	//! @param lng longitude in radian
	//! @param lat latitude in radian
	//! @param v the resulting 3D unit vector
	inline void spheToRect(const float lng, const float lat, Vec3d& v){
		const double dlng = static_cast<double>(lng), dlat = static_cast<double>(lat), cosLat = cos(dlat);
		v.set(cos(dlng) * cosLat, sin(dlng) * cosLat, sin(dlat));
	}

	//! Convert from Rectangular direction to spherical coordinate components.
	//! @param lng double* to store longitude in radian [-pi, pi]
	//! @param lat double* to store latitude in radian
	//! @param v the input 3D vector
	inline void rectToSphe(double *lng, double *lat, const Vec3d& v){
		*lat = atan2(v[2], sqrt(v[0]*v[0] + v[1]*v[1]));
		*lng = atan2(v[1],v[0]);
	}

	//! Convert from Rectangular direction to spherical coordinate components.
	//! @param lng float* to store longitude in radian [-pi, pi]
	//! @param lat float* to store latitude in radian
	//! @param v the input 3D vector
	inline void rectToSphe(float *lng, float *lat, const Vec3d& v){
		*lng = static_cast<float>(atan2(v[1],v[0]));
		*lat = atan2(v[2], sqrt(v[0]*v[0] + v[1]*v[1]));
	}


	//! Convert from Rectangular direction to spherical coordinate components.
	//! @param lng float* to store longitude in radian [-pi, pi]
	//! @param lat float* to store latitude in radian
	//! @param v the input 3D vector
	inline void rectToSphe(float *lng, float *lat, const Vec3f& v){
		*lat = atan2(v[2], sqrt(v[0]*v[0] + v[1]*v[1]));
		*lng = atan2f(v[1],v[0]);
	}

	//! Convert from Rectangular direction to spherical coordinate components.
	//! @param lng double* to store longitude in radian [-pi, pi]
	//! @param lat double* to store latitude in radian
	//! @param v the input 3D vector
	inline void rectToSphe(double *lng, double *lat, const Vec3f &v){
		*lat = atan2(static_cast<double>(v[2]), sqrt(static_cast<double>(v[0]*v[0] + v[1]*v[1])));
		*lng = atan2(static_cast<double>(v[1]),static_cast<double>(v[0]));
	}

	//! Convert from spherical coordinates (including distance) to Rectangular direction.
	//! @param lng longitude in radian
	//! @param lat latitude in radian
	//! @param r length of radius vector (distance)
	//! @param v the resulting 3D unit vector
	inline void spheToRect(const double lng, const double lat, const double r, Vec3d& v){
		const double cosLat = cos(lat);
		v.set(cos(lng) * cosLat * r, sin(lng) * cosLat * r, sin(lat) * r);
	}

	//! Convert from Rectangular direction to spherical coordinate components (including distance).
	//! @param lng double* to store longitude in radian [-pi, pi]
	//! @param lat double* to store latitude in radian
	//! @param r double*   length of radius vector (distance)
	//! @param v the input 3D vector
	inline void rectToSphe(double *lng, double *lat, double *r, const Vec3d& v){
		*r = v.norm();
		*lat = atan2(v[2], sqrt(v[0]*v[0] + v[1]*v[1]));
		*lng = atan2(v[1],v[0]);
	}

	//! Coordinate Transformation from equatorial to ecliptical
	inline void equToEcl(const double raRad, const double decRad, const double eclRad, double *lambdaRad, double *betaRad){
		*lambdaRad=std::atan2(std::sin(raRad)*std::cos(eclRad)+std::tan(decRad)*std::sin(eclRad), std::cos(raRad));
		*betaRad=std::asin(std::sin(decRad)*std::cos(eclRad)-std::cos(decRad)*std::sin(eclRad)*std::sin(raRad));
	}

	//! Coordinate Transformation from ecliptical to equatorial
	inline void eclToEqu(const double lambdaRad, const double betaRad, const double eclRad, double *raRad, double *decRad){
		*raRad = std::atan2(std::sin(lambdaRad)*std::cos(eclRad)-std::tan(betaRad)*std::sin(eclRad), std::cos(lambdaRad));
		*decRad = std::asin(std::sin(betaRad)*std::cos(eclRad)+std::cos(betaRad)*std::sin(eclRad)*std::sin(lambdaRad));
	}

	//! Convert a string longitude, latitude, RA or declination angle
	//! to radians.
	//! @param str the angle in a format according to:
	//!   angle ::= [sign¹] ( real [degs | mins | secs]
	//!                     | [integer degs] ( [integer mins] real secs
	//!                                       | real mins )
	//!                     ) [cardinal¹]            
	//!   sign ::= + | -
	//!   digit := 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
	//!   integer ::= digit [digits]
	//!   real ::= integer [. integer]
	//!   degs ::= d | h² | U+00B0 | U+00BA³
	//!   mins ::= m | '
	//!   secs ::= s | "
	//!   cardinal ::= N² | S² | E | W
	//!   ¹) A cardinal point overrides any sign. N and E result in a positive,
	//!      W and S in a negative angle.
	//!   ²) The use of the cardinal points N and S together with the hour sign
	//!      'H' or 'h' is forbidden.
	//!   ³) The MASCULINE ORDINAL INDICATOR U+00BA is accepted, considering
	//!      Spanish QWERTY keyboards.
	//! The string is parsed without regarding to case, except that, after a
	//! single real, a solitary 's' indicates seconds whereas an 'S' indicates South.
	//! It is highly recommended to use lower case for hdms and upper case for NSEW.
	//! Latitude: North is positive, South is negative.
	//! Longitude: East is positive, West is negative.
	//! @return the angle in radians.
	double getDecAngle(const QString& str);

	//! Natural ("human") comparison of two strings: alternating non-digit and
	//! digit segments are compared so that e.g. "NGC 9" sorts before "NGC 10".
	//! Letter comparison is case-insensitive. Does not depend on an ICU-backed
	//! QCollator, so it behaves identically on all platforms.
	//! @return true if @p a should be ordered before @p b.
	bool naturalLessThan(const QString& a, const QString& b);

	//! Check if a number is a power of 2.
	inline bool isPowerOfTwo(const int value){
		return (value & -value) == value;
	}

	//! Return the smallest power of two greater than or equal to the given value.
	int getBiggerPowerOfTwo(int value);

	//! Return the largest power of two smaller than or equal to the given value
	int getSmallerPowerOfTwo(const int value);

	//! Return the inverse sinus hyperbolic of z.
	inline double asinh(const double z){
		return (z>0 ? std::log(z + std::sqrt(z*z+1)) :
			     -std::log(-z + std::sqrt(z*z+1)));
	}

	//! Integer modulo where the result is always nonnegative. [0..b-1]
	inline int imod(const int a, const int b){
		int ret = a % b;
		if(ret < 0)
			ret+=b;
		return ret;
	}
	//! Integer modulo where the result is always positive. [1..b]
	inline int amod(const int a, const int b){
		int ret = a % b;
		if(ret <= 0)
			ret+=b;
		return ret;
	}
	//! Integer interval modulo. [a..b)
	inline int amod(const int x, const int a, const int b){
		if (a==b)
			return x;
		int ret = imod(x-a, b-a);
		return ret+a;
	}
	//! Double modulo where the result is always nonnegative. [0..(b
	inline double fmodpos(const double a, const double b){
		double ret = fmod(a, b);
		if(ret < 0)
			ret+=b;
		return ret;
	}
	//! Float modulo where the result is always nonnegative. [0..(b
	inline float fmodpos(const float a, const float b){
		float ret = fmodf(a, b);
		if(ret < 0)
			ret+=b;
		return ret;
	}

	//! Floor integer division provides truncating to the next lower integer, also for negative numerators.
	//! https://stackoverflow.com/questions/2622441/c-integer-floor-function
	//! @returns floor(num/den)
	inline int intFloorDiv (int num, int den)
	{
	  if (0 < (num^den)) // lgtm [cpp/bitwise-sign-check]
	    return num/den;
	  else
	    {
	      ldiv_t res = ldiv(num,den);
	      return (res.rem)? res.quot-1
			      : res.quot;
	    }
	}

	//! version of intFloorDiv() for large integers.
	inline int intFloorDivLL(qint64 num, qint64 den)
	{
	  if (0 < (num^den)) // lgtm [cpp/bitwise-sign-check]
	    return int(num/den);
	  else
	    {
	      lldiv_t res = lldiv(num,den);
	      qint64 ret= (res.rem)? res.quot-1
			      : res.quot;
	      return int(ret);
	    }
	}

	///////////////////////////////////////////////////
	// New Qt based General Calendar Functions.
	//! Extract from julianDay a year, month, day for the Julian Date julianDay represents.
	//! @attention Under rare circumstances with a rounded result where julianDay=*.49999999xyz this will still round off whereas the time is less than a fraction from midnight of the next day.
	//! Depending on circumstances this may matter or not. If you need a full decoding of a Julian day number, prefer to use getDateTimeFromJulianDay()
	void getDateFromJulianDay(const double julianDay, int *year, int *month, int *day);

	//! Extract from julianDay an hour, minute, second.
	//! @attention Under rare circumstances with a rounded result where julianDay=*.49999999xyz this will lead to a factual result for *.5000000abc, i.e. not 24 but 0 hours, and wrapDay will be true.
	//! Depending on circumstances this may matter or not. If you need a full decoding of a Julian day number, prefer to use getDateTimeFromJulianDay()
	void getTimeFromJulianDay(const double julianDay, int *hour, int *minute, int *second, int *millis=Q_NULLPTR, bool *wrapDay=Q_NULLPTR);

	//! Extract from julianDay a year, month, day, hour, minute, second and (optional) millisecond for the Julian Day julianDay represents.
	//! This is the preferred method of complete decoding of a Julian day number.
	void getDateTimeFromJulianDay(const double julianDay, int *year, int *month, int *day, int *hour, int *minute, int *second, int *millis=Q_NULLPTR);

	//! Make hours (decimal format) from julianDay
	double getHoursFromJulianDay(const double julianDay);

	//! Parse an ISO8601 date string.
	//! Also handles negative and distant years.
	bool getDateTimeFromISO8601String(const QString& iso8601Date, int* y, int* m, int* d, int* h, int* min, float* s);
	
	//! Format the given Julian Day in (UTC) ISO8601 date string.
	//! Also handles negative and distant years.
	QString julianDayToISO8601String(const double jd, bool addMS = false);

	//! Format the given Julian Day in (UTC) EXIF date string (for screenshots).
	//! Also handles negative and distant years.
	QString julianDayToExifString(const double jd);

	//! Return the Julian Date matching the ISO8601 date string.
	//! Also handles negative and distant years.
	double getJulianDayFromISO8601String(const QString& iso8601Date, bool* ok);
	
	//! Format the date and day-of-week per the format in fmt
	//! (see QDateTime::toString()). Uses the @b system locale, not
	//! the one set in Stellarium.
	//! @return QString representing the formatted date
	QString localeDateString(const int year, const int month, const int day, const int dayOfWeek, const QString &fmt);

	//! Format the date and day-of-week per the @b system locale's
	//! QLocale::ShortFormat.
	//! @return QString representing the formatted date
	QString localeDateString(const int year, const int month, const int day, const int dayOfWeek);

	//! Return a day number of week for date
	//! @return number of day: 0 - sunday, 1 - monday,..
	int getDayOfWeek(int year, int month, int day);
	inline int getDayOfWeek(double JD)
	{
		double d= fmodpos(JD+1.5, 7);
		return std::lround(floor(d));
	}

	//! Format the discovery date
	//! @return QString representing the formatted date
	QString localeDiscoveryDateString(const QString& discovery);

	//! Get the current Julian Date from system time.
	//! @return the current Julian Date
	double getJDFromSystem();

	//! Get the Julian Day Number (JD) from Besselian epoch.
	//! @param epoch Besselian epoch, expressed as year with decimal fraction
	//! @return Julian Day number (JD) for B<Year>
	double getJDFromBesselianEpoch(const double epoch);

	//! Get the Julian Day Number (JD) from Julian epoch.
	//! @param epoch Julian epoch, expressed as year with decimal fraction
	//! @return Julian Day number (JD) for J<Year>
	double getJDFromJulianEpoch(const double epoch);

	//! Convert a time of day to the fraction of a Julian Day.
	//! Note that a Julian Day starts at 12:00, not 0:00, and
	//! so 12:00 == 0.0 and 0:00 == 0.5
	double qTimeToJDFraction(const QTime& time);

	//! Convert a fraction of a Julian Day to a QTime
	QTime jdFractionToQTime(const double jd);

	//! Convert a QT QDateTime class to julian day.
	//! @param dateTime the UTC QDateTime to convert
	//! @result the matching decimal Julian Day
	inline double qDateTimeToJd(const QDateTime& dateTime){
		Q_ASSERT(dateTime.timeSpec()==Qt::UTC);
		return dateTime.date().toJulianDay()+static_cast<double>(1./(24*60*60*1000))*QTime(0, 0, 0, 0).msecsTo(dateTime.time())-0.5;
	}

	//! Convert a Julian Day number to a QDateTime.
	//! @param jd Julian Day number (with fractions) to convert
	//! @param timeSpec a @c Qt::TimeSpec constant. Meaningful in this context seem only Qt::UTC (preferred) and Qt::LocalTime (useful in some GUI contexts).
	//! @note From 2008 to 2022-05 this converted to local time zone, not to UTC as specified and intended.
	//!        The old behaviour is kept with @p timeSpec set to Qt::LocalTime.
	//! If you use Qt::LocalTime, you should add StelCore::getUTCOffset(jd)/24 to the current JD before calling this to have @p jd as a "local time zone corrected JD" before conversion.
	//! @result the matching QDateTime
	//! @note QDate has no year zero. This and other idiosyncrasies of QDateTime may limit the applicability of program parts which use this method to positive years or may cause other issues.
	QDateTime jdToQDateTime(const double& jd, const Qt::TimeSpec timeSpec);

	//! Compute Julian day number from calendar date.
	//! Uses QDate functionality if possible, but also works for negative JD.
	//! Dates before 1582-10-15 are in the Julian Calendar.
	//! @param newjd pointer to JD
	//! @param y Calendar year.
	//! @param m month, 1=January ... 12=December
	//! @param d day
	//! @param h hour
	//! @param min minute
	//! @param s second
	//! @result true in all conceivable cases.
	bool getJDFromDate(double* newjd, const int y, const int m, const int d, const int h, const int min, const float s);

	int numberOfDaysInMonthInYear(const int month, const int year);
	//! @result true if year is a leap year. Observes 1582 switch from Julian to Gregorian Calendar.
	bool isLeapYear(const int year);
	//! Find day number for date in year.
	//! Meeus, Astronomical Algorithms 2nd ed., 1998, ch.7, p.65
	int dayInYear(const int year, const int month, const int day);
	//! Find date from day number within year and the year.
	//! Meeus, AA 2nd, 1998, ch.7 p.66
	//! @returns Vec3i(year, month, day)
	Vec3i dateFromDayYear(const int day, const int year);
	//! Return a fractional year like YYYY.ddddd. For negative years, the year number is decreased. E.g. -500.5 occurs in -501.
	double yearFraction(const int year, const int month, const double day);

	bool changeDateTimeForRollover(int oy, int om, int od, int oh, int omin, int os,
				       int* ry, int* rm, int* rd, int* rh, int* rmin, int* rs);

	//! Output a QVariantMap to qDebug().  Formats like a tree where there are nested objects.
	void debugQVariantMap(const QVariant& m, const QString& indent="", const QString& key="");


	/// Compute acos(x)
	//! The taylor serie is not accurate around x=1 and x=-1
	inline float fastAcos(const float x)
	{
		return static_cast<float>(M_PI_2) - (x + x*x*x * (1.f/6.f + x*x * (3.f/40.f + 5.f/112.f * x*x)) );
	}

	//! Compute exp(x) for small exponents x
	inline float fastExp(const float x)
	{
		return (x>=0)?
			(1.f + x*(1.f+ x/2.f*(1.f+ x/3.f*(1.f+x/4.f*(1.f+x/5.f))))):
				1.f / (1.f -x*(1.f -x/2.f*(1.f- x/3.f*(1.f-x/4.f*(1.f-x/5.f)))));
	}

	// Calculate and return sidereal period in days from semi-major axis (in AU)
	//double calculateSiderealPeriod(const double SemiMajorAxis);  MOVED TO Orbit.h

	//! Convert decimal hours to hours, minutes, seconds
	//! Format for:
	//! @p minutesOnly        |      false     |   true
	//! ----------------------|----------------|----------
	//! @p colonFormat=false  |  "HhMMmSS.Ss"  | "HHhMMm"
	//! @p colonFormat=true   |  "H:MM:SS.S"   | "HH:MM"
	QString hoursToHmsStr(const double hours, const bool minutesOnly = false, const bool colonFormat=false);
	QString hoursToHmsStr(const float hours, const bool minutesOnly = false, const bool colonFormat=false);

	//! Convert decimal hours to hours, minutes, seconds in a narrate-ready long format
	//! Format for:
	//! @p minutesOnly        |      false                               |   true
	//! ----------------------|------------------------------------------|----------
	//!                       |  "H hours, MM minutes and SS.S seconds"  | "HH hours and MM minutes"
	//! @p colonFormat is ignored (only kept for signature compatibility)
	QString hoursToHmsNarration(const double hours, const bool minutesOnly = false, const bool colonFormat=false);
	QString hoursToHmsNarration(const float hours, const bool minutesOnly = false, const bool colonFormat=false);

	//QString hoursToNarration(const double hours, const bool minutesOnly = false); // OBSOLETE? TOO CONFUSE NAME.
	//QString hoursToNarration(const float hours, const bool minutesOnly = false);

	//! Construct a speech-ready wording for ordinary floating point numbers.
	//! Accounts for
	//! - Minus sign
	//! - dot versus comma
	QString narrateDecimal(double num, int decimals=2);

	//! Convert JD to hours and minutes
	QString getHoursMinutesFromJulianDay(const double julianDay);

	//! Convert a hms formatted string to decimal hours
	double hmsStrToHours(const QString& s);

	//! Convert days (float) to a time string
	QString daysFloatToDHMS(float days);
	//! Convert days (float) to a time string ready for speech output
	QString daysFloatToDHMSnarration(float days);

	//! Insert explicit line breaks into a text which is displayed in the info panel.
	//! Breaking is done at spaces. Tokens of scripts written without spaces (CJK) which are
	//! longer than @p limit are additionally split between characters, while HTML markup is
	//! never split.
	//! @param s the text, may contain simple HTML markup like @c &lt;em&gt; or @c &lt;br/&gt;
	//! @param limit approximate line length in columns of half an em, i.e. CJK characters
	//!        count as two columns
	QString wrapText(const QString& s, const int limit = 52);

	//! Get Delta-T estimation for a given date.
	//! This is just an "empty" correction function, returning 0.
	double getDeltaTwithoutCorrection(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Note that this method is recommended for the year range:
	//! -1999 to +3000. It gives details for -500...+2150.
	//! Implementation of algorithm by Espenak & Meeus (2006) for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByEspenakMeeus(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Note that this method is recommended for the year range:
	//! -1999 to +3000. It gives details for -500...+2150.
	//! Implementation of algorithm by Espenak & Meeus (2006) with modified formulae for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByEspenakMeeusModified(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Schoch (1931) for DeltaT computation,
	//! outdated but may be useful for science-historical purposes.
	//! Source: Schoch, C. (1931). Die sekulare Accelaration des Mondes und der Sonne.
	//! Astronomische Abhandlungen, Ergnzungshefte zu den Astronomischen Nachrichten,
	//! Band 8, B2. Kiel.
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTBySchoch(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Clemence (1948) for DeltaT computation,
	//! outdated but may be useful for science-historical purposes.
	//! Source: On the system of astronomical constants.
	//! Clemence, G. M.
	//! Astronomical Journal, Vol. 53, p. 169
	//! 1948AJ.....53..169C [http://adsabs.harvard.edu/abs/1948AJ.....53..169C]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByClemence(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by IAU (1952) for DeltaT computation,
	//! outdated but may be useful for science-historical purposes.
	//! Source: Spencer Jones, H., "The Rotation of the Earth, and the Secular Accelerations of the Sun, Moon and Planets",
	//! Monthly Notices of the Royal Astronomical Society, 99 (1939), 541-558
	//! http://adsabs.harvard.edu/abs/1939MNRAS..99..541S
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByIAU(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Astronomical Ephemeris (1960) for DeltaT computation.
	//! Sources: Spencer Jones, H., "The Rotation of the Earth, and the Secular Accelerations of the Sun, Moon and Planets",
	//! Monthly Notices of the Royal Astronomical Society, 99 (1939), 541-558
	//! http://adsabs.harvard.edu/abs/1939MNRAS..99..541S
	//! or Explanatory Supplement to the Astr. Ephemeris, 1961, p.87.
	//! Also used by Mucke&Meeus, Canon of Solar Eclipses, Vienna 1983.
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByAstronomicalEphemeris(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Tuckerman (1962, 1964) & Goldstine (1973) for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByTuckermanGoldstine(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Muller & Stephenson (1975) for DeltaT computation.
	//! Source: The accelerations of the earth and moon from early astronomical observations
	//! Muller, P. M.; Stephenson, F. R.
	//! Growth rhythms and the history of the earth's rotation; Proceedings of the Interdisciplinary
	//! Winter Conference on Biological Clocks and Changes in the Earth's Rotation: Geophysical and
	//! Astronomical Consequences, Newcastle-upon-Tyne, England, January 8-10, 1974. (A76-18126 06-46)
	//! London, Wiley-Interscience, 1975, p. 459-533; Discussion, p. 534.
	//! 1975grhe.conf..459M [http://adsabs.harvard.edu/abs/1975grhe.conf..459M]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByMullerStephenson(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Stephenson (1978) for DeltaT computation.
	//! Source: Pre-Telescopic Astronomical Observations
	//! Stephenson, F. R.
	//! Tidal Friction and the Earth's Rotation, Proceedings of a Workshop, held in Bielefeld,
	//! September 26-30, 1977, Edited by P. Brosche, and J. Sundermann. Berlin: Springer-Verlag, 1978, p.5
	//! 1978tfer.conf....5S [http://adsabs.harvard.edu/abs/1978tfer.conf....5S]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByStephenson1978(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Stephenson (1997) for DeltaT computation.
	//! Source: Book "Historical Eclipses and Earth's Rotation" by F. R. Stephenson (1997)
	//! http://ebooks.cambridge.org/ebook.jsf?bid=CBO9780511525186
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByStephenson1997(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Schmadel & Zech (1979) for DeltaT computation.
	//! Outdated, but may be useful for science-historical purposes.
	//! Source: Polynomial approximations for the correction delta T E.T.-U.T. in the period 1800-1975
	//! Schmadel, L. D.; Zech, G.
	//! Acta Astronomica, vol. 29, no. 1, 1979, p. 101-104.
	//! 1979AcA....29..101S [http://adsabs.harvard.edu/abs/1979AcA....29..101S]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	//! @note The polynome is strictly applicable 1800...1975 only! Delivers values for the nearer edge (1800/1989) if jDay is outside.
	double getDeltaTBySchmadelZech1979(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Morrison & Stephenson (1982) for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByMorrisonStephenson1982(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Stephenson & Morrison (1984) for DeltaT computation
	//! Source: Long-term changes in the rotation of the earth - 700 B.C. to A.D. 1980.
	//! Stephenson, F. R.; Morrison, L. V.
	//! Philosophical Transactions, Series A (ISSN 0080-4614), vol. 313, no. 1524, Nov. 27, 1984, p. 47-70.
	//! 1984RSPTA.313...47S [http://adsabs.harvard.edu/abs/1984RSPTA.313...47S]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or Zero if date outside years -391..1600
	double getDeltaTByStephensonMorrison1984(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Stephenson & Morrison (1995) for DeltaT computation
	//! Source: Long-Term Fluctuations in the Earth's Rotation: 700 BC to AD 1990.
	//! Stephenson, F. R.; Morrison, L. V.
	//! Philosophical Transactions: Physical Sciences and Engineering, Volume 351, Issue 1695, pp. 165-202
	//! 1995RSPTA.351..165S [http://adsabs.harvard.edu/abs/1995RSPTA.351..165S]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByStephensonMorrison1995(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Stephenson & Houlden (1986) for DeltaT computation
	//! Source: STEPHENSON F.R and HOULDEN M.A. - Atlas of Historical Eclipse Maps - Cambridge Univ.Press. (1986)
	//! [https://assets.cambridge.org/97805212/67236/frontmatter/9780521267236_frontmatter.pdf]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or 0 if year > 1600
	double getDeltaTByStephensonHoulden(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Espenak (1987, 1989) for DeltaT computation.
	//! This relation should not be used before around 1950 or after around 2100 (Espenak, pers. comm.).
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByEspenak(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Borkowski (1988) for DeltaT computation.
	//! Source: ELP 2000-85 and the dynamic time-universal time relation
	//! Borkowski, K. M.
	//! Astronomy and Astrophysics (ISSN 0004-6361), vol. 205, no. 1-2, Oct. 1988, p. L8-L10.
	//! 1988A&A...205L...8B [http://adsabs.harvard.edu/abs/1988A&A...205L...8B]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByBorkowski(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Schmadel & Zech (1988) for DeltaT computation.
	//! Source: Empirical Transformations from U.T. to E.T. for the Period 1800-1988
	//! Schmadel, L. D.; Zech, G.
	//! Astronomische Nachrichten 309, 219-221
	//! 1988AN....309..219S [http://adsabs.harvard.edu/abs/1988AN....309..219S]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	//! @note The polynome is strictly applicable 1800...1988 only! Delivers values for the nearer edge (1800/1989) if jDay is outside.
	double getDeltaTBySchmadelZech1988(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Chapront-Touzé & Chapront (1991) for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or 0 if year not in -391..1600
	double getDeltaTByChaprontTouze(const double jDay);	

	//! Get Delta-T estimation for a given date.
	//! Implementation of the "historical" part of the algorithm by JPL Horizons for DeltaT computation.
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or 0 if year not in -2999..1620 (!)
	double getDeltaTByJPLHorizons(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Morrison & Stephenson (2004, 2005) for DeltaT computation.
	//! Sources: Historical values of the Earth's clock error ΔT and the calculation of eclipses
	//! Morrison, L. V.; Stephenson, F. R.
	//! Journal for the History of Astronomy (ISSN 0021-8286), Vol. 35, Part 3, No. 120, p. 327 - 336 (2004)
	//! 2004JHA....35..327M [http://adsabs.harvard.edu/abs/2004JHA....35..327M]
	//! Addendum: Historical values of the Earth's clock error
	//! Morrison, L. V.; Stephenson, F. R.
	//! Journal for the History of Astronomy (ISSN 0021-8286), Vol. 36, Part 3, No. 124, p. 339 (2005)
	//! 2005JHA....36..339M [http://adsabs.harvard.edu/abs/2005JHA....36..339M]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByMorrisonStephenson2004(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Reijs (2006) for DeltaT computation
	//! Details: http://www.iol.ie/~geniet/eng/DeltaTeval.htm
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByReijs(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Chapront, Chapront-Touze & Francou (1997) & Meeus (1998) for DeltaT computation
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByChaprontMeeus(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Meeus & Simons (2000) for DeltaT computation.
	//! Source: Polynomial approximations to Delta T, 1620-2000 AD
	//! Meeus, J.; Simons, L.
	//! Journal of the British Astronomical Association, vol.110, no.6, 323
	//! 2000JBAA..110..323M [http://adsabs.harvard.edu/abs/2000JBAA..110..323M]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or 0 if year not in 1620..2000
	double getDeltaTByMeeusSimons(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Montenbruck & Pfleger (2000) for DeltaT computation,
	//! a data fit through the table of values found in Meeus, Astronomical algorithms (1991).
	//! Book "Astronomy on the Personal Computer" by O. Montenbruck & T. Pfleger (4th ed., 2000), p.181-182
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds or 0 if not 1825<=year<2005
	double getDeltaTByMontenbruckPfleger(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Reingold & Dershowitz (1997, 2001, 2002, 2007, 2018) for DeltaT computation.
	//! This is again mostly a data fit based on the table in Meeus, Astronomical Algorithms (1991).
	//! This is the version given in the 4th edition ("the ultimate edition"; 2018) which added the fit
	//! for -500..1699 and 2006..2150 omitted from previous editions.
	//! Calendrical Calculations: The Ultimate Edition / Edward M. Reingold, Nachum Dershowitz - 4th Edition,
	//! Cambridge University Press, 2018. - 660p. ISBN: 9781107057623, DOI: 10.1017/9781107415058
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByReingoldDershowitz(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Banjevic (2006) for DeltaT computation.
	//! Source: Ancient eclipses and dating the fall of Babylon
	//! Banjevic, B.
	//! Publications of the Astronomical Observatory of Belgrade, Vol. 80, p. 251-257 (2006)
	//! 2006POBeo..80..251B [http://adsabs.harvard.edu/abs/2006POBeo..80..251B]
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByBanjevic(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of algorithm by Islam, Sadiq & Qureshi (2008 + revisited 2013) for DeltaT computation.
	//! Source: Error Minimization of Polynomial Approximation of DeltaT
	//! Islam, S. & Sadiq, M. & Qureshi, M. S.
	//! Journal of Astrophysics & Astronomy, Vol. 29, p. 363-366 (2008)
	//! http://www.ias.ac.in/jaa/dec2008/JAA610.pdf
	//! Note: These polynomials are based on the uncorrected deltaT table from the Astronomical Almanac, thus
	//! ndot = -26.0 arcsec/cy^2. Meeus & Simons (2000) corrected the deltaT table for years before 1955.5 using
	//! ndot = -25.7376 arcsec/cy^2. Therefore the accuracies stated by Meeus & Simons are correct and cannot be
	//! compared with accuracies from Islam & Sadiq & Qureshi.
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByIslamSadiqQureshi(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of polynomial approximation of time period 1620-2013 for DeltaT by M. Khalid, Mariam Sultana and Faheem Zaidi (2014).
	//! Source: Delta T: Polynomial Approximation of Time Period 1620-2013
	//! Journal of Astrophysics, Vol. 2014, Article ID 480964
	//! https://doi.org/10.1155/2014/480964
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds
	double getDeltaTByKhalidSultanaZaidi(const double jDay);

	//! Get Delta-T estimation for a given date.
	//! Implementation of a spline approximation for time period -720-2019.0 for DeltaT by Stephenson, Morrison and Hohenkerk (2016).
	//! Source: Measurement of the Earth's rotation: 720 BC to AD 2015, published in 2016 in the Royal Society's
	//! Proceedings A 472, and made freely available via Open Access, by Stephenson, F.R., Morrison, L.V. and
	//! Hohenkerk, C.Y..
	//! https://doi.org/10.1098/rspa.2016.0404
	//! Addendum 2020 to "Measurement of the Earth's Rotation: 720 BC to AD 2015", published in 2021 February
	//! in the Royal Society's Proceedings A 478, by Morrison, L. V., Stephenson, F.R., Hohenkerk, C.Y. and
	//! M. Zawilski, M..
	//! https://doi.org/10.1098/rspa.2020.0776
	//! @param jDay the date and time expressed as a Julian day
	//! @return Delta-T in seconds. For times outside the limits, return result from the fitting parabola.
	double getDeltaTByStephensonMorrisonHohenkerk2016(const double jDay);

	//! Get Secular Acceleration estimation for a given year.
	//! Method described is here: http://eclipse.gsfc.nasa.gov/SEcat5/secular.html
	//! For adapting from -26 to -25.858, use -0.91072 * (-25.858 + 26.0) = -0.12932224
	//! For adapting from -26 to -23.895, use -0.91072 * (-23.895 + 26.0) = -1.9170656
	//! @param jDay the JD
	//! @param ndot value of n-dot (secular acceleration of the Moon) which should be used in the lunar ephemeris instead of the default values.
	//! @param useDE4xx true if function should adapt calculation of the secular acceleration of the Moon to the DE43x/DE44x ephemerides
	//! @return SecularAcceleration in seconds
	//! @note n-dot for secular acceleration of the Moon in ELP2000-82B is -23.8946 "/cy/cy and for DE43x/DE44x is -25.8 "/cy/cy
	double getMoonSecularAcceleration(const double jDay, const double ndot, const bool useDE4xx);

	//! Get the standard error (sigma) for the value of DeltaT
	//! @param jDay the JD
	//! @return sigma in seconds
	double getDeltaTStandardError(const double jDay);

	//! Get value of the Moon fluctuation
	//! Source: The Rotation of the Earth, and the Secular Accelerations of the Sun, Moon and Planets
	//! Spencer Jones, H.
	//! Monthly Notices of the Royal Astronomical Society, 99 (1939), 541-558
	//! 1939MNRAS..99..541S [http://adsabs.harvard.edu/abs/1939MNRAS..99..541S]
	//! @param jDay the JD
	//! @return fluctuation in seconds
	double getMoonFluctuation(const double jDay);

	//! Sign function from http://stackoverflow.com/questions/1903954/is-there-a-standard-sign-function-signum-sgn-in-c-c
	template <typename T> int sign(T val)
	{
		return (T(0) < val) - (val < T(0));
	}
	
	//! Compute cosines and sines around a circle which is split in "slices" parts.
	//! Values are stored in the global static array cos_sin_theta.
	//! Used for the sin/cos values along a latitude circle, equator, etc. for a spherical mesh.
	//! @param slices number of partitions (elsewhere called "segments") for the circle
	float *ComputeCosSinTheta(const unsigned int slices);
	
	//! Compute cosines and sines around a half-circle which is split in "segments" parts.
	//! Values are stored in the global static array cos_sin_rho.
	//! Used for the sin/cos values along a meridian for a spherical mesh.
	//! @param segments number of partitions (elsewhere called "stacks") for the half-circle
	float *ComputeCosSinRho(const unsigned int segments);
	
	//! Compute cosines and sines around part of a circle (from top to bottom) which is split in "segments" parts.
	//! Values are stored in the global static array cos_sin_rho.
	//! Used for the sin/cos values along a meridian.
	//! This allows leaving away pole caps. The array now contains values for the region minAngle+segments*phi
	//! @param dRho a difference angle between the stops
	//! @param segments number of segments
	//! @param minAngle start angle inside the half-circle. maxAngle=minAngle+segments*phi
	float* ComputeCosSinRhoZone(const float dRho, const unsigned int segments, const float minAngle);

	//! Calculate fixed days (R.D.) from Gregorian date (proleptic Gregorian calendar)
	//! @param year
	//! @param month
	//! @param day
	//! @return days from Rata Die
	int getFixedFromGregorian(const int year, const int month, const int day);

	//! Comparison two string versions and return a result in range -1,0,1
	//! The versions are compared part by part as numbers, with any number of parts.
	//! A missing part counts as 0, so "26.3" is equal to "26.3.0".
	//! @param v1 string for version 1
	//! @param v2 string for version 2
	//! @return result (-1: v1<v2; 0: v1==v2; 1: v1>v2)
	int compareVersions(const QString v1, const QString v2);

	//! Uncompress gzip or zlib compressed data.
	QByteArray uncompress(const QByteArray& data);

	//! Uncompress (gzip/zlib) data from this QIODevice, which must be open and readable.
	//! @param device The device to read from, must already be opened with an OpenMode supporting reading
	//! @param maxBytes The max. amount of bytes to read from the device, or -1 to read until EOF.  Note that it
	//! always stops when inflate() returns Z_STREAM_END. Positive values can be used for interleaving compressed data
	//! with other data.
	QByteArray uncompress(QIODevice &device, qint64 maxBytes=-1);

	//! Reads data written by a QDataStream (version Qt_4_6 or later, with its default settings) directly from memory.
	//! This is much faster than QDataStream for many small values. Values after the end of the data are 0 or empty.
	class DataReader
	{
	public:
		explicit DataReader(const QByteArray& adata) : data(adata), pos(data.constData()), end(pos+data.size()) {}
		bool atEnd() const { return pos==end; }
		//! False once a value was incomplete or invalid.
		bool isOk() const { return ok; }

		DataReader& operator>>(quint32& value) { value = read<quint32>(); return *this; }
		DataReader& operator>>(qint32& value) { value = read<qint32>(); return *this; }
		DataReader& operator>>(bool& value) { value = read<qint8>()!=0; return *this; }
		DataReader& operator>>(QChar& value) { value = QChar(read<quint16>()); return *this; }
		//! QDataStream writes a float as a double.
		DataReader& operator>>(float& value) { value = static_cast<float>(read<double>()); return *this; }
		DataReader& operator>>(QString& value)
		{
			const quint32 size = read<quint32>(); // in bytes, 0xffffffff for a null string
			value = size==0xffffffff ? QString() : QStringLiteral("");
			if (size==0 || size==0xffffffff)
				return *this;
			if (size%2!=0 || size > static_cast<quint64>(end-pos))
			{
				ok = false;
				pos = end;
				return *this;
			}
			value.resize(static_cast<int>(size/2));
			qFromBigEndian<quint16>(pos, value.size(), value.data());
			pos += size;
			return *this;
		}

	private:
		template<class T> T read()
		{
			if (end-pos < static_cast<qptrdiff>(sizeof(T)))
			{
				ok = false;
				pos = end;
				return T();
			}
			const T value = qFromBigEndian<T>(pos);
			pos += sizeof(T);
			return value;
		}
		const QByteArray data;
		const char* pos;
		const char* const end;
		bool ok = true;
	};

	//! Greatest Common Divisor (Euclid's algorithm)
	//! @param a first number
	//! @param b second number
	//! @return Greatest Common Divisor
	int gcd(int a, int b);

	//! Least Common Multiple
	//! @param a first number
	//! @param b second number
	//! @return Least Common Multiple
	int lcm(int a, int b);

	//! Given regularly spaced steps x1, x2, x3 and curve values y1, y2, y3,
	//! calculate an intermediate value of the 3 arguments for the given interpolation point n.
	//! @param n Interpolation factor: steps from x2
	//! @param y1 Argument 1
	//! @param y2 Argument 2
	//! @param y3 Argument 3
	//! @return interpolation value
	template<class T> T interpolate3(T n, T y1, T y2, T y3)
	{
		// See "Astronomical Algorithms" by J. Meeus

		// Equation 3.2
		T a = y2-y1;
		T b = y3-y2;
		T c = b-a;

		// Equation 3.3
		return y2 + n * 0.5f * (a + b + n * c);
	}

	//! Given regularly spaced steps x1, x2, x3, x4, x5 and curve values y1, y2, y3, y4, y5,
	//! calculate an intermediate value of the 5 arguments for the given interpolation point n.
	//! @param n Interpolation factor: steps from x3
	//! @param y1 Argument 1
	//! @param y2 Argument 2
	//! @param y3 Argument 3
	//! @param y4 Argument 4
	//! @param y5 Argument 5
	//! @return interpolation value
	template<class T> T interpolate5(T n, T y1, T y2, T y3, T y4, T y5)
	{
		// See "Astronomical Algorithms" by J. Meeus
		// Eq. 3.8
		T A=y2-y1; T B=y3-y2; T C=y4-y3; T D=y5-y4;
		T E=B-A; T F=C-B; T G=D-C;
		T H=F-E; T J=G-F;
		T K=J-H;

		return (((K*(1.0/24.0)*n + (H+J)/12.0)*n  + (F*0.5-K/24.0))*n + ((B+C)*0.5 - (H+J)/12.0))*n +y3;
	}

	//! Interval test. This checks whether @p value is within [@p low, @p high]
	template <typename T> bool isWithin(const T& value, const T& low, const T& high)
	{
		return !(value < low) && !(high < value);
	}

	template <class Arg1, class Arg2, class Result>
	struct binary_function
	{
		typedef Arg1 first_argument_type;
		typedef Arg2 second_argument_type;
		typedef Result result_type;
	};

	//! Convert otherwise unspeakable (usually) Greek characters from star labels (Bayer, Struve, ...) into speech compatible output.
	//! When preparing speech output, just apply this as filter.
	QString narrateGreekChars(const QString &input);

#ifdef _MSC_BUILD
	inline double trunc(double x)
	{
		return (x < 0 ? std::ceil(x) : std::floor(x));
	}
	inline float trunc(float x)
	{
		return (x < 0 ? std::ceil(x) : std::floor(x));
	}
#else
	inline double trunc(double x) { return ::trunc(x); }
	inline float trunc(float x) { return ::trunc(x); }
#endif
	template<typename T, template<typename> typename Container>
	void removeDuplicates(Container<T>& data)
	{
		using namespace std;
		std::set<T> set;
		for(auto it = begin(data); it != end(data); )
		{
			if(set.find(*it) == set.end())
			{
				set.insert(*it);
				++it;
			}
			else
			{
				it = data.erase(it);
			}
		}
	}

	//! Greek letters and strings
	const QHash<QString, QString> greekLetters = {
		{"alpha",   QString(QChar(0x03B1))},
		{"beta",    QString(QChar(0x03B2))},
		{"beta",    QString(QChar(0x03B2))},
		{"gamma",   QString(QChar(0x03B3))},
		{"delta",   QString(QChar(0x03B4))},
		{"epsilon", QString(QChar(0x03B5))},

		{"zeta",    QString(QChar(0x03B6))},
		{"eta",     QString(QChar(0x03B7))},
		{"theta",   QString(QChar(0x03B8))},
		{"iota",    QString(QChar(0x03B9))},
		{"kappa",   QString(QChar(0x03BA))},

		{"lambda",  QString(QChar(0x03BB))},
		{"mu",      QString(QChar(0x03BC))},
		{"nu",      QString(QChar(0x03BD))},
		{"xi",      QString(QChar(0x03BE))},
		{"omicron", QString(QChar(0x03BF))},

		{"pi",      QString(QChar(0x03C0))},
		{"rho",     QString(QChar(0x03C1))},
		{"sigma",   QString(QChar(0x03C3))}, // second lower-case sigma shouldn't affect anything
		{"tau",     QString(QChar(0x03C4))},
		{"upsilon", QString(QChar(0x03C5))},

		{"phi",     QString(QChar(0x03C6))},
		{"chi",     QString(QChar(0x03C7))},
		{"psi",     QString(QChar(0x03C8))},
		{"omega",   QString(QChar(0x03C9))} };
	//! Replaces all occurrences of substrings describing Greek letters (i.e. "alpha", "beta", ...)
	//! with the actual Greek unicode characters.
	QString substituteGreek(const QString& keyString);
	//! Returns the Greek unicode character for the specified letter string (i.e. "alpha", "beta", ...)
	QString getGreekLetterByName(const QString& potentialGreekLetterName);
	//! Returns the Greek unicode character for a Latin or abbreviated Bayer letter name
	//! (i.e. "alpha", "alf", "alf1" -> "α", "α1").
	QString getGreekCharByName(const QString& potentialLatinLetterName);
	//! Replaces the leading Latin or abbreviated Bayer letter token with the actual
	//! Greek character (e.g. "alf Lup" -> "α Lup").
	QString substituteGreekReverse(const QString& keyString);
	//! Removes zero padding from the leading designation index (e.g. "alf01 And" -> "alf1 And",
	//! "b04 Hya" -> "b4 Hya"), so that zero-padded catalog spellings can be matched.
	QString unpadDesignationIndex(const QString& keyString);

	//! Returns true for Greek letters (upper and lower case) as used in Bayer designations.
	bool isGreekLetterChar(QChar c);

	//! A parsed stellar designation query such as "α CMa", "alf Lup" or "22 And".
	//! Built once per search so that matching many designations does not repeat
	//! the tokenization and Greek-letter conversion for every entry.
	struct DesignationQuery
	{
		explicit DesignationQuery(const QString& query);
		bool hasDesignationAndConstellation() const { return tokens.size() >= 2; }
		QString queryText;      //!< the query as typed, trimmed
		QStringList tokens;     //!< whitespace-separated query tokens
		QStringList greekForms; //!< tokens with Greek-letter names converted to Greek characters
	};

	//! Decide whether a scientific designation (name.fab or GCVS Bayer style)
	//! matches the query. The designation and constellation are separate tokens:
	//! a query only matches once it provides the complete designation token(s),
	//! a whitespace separator and at least the start of the constellation
	//! abbreviation ("α CMa", "alp Ori", "22 And", "82G Eri", "82 G. Eri").
	//! Queries such as "α", "alp", "22" or "82 G" do not match designations.
	bool designationMatchesQuery(const QString& name, const DesignationQuery& query);

	//! Like designationMatchesQuery(), but returns a relevance score instead of
	//! a boolean: -1 for no match, higher is better. A complete designation with
	//! the full constellation scores far above a constellation-prefix match, and
	//! exact letter case (Latin Bayer letters are case sensitive: "a Car" and
	//! "A Car" are different stars) and an explicitly given index add bonuses.
	//! Use it to order matches deterministically before truncating a result list.
	int designationMatchScore(const QString& name, const DesignationQuery& query);

	//! Score for an exact designation lookup: like designationMatchScore(), but
	//! the query must be complete, including the full constellation abbreviation
	//! and the component suffix if the designation has one. An omitted Bayer
	//! index still matches the indexed variants ("α Cen" matches "α1 Cen"), so
	//! callers resolving a single object should pick the highest score and break
	//! ties by name. Returns -1 if the designation does not match exactly.
	int designationExactMatchScore(const QString& name, const DesignationQuery& query);

	//! The constellation abbreviation of a designation or of a query, case folded
	//! ("α1 Cen" and "alf_cen" give "cen", "γ And B" gives "and"), or an empty string
	//! if the text has none. A designation and a query which match in
	//! designationExactMatchScore() have the same key, so a caller can score only
	//! the designations which have the key of the query.
	QString designationConstellationKey(const QString& text);

	//! @brief Computes the area of intersection of two circles with given parameters
	//!
	//! @param R1 radius of the second circle
	//! @param R2 radius of the second circle
	//! @param d distance between centers of the circles
	double circlesIntersectionArea(double R1, double R2, double d);

	//! @brief Compute solid angle of the Sun visible taking into account eclipsing by the (assumed spherical) Moon
	double visibleSolidAngleOfSun(double sunAngularRadius, double moonAngularRadius, double angleBetweenSunAndMoon);

	//! @brief Compute percentage of the Sun visible taking into account eclipsing by the (assumed spherical) Moon
	double sunVisibilityDueToMoon(double sunAngularRadius, double moonAngularRadius, double angleBetweenSunAndMoon);

	//! @brief Find the moments when an object returns to a given direction in the observer's sky.
	//!
	//! The search works in the observer's hour angle/declination frame. This frame is a fixed rotation of the
	//! horizontal frame, so the same direction there means the same azimuth and altitude.
	//! The hour angle changes steadily with time, so in each diurnal cycle there is exactly one moment
	//! when the object's hour angle equals that of the target. This moment is solved for, and kept
	//! if the object is then within @p tolerance of the target direction.
	//! @param directionAt function returning the object's direction at a JD as a unit vector in the hour angle/declination
	//!        frame (see StelObject::getSiderealPosApparent())
	//! @param target the target direction, as a unit vector in the same frame
	//! @param startJD start of the search interval (JD)
	//! @param endJD end of the search interval (JD)
	//! @param tolerance largest accepted angular distance from the target direction (radians)
	//! @return the matching JDs, in increasing order
	//! @note The length of the object's diurnal cycle is measured at @p startJD, so this works for any
	//!       observer's planet, including those with retrograde rotation.
	QList<double> findSameSkyPosition(const std::function<Vec3d(double)>& directionAt, const Vec3d& target,
					  double startJD, double endJD, double tolerance);

	//! Scan a function for its local minima, as the first stage of locating them precisely.
	//! The function is sampled at a constant @p step, and each sample at which it stops decreasing is returned:
	//! the local minimum then lies within the two steps before that sample.
	//! @param f the function to scan, e.g. the angular distance between two objects at a JD
	//! @param startJD start of the scan (JD)
	//! @param stopJD end of the scan (JD)
	//! @param step time between samples (days). Minima less than about two steps apart can be missed.
	//! @return the JDs of the samples that follow each local minimum, in increasing order
	QList<double> findSamplesAfterLocalMinima(const std::function<double(double)>& f, double startJD, double stopJD, double step);
}

#endif // STELUTILS_HPP
