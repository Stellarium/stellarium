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

#include "StelUtils.hpp"
#include "VecMath.hpp"
#include "StelLocaleMgr.hpp"
#include "StelVersion.hpp"
#include <QBuffer>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QFile>
#include <QDebug>
#include <QLocale>
#include <QTimeZone>
#include <QRegularExpression>
#include <QProcess>
#include <QSysInfo>
#include <QJsonValue>
#include <cmath> // std::fmod
#include <limits>
#include <zlib.h>
#include <erfa.h>		// (SS) 2025-11-27 Needed to allow call to eraDat() function
#include <erfam.h>		// (SS) 2025-11-27 Needed to allow call to eraDat() function
#include <de440.hpp>	// (SS) 2025-11-27 Needed to allow call to getDe440Coor() function in StelUtils::getDeltaTJPLHorizons()
#include "StelApp.hpp"	// (SS) 2026-09-13 Needed to allow call to StelApp::getInstance().getFlagExtraPrecision()
#include <atomic>		// (SS) 2026-09-30 Needed to fix somme errors related to flagExtraPrecsion during unit tests
#include <array>		// (SS) 2026-11-03 Added for std::array in the revised version of the JPL Horizons algorithm for DeltaT
#include <cstddef>		// (SS) 2026-11-03 Added for std::size_t in the revised version of the JPL Horizons algorithm for DeltaT

#ifdef CYGWIN
#include <malloc.h>
#endif

#if defined Q_OS_FREEBSD || defined Q_OS_OPENBSD || defined Q_OS_NETBSD || defined Q_OS_HAIKU || defined Q_OS_SOLARIS
#include <sys/utsname.h>
#endif

namespace
{
double sqr(double x) { return x*x; }

// (SS) 2026-09-30 Needed to fix somme errors related to flagExtraPrecsion during unit tests
std::atomic<bool> flagExtraPrecisionUtils{false};
}

namespace StelUtils
{

// (SS) 2026-09-30 Needed to fix somme errors related to flagExtraPrecsion during unit tests
void setExtraPrecision(bool b)
{
	flagExtraPrecisionUtils = b;
}
bool getExtraPrecision()
{
	return flagExtraPrecisionUtils;
}

// (SS) 2026-09-30 No longer calls StelApp::getInstance(), which asserts in unit tests.
inline bool extraPrecision()
{
	return getExtraPrecision();
}

//! Return the full name of stellarium, e.g. "Stellarium 23.1"
QString getApplicationName()
{
	return QString("Stellarium %1").arg(STELLARIUM_BUIDING_VERSION);
}

//! Return the version of stellarium, e.g. "23.1.0"
QString getApplicationVersion()
{
	if (STELLARIUM_HAS_REVISION)
		return QString("%1-%2 [%3]").arg(PACKAGE_VERSION, GIT_REVISION, GIT_BRANCH);
	return QString(PACKAGE_VERSION);
}

//! Return whether the version of stellarium contains a revision id
bool isApplicationVersionDetailed()
{
	return STELLARIUM_HAS_REVISION;
}

//! Return the public version of stellarium, e.g. "23.1"
QString getApplicationPublicVersion()
{
	return QString(STELLARIUM_PUBLIC_VERSION);
}

//! Return the series of stellarium, e.g. "23.0"
QString getApplicationSeries()
{
	return QString(STELLARIUM_SERIES);
}

QString getUserAgentString()
{
	// Set user agent as "Stellarium/$version$ ($operating system$; $CPU architecture$)"
	return QString("Stellarium/%1 (%2; %3)").arg(StelUtils::getApplicationPublicVersion(), StelUtils::getOperatingSystemInfo(), QSysInfo::currentCpuArchitecture());
}

QString getOperatingSystemInfo()
{
	QString OS = QSysInfo::prettyProductName();

	#if defined Q_OS_FREEBSD || defined Q_OS_OPENBSD || defined Q_OS_NETBSD || defined Q_OS_SOLARIS
	struct utsname buff;
	if (uname(&buff) != -1)
		OS = QString("%1 %2").arg(buff.sysname, buff.release);
	#endif

	#ifdef Q_OS_HAIKU
	struct utsname buff;
	if (uname(&buff) != -1)
	{
		QString revision = QString("%1").arg(buff.version).split(" ").first();
		OS = QString("%1 %2 (%3)").arg(buff.sysname, buff.release, revision);
	}
	#endif

	if (OS.isEmpty() || OS==QStringLiteral("unknown"))
		OS = "Unknown operating system";

	return OS;
}

QString getAddressingMode()
{
	QString mode("32-bit");
	#if defined(__LP64__) || defined(_WIN64)
	mode = "64-bit";
	#endif
	return mode;
}

double hmsStrToHours(const QString& s)
{
	static const QRegularExpression reg("(\\d+)h(\\d+)m(\\d+)s");
	QRegularExpressionMatch match=reg.match(s);
	if (!match.hasMatch())
		return 0.;
	uint hrs = match.captured(1).toUInt();
	uint min = match.captured(2).toUInt();
	int sec  = match.captured(3).toInt();

	return hmsToHours(hrs, min, sec);
}

/*************************************************************************
 Convert a real duration in days to DHMS formatted string
*************************************************************************/
QString daysFloatToDHMS(float days)
{
	float remain = days;

	int d = static_cast<int> (remain); remain -= d;
	remain *= 24.0f;
	int h = static_cast<int> (remain); remain -= h;
	remain *= 60.0f;
	int m = static_cast<int> (remain); remain -= m;
	remain *= 60.0f;

	auto r = QString("%1%2 %3%4 %5%6 %7%8")
	                .arg(d)		.arg(qc_("d", "duration"))
	                .arg(h)		.arg(qc_("h", "duration"))
	                .arg(m)		.arg(qc_("m", "duration"))
	                .arg(remain)	.arg(qc_("s", "duration"));

	return r;
}

QString daysFloatToDHMSnarration(float days)
{
	float remain = days;

	int d = static_cast<int> (remain); remain -= d;
	remain *= 24.0f;
	int h = static_cast<int> (remain); remain -= h;
	remain *= 60.0f;
	int m = static_cast<int> (remain); remain -= m;
	remain *= 60.0f;

	auto r = QString("%1 %2 %3 %4 %5 %6 %7 %8 %9").arg(
			QString::number(d),        qc_("days", "duration"),
			QString::number(h),        qc_("hours", "duration"),
			QString::number(m),        qc_("minutes", "duration"), qc_("and", "object narration"),
			narrateDecimal(remain, 0), qc_("seconds", "duration"));

	return r;
}

/*************************************************************************
 Convert an angle in radian to hms
*************************************************************************/
void radToHms(double angle, unsigned int& h, unsigned int& m, double& s)
{
	angle = std::fmod(angle,2.0*M_PI);
	if (angle < 0.0) angle += 2.0*M_PI; // range: [0..2.0*M_PI)

	angle *= 12./M_PI;

	h = static_cast<unsigned int>(angle);
	m = static_cast<unsigned int>((angle-h)*60);
	s = qAbs((angle-h)*3600.-60.*m);
}

/*************************************************************************
 Convert an angle in radian to dms
*************************************************************************/
void radToDms(double angle, bool& sign, unsigned int& d, unsigned int& m, double& s, int precision)
{
	angle = std::fmod(angle,2.0*M_PI);
	sign=true;
	if (angle<0)
	{
		angle *= -1;
		sign = false;
	}
	angle *= M_180_PI;

	if (precision >= 0)
	{
		// Round once at the requested precision and then split, so a carry always reaches
		// the minutes and degrees.
		const qint64 scale = static_cast<qint64>(std::pow(10., precision));
		const qint64 units = std::llround(angle * 3600. * static_cast<double>(scale));
		d = static_cast<unsigned int>(units / (3600 * scale));
		m = static_cast<unsigned int>((units / (60 * scale)) % 60);
		s = static_cast<double>(units % (60 * scale)) / static_cast<double>(scale);
		return;
	}

	d = static_cast<unsigned int>(angle);
	m = static_cast<unsigned int>((angle - d)*60);
	s = (angle-d)*3600-60*m;
	// workaround for rounding numbers
	if (s>59.9)
	{
		s = 0.;
		m += 1;
	}
	if (m==60)
	{
		m = 0;
		d += 1;
	}
}

QString radToDecDegStr(const double angle, const int precision, const bool useD, const bool positive)
{
	const QChar degsign = (useD ? 'd' : QChar(0x00B0));
	double deg = (positive ? fmodpos(angle, 2.0*M_PI) : std::fmod(angle, 2.0*M_PI)) * M_180_PI;

	const bool extra = extraPrecision();
	return QString("%1%2").arg(QString::number(deg, 'f', extra ? 7 : precision), degsign); // (SS) 2026-09-13 Increase precision from 4 to 7
}

QString radToDecDegNarration(const double angle, const int precision, const bool useD, const bool positive)
{
	Q_UNUSED(useD)
	const QString degsign = qc_("degrees", "object narration");
	double deg = (positive ? fmodpos(angle, 2.0*M_PI) : std::fmod(angle, 2.0*M_PI)) * M_180_PI;

	return QString("%1%2").arg(narrateDecimal(deg, precision), degsign);
}

/*************************************************************************
 Convert an angle in radian to a hms formatted string
 If the minute and second part are null are too small, don't print them
*************************************************************************/
QString radToHmsStrAdapt(const double angle)
{
	// Round once to tenths of a second, the most that is shown, and then split, so that
	// 59.96s carries into the minutes instead of being printed as 60.0s.
	const qint64 tenths = std::llround(fmodpos(angle, 2.0*M_PI) * 12. / M_PI * 36000.) % (24 * 36000);
	const qint64 h = tenths / 36000;
	const qint64 m = (tenths / 600) % 60;
	const qint64 s10 = tenths % 600;
	QString buf;
	QTextStream ts(&buf);
	ts << h << 'h';
	if (s10 % 10 != 0)
	{
		ts << m << 'm';
		ts.setRealNumberNotation(QTextStream::FixedNotation);
		ts.setPadChar('0');
		ts.setFieldWidth(4);
		ts.setRealNumberPrecision(1);
		ts << static_cast<double>(s10) / 10.;
		ts.reset();
		ts << 's';
	}
	else if (s10 != 0)
	{
		ts << m << 'm' << s10 / 10 << 's';
	}
	else if (m != 0)
	{
		ts << m << 'm';
	}
	return buf;
}

/*************************************************************************
 Convert an angle in radian to a hms formatted string
 If decimal is true,  output should be like this: "  16h29m55.3s"
 If decimal is true,  output should be like this: "  16h20m00.4s"
 If decimal is false, output should be like this: "   0h26m5s"
*************************************************************************/
QString radToHmsStr(const double angle, const bool decimal)
{
	unsigned int h,m;
	double s;
	StelUtils::radToHms(angle, h, m, s);
	int width, precision;
	QString carry;
	if (decimal)
	{
		const bool extra = extraPrecision();
		width=5;
		precision = extra ? 6 : 2; // (SS) 2026-09-13 Increase precision from 2 to 6
		carry="60.00";
	}
	else
	{
		width=4;
		precision=1;
		carry="60.0";
	}

	// handle carry case (when seconds are rounded up)
	if (QString("%1").arg(s, 0, 'f', precision) == carry)
	{
		s=0.;
		m+=1;
	}
	if (m==60)
	{
		m=0;
		h+=1;
	}
	if (h==24 && m==0 && s==0.)
		h=0;

	return QString("%1h%2m%3s").arg(h, width).arg(m, 2, 10, QChar('0')).arg(s, 3+precision, 'f', precision, QChar('0'));
}

QString radToHmsNarration(const double angle, const bool decimal)
{
	unsigned int h,m;
	double s;
	StelUtils::radToHms(angle, h, m, s);
	int precision;
	QString carry;
	if (decimal)
	{
		precision=2;
		carry="60.00";
	}
	else
	{
		precision=1;
		carry="60.0";
	}

	// handle carry case (when seconds are rounded up)
	if (QString("%1").arg(s, 0, 'f', precision) == carry)
	{
		s=0.;
		m+=1;
	}
	if (m==60)
	{
		m=0;
		h+=1;
	}
	if (h==24 && m==0 && s==0.)
		h=0;

	const QString hours=qc_("hours", "object narration");
	const QString minutes=qc_("minutes", "object narration");
	const QString andStr=qc_("and", "object narration");
	const QString seconds=qc_("seconds", "object narration");

	return QString("%1 %2, %3 %4, %5 %6 %7").arg(QString::number(h), hours, QString::number(m), minutes, andStr, narrateDecimal(s, 1), seconds);
}

/*************************************************************************
 Convert an angle in radian to a dms formatted string
 If the minute and second part are null are too small, don't print them
*************************************************************************/
QString radToDmsStrAdapt(const double angle, const bool useD)
{
	const QChar degsign = (useD ? 'd' : QChar(0x00B0));
	bool sign;
	unsigned int d,m;
	double s;
	// Round to hundredths of an arcsecond, the most that is shown, before splitting.
	// Without a precision radToDms moves anything above 59.9" to the next minute.
	StelUtils::radToDms(angle, sign, d, m, s, 2);
	QString str;
	QTextStream os(&str);

	os << (sign?'+':'-') << d << degsign;
	if (qRound(s*100) % 100 != 0)
	{
		#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
		os << m << '\'' << Qt::fixed << qSetRealNumberPrecision(2) << qSetFieldWidth(5) << qSetPadChar('0') << s << qSetFieldWidth(0) << '\"';
		#else
		os << m << '\'' << fixed << qSetRealNumberPrecision(2) << qSetFieldWidth(5) << qSetPadChar('0') << s << qSetFieldWidth(0) << '\"';
		#endif
	}
	else if (static_cast<int>(s)!=0)
	{
		os << m << '\'' << static_cast<int>(s) << '\"';
	}
	else if (m!=0)
	{
		os << m << '\'';
	}
	//qDebug() << "radToDmsStrAdapt(" << angle << ", " << useD << ") = " << str;
	return str;
}

/*************************************************************************
 Convert an angle in radian to a dms formatted string
*************************************************************************/
QString radToDmsStr(const double angle, const bool decimal, const bool useD)
{
	const bool extra    = extraPrecision();
	const int precision = decimal ? extra ? 5 : 1 : 0; // (SS) 2026-09-13 increase precision from 1 : 0 to 5 : 0
	return StelUtils::radToDmsPStr(angle, precision, useD);
}

QString radToDmsNarration(const double angle, const bool decimal, const bool useD)
{
	const int precision = decimal ? 1 : 0;
	return StelUtils::radToDmsPNarration(angle, precision, useD);
}

/*************************************************************************
 Convert an angle in radian to a dms formatted string
*************************************************************************/
QString radToDmsPStr(const double angle, const int precision, const bool useD)
{
	const QChar degsign = (useD ? 'd' : QChar(0x00B0));
	bool sign;
	unsigned int d,m;
	double s;
	// Round at the shown precision, so that e.g. 59.7 seconds at precision 0 carries over instead of showing 60
	StelUtils::radToDms(angle, sign, d, m, s, qMax(precision, 0));
	QString str;
	QTextStream os(&str);
	os << (sign?'+':'-') << d << degsign;

	os << qSetFieldWidth(2) << qSetPadChar('0') << m << qSetFieldWidth(0) << '\'';
	int width = 2;
	if (precision>0)
		width = 3 + precision;
	#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
	os << qSetRealNumberPrecision(precision) << Qt::fixed << qSetFieldWidth(width) << qSetPadChar('0') << s << qSetFieldWidth(0) << '\"';
	#else
	os << qSetRealNumberPrecision(precision) << fixed << qSetFieldWidth(width) << qSetPadChar('0') << s << qSetFieldWidth(0) << '\"';
	#endif
	return str;
}

QString radToDmsPNarration(const double angle, const int precision, const bool useD)
{
	Q_UNUSED(useD)
	const QString degsign = qc_("degrees", "object narration");
	bool sign;
	unsigned int d,m;
	double s;
	StelUtils::radToDms(angle, sign, d, m, s);
	QString str;
	QTextStream os(&str);
	os << (sign ? "" : q_("minus")) << " ";
	if (d>0)
		os << d << " " << degsign << " ";
	if (m>0)
		os << m << " " << qc_("arc minutes", "object narration") << " " << qc_("and", "object narration") << " ";

	int width = (precision>0) ? 3 + precision : 2;
	os << narrateDecimal(s, width) << " " << qc_("arc seconds", "object narration") ;
	return str;
}

void decDegToDms(double angle, bool &sign, unsigned int &d, unsigned int &m, double &s, int precision)
{
	sign = true;
	if (angle<0.)
	{
		sign = false;
		angle *= -1;
	}

	if (precision >= 0)
	{
		// Round once at the requested precision and then split, so the seconds are neither
		// cut off just below a whole value nor left at 60.
		const qint64 scale = static_cast<qint64>(std::pow(10., precision));
		const qint64 units = std::llround(angle * 3600. * static_cast<double>(scale));
		d = static_cast<unsigned int>(units / (3600 * scale));
		m = static_cast<unsigned int>((units / (60 * scale)) % 60);
		s = static_cast<double>(units % (60 * scale)) / static_cast<double>(scale);
		return;
	}

	d = static_cast<unsigned int>(angle);
	m = static_cast<unsigned int>((angle-d)*60);
	s = (angle-d)*3600.-60.*m;

	if (s>59.9)
	{
		s = 0.;
		m += 1;
	}
	if (m==60)
	{
		m = 0;
		d += 1;
	}
}

// Convert an angle in decimal degrees to a dms formatted string
QString decDegToDmsStr(const double angle)
{
	bool sign;
	double s;
	unsigned int d, m;
	// Whole seconds are shown, so round to them before splitting the angle
	decDegToDms(angle, sign, d, m, s, 0);
	return QString("%1%2%3%4\'%5\"").arg(sign?'+':'-').arg(d).arg(QChar(0x00B0)).arg(m,2,10,QLatin1Char('0')).arg(static_cast<unsigned int>(s),2,10,QLatin1Char('0'));
}

// Convert an angle in decimal degrees to a dms formatted string for narration
QString decDegToDmsNarration(const double angle, bool sayPlus)
{
	bool sign;
	double s;
	unsigned int d, m;
	decDegToDms(angle, sign, d, m, s, 0);
	QString res(sign ? (sayPlus ? q_("plus") : "") : q_("minus"));
	if (d>0)
		res.append(QString(" %1 %2,").arg(QString::number(d), q_("degrees")));
	if (m>0)
		res.append(QString(" %1 %2,").arg(QString::number(m), qc_("arc minutes", "object narration")));
	if (d>0 || m>0)
		res.append(" " + q_("and"));
	res.append(QString(" %1 %2. ").arg(QString::number(static_cast<unsigned int>(s)), qc_("arc seconds", "object narration")));
	return res;
}

// Convert latitude in decimal degrees to a dms formatted string.
QString decDegToLatitudeStr(const double latitude, bool dms)
{
	bool sign;
	double s;
	unsigned int d, m;
	decDegToDms(latitude, sign, d, m, s, 0);
	// Important note: we use untranslatable designations for North and South directions,
	//                 because on some languages (e.g. Russian) the name of direction is
	//                 followed the value of latitude.
	// Example: N50.036 = 50.036 с.ш. (Russian; "с.ш." = "n.l." (northern latitude))
	if (dms)
		return QString("%1%2%3%4\'%5\"").arg(sign ? 'N' : 'S').arg(d).arg(QChar(0x00B0)).arg(m,2,10,QLatin1Char('0')).arg(static_cast<unsigned int>(s),2,10,QLatin1Char('0'));
	else
		return QString("%1%2%3").arg(sign ? 'N' : 'S').arg(QString::number(fabs(latitude), 'f', 4), QChar(0x00B0));
}

// Convert latitude in decimal degrees to a narration-formatted (verbose) string.
QString decDegToLatitudeNarration(const double latitude, bool dms)
{
	const QString degreesStr=qc_("degrees", "object narration");
	const QString minutesStr=qc_("minutes", "object narration");
	const QString secondsStr=qc_("seconds", "object narration");
	const QString andStr    =qc_("and"    , "object narration");
	bool sign;
	double s;
	unsigned int d, m;
	decDegToDms(latitude, sign, d, m, s, 0);
	if (dms)
		return QString("%1: %2 %3, %4 %5, %6 %7 %8").arg((sign ? qc_("North", "object narration") : qc_("South", "object narration")), QString::number(d), degreesStr, QString::number(m), minutesStr, andStr, narrateDecimal(round(s), 0), secondsStr);
	else
		return QString("%1: %2 %3").arg((sign ? qc_("North", "object narration") : qc_("South", "object narration")), narrateDecimal(fabs(latitude), 2), qc_("degrees", "object narration"));
}

// default values as for Earth
QString decDegToLongitudeStr(const double longitude, bool eastPositive, bool semiSphere, bool dms)
{
	bool sign;
	double s, longMod = longitude;
	unsigned int d, m;
	QString positive, negative;
	if (eastPositive)
	{
		positive = "E";
		negative = "W";
	}
	else
	{
		longMod = fmodpos(360.-longitude, 360.); // avoid 360.0 for the poles!
		positive = "W";
		negative = "E";
	}
	if (semiSphere)
		longMod = longitude > 180. ? longitude-360. : longitude;
	decDegToDms(longMod, sign, d, m, s, 0);
	// Important note: we use untranslatable designations for East and West directions,
	//                 because on some languages (e.g. Russian) the name of direction is
	//                 followed the value of longitude.
	// Example: E82.136 = 82.136 в.д. (Russian; "в.д." = "e.l." (eastern longitude))
	if (dms)
		return QString("%1%2%3%4\'%5\"").arg(sign ? positive : negative).arg(d).arg(QChar(0x00B0)).arg(m,2,10,QLatin1Char('0')).arg(static_cast<unsigned int>(s),2,10,QLatin1Char('0'));
	else
		return QString("%1%2%3").arg(sign ? positive : negative).arg(QString::number(fabs(longMod), 'f', 4), QChar(0x00B0));
}

QString decDegToLongitudeNarration(const double longitude, bool eastPositive, bool semiSphere, bool dms)
{
	double longMod = longitude;
	const QString degreesStr=qc_("degrees", "object narration");
	const QString minutesStr=qc_("minutes", "object narration");
	const QString secondsStr=qc_("seconds", "object narration");
	const QString andStr    =qc_("and"    , "object narration");
	QString positive, negative;

	if (eastPositive)
	{
		positive = qc_("East", "object narration");
		negative = qc_("West", "object narration");
	}
	else
	{
		longMod = fmodpos(360.-longitude, 360.); // avoid 360.0 for the poles!
		negative = qc_("East", "object narration");
		positive = qc_("West", "object narration");
	}
	if (semiSphere)
		longMod = longitude > 180. ? longitude-360. : longitude;

	bool sign;
	double s;
	unsigned int d, m;
	decDegToDms(longMod, sign, d, m, s, 0);
	if (dms)
		return QString("%1: %2 %3, %4 %5, %6 %7 %8").arg((sign ? positive : negative), QString::number(d), degreesStr, QString::number(m), minutesStr, andStr, QString::number(round(s)), secondsStr);
	else
		return QString("%1: %2 %3").arg((sign ? positive : negative), narrateDecimal(fabs(longMod), 2), degreesStr);
}

// Convert a dms formatted string to an angle in radian
double dmsStrToRad(const QString& s)
{
	static const QRegularExpression reg("([\\+\\-])(\\d+)d(\\d+)'(\\d+)\"");
	QRegularExpressionMatch match=reg.match(s);
	if (!match.hasMatch())
		return 0;
	bool sign = (match.captured(1) == "-");
	int deg   = match.captured(2).toInt();
	uint min  = match.captured(3).toUInt();
	int sec   = match.captured(4).toInt();

	double rad = dmsToRad(qAbs(deg), min, sec);
	if (sign)
		rad *= -1;

	return rad;
}

double getDecAngle(const QString& str)
{
	static const QString reStr("([-+]?)\\s*"                         // [sign]  (1)
				   "(?:"                                 // either
				   "(\\d+(?:\\.\\d+)?)\\s*"              //  fract  (2)
				   "([dhms°º]?)"                         //  [dhms] (3) \u00B0\u00BA
				   "|"                                   // or
				   "(?:(\\d+)\\s*([hHdD°º])\\s*)?"       //  [int degs]   (4) (5)
				   "(?:"                                 //  either
				   "(?:(\\d+)\\s*['mM]\\s*)?"            //   [int mins]  (6)
				   "(\\d+(?:\\.\\d+)?)\\s*[\"sS]"        //   fract secs  (7)
				   "|"                                   //  or
				   "(\\d+(?:\\.\\d+)?)\\s*['mM]"         //   fract mins  (8)
				   ")"                                   //  end
				   ")"                                   // end
				   "\\s*([NSEW]?)"                       // [point] (9)
				  );

	#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
	static const QRegularExpression rex(QRegularExpression::anchoredPattern(reStr), QRegularExpression::CaseInsensitiveOption);
	QRegularExpressionMatch match=rex.match(str);
	if( match.hasMatch() )
	{
		QStringList caps = match.capturedTexts();
	#else
	QRegExp rex(reStr, Qt::CaseInsensitive);
	if( rex.exactMatch(str) )
	{
		QStringList caps = rex.capturedTexts();
	#endif
	#if 0
		qDebug() << "reg exp: ";
		for( int i = 1; i <= rex.captureCount() ; ++i ){
			qDebug() << i << "=\"" << caps.at(i) << "\" ";
		}
	#endif
		double d = 0;
		double m = 0;
		double s = 0;
		ushort hd = caps.at(5).isEmpty() ? 'd' : caps.at(5).toLower().at(0).unicode();
		QString pointStr = caps.at(9).toUpper() + " ";
		if( caps.at(7) != "" )
		{
			// [dh, degs], [m] and s entries at 4, 5, 6, 7
			d = caps.at(4).toDouble();
			m = caps.at(6).toDouble();
			s = caps.at(7).toDouble();
		}
		else if( caps.at(8) != "" )
		{
			// [dh, degs] and m entries at 4, 5, 8
			d = caps.at(4).toDouble();
			m = caps.at(8).toDouble();
		}
		else if( caps.at(2) != "" )
		{
			// some value at 2, dh|m|s at 3
			double x = caps.at(2).toDouble();
			QString sS = caps.at(3) + caps.at(9);
			switch( sS.length() )
			{
				case 0:
					// degrees, no point
					hd = 'd';
					break;
				case 1:
					// NnSEeWw is point for degrees, "dhms°..." distinguish dhms
					if( QString("NnSEeWw").contains(sS.at(0)) )
					{
						pointStr = sS.toUpper();
						hd = 'd';
					}
					else
						hd = sS.toLower().at(0).unicode();
					break;
				case 2:
					// hdms selected by 1st char, NSEW by 2nd
					hd = sS.at(0).toLower().unicode();
					pointStr = sS.right(1).toUpper();
					break;
			}
			switch( hd )
			{
				case 'h':
				case 'd':
				case 0x00B0:
				case 0x00BA:
					d = x;
					break;
				case 'm':
				case '\'':
					m = x;
					break;
				case 's':
				case '"':
					s = x;
					break;
				default:
					qDebug() << "internal error, hd = " << hd;
			}
		}
		else
		{
			qDebug() << "getDecAngle failed to parse angle string: " << str;
			return -0.0;
		}

		// General sign handling: group 1 or overruled by point
		int sgn = caps.at(1) == "-" ? -1 : 1;
		bool isNS = false;
		switch( pointStr.at(0).unicode() )
		{
			case 'N':
				sgn = 1;
				isNS = 1;
				break;
			case 'S':
				sgn = -1;
				isNS = 1;
				break;
			case 'E':
				sgn = 1;
				break;
			case 'W':
				sgn = -1;
				break;
			default:  // OK, there is no NSEW.
				break;
		}

		int h2d = 1;
		if( hd == 'h' )
		{
			// Sanity check - h and N/S not accepted together
			if( isNS  )
			{
				qDebug() << "getDecAngle does not accept ...H...N/S: " << str;
				return -0.0;
			}
			h2d = 15;
		}
		double deg = (d + (m/60) + (s/3600))*h2d*sgn;
		return deg * 2 * M_PI / 360.;
	}

	qDebug() << "getDecAngle failed to parse angle string: " << str;
	return -0.0;
}

bool naturalLessThan(const QString& a, const QString& b)
{
	// Indices are int (not qsizetype) so QString::operator[] resolves
	// unambiguously on Qt 5.12 + MSVC x64 — where qsizetype is long long but
	// operator[] is only overloaded for int/uint, causing C2593 'operator ['
	// is ambiguous. Catalog designations are short, so int range is enough.
	int ia = 0, ib = 0;
	while (ia < a.size() && ib < b.size())
	{
		if (a[ia].isDigit() && b[ib].isDigit())
		{
			int ja = ia, jb = ib;
			while (ja < a.size() && a[ja].isDigit()) ++ja;
			while (jb < b.size() && b[jb].isDigit()) ++jb;
			const qlonglong numA = a.mid(ia, ja - ia).toLongLong();
			const qlonglong numB = b.mid(ib, jb - ib).toLongLong();
			if (numA != numB)
				return numA < numB;
			ia = ja;
			ib = jb;
		}
		else
		{
			const QChar ca = a[ia].toLower(), cb = b[ib].toLower();
			if (ca != cb)
				return ca < cb;
			++ia; ++ib;
		}
	}
	return a.size() < b.size();
}

int getBiggerPowerOfTwo(int value)
{
	int p=1;
	while (p<value)
		p<<=1;
	return p;
}

// Return the first power of two smaller than or equal to the given value
int getSmallerPowerOfTwo(const int value)
{
	if (value==0) return 1;
	const auto bigger = getBiggerPowerOfTwo(value);
	// Leave exact power of two unchanged
	if (bigger == value) return value;

	return bigger >> 1;
}

/*************************************************************************
 Convert a Qt QDateTime class to Julian Day
*************************************************************************/
QDateTime jdToQDateTime(const double& jd, const Qt::TimeSpec timeSpec)
{
	Q_ASSERT((timeSpec==Qt::UTC) || (timeSpec==Qt::LocalTime));
	int year, month, day, hour, minute, second, millis;
	getDateTimeFromJulianDay(jd, &year, &month, &day, &hour, &minute, &second, &millis);
	QDateTime result(QDate(year, month, day), QTime(hour, minute, second, millis), timeSpec);
	if (!result.isValid())
		qCritical() << "StelUtils::jdToQDateTime(): Invalid QDateTime:" << result;
	Q_ASSERT(result.isValid());
	return result;
}

void getDateFromJulianDay(const double jd, int *yy, int *mm, int *dd)
{
	/*
	 * This algorithm is taken from
	 * "Numerical Recipes in C, 2nd Ed." (1992), pp. 14-15
	 * and converted to integer math.
	 * The electronic version of the book is freely available
	 * at http://www.nr.com/ , under "Obsolete Versions - Older
	 * book and code versions".
	 */

	static const long JD_GREG_CAL = 2299161;
	static const int JB_MAX_WITHOUT_OVERFLOW = 107374182;
	const long julian = static_cast<long>(std::floor(jd + 0.5));

	long ta, tc;

	if (julian >= JD_GREG_CAL)
	{
		long jalpha = (4*(julian - 1867216) - 1) / 146097;
		ta = julian + 1 + jalpha - jalpha / 4;
	}
	else if (julian < 0)
	{
		ta = julian + 36525 * (1 - julian / 36525);
	}
	else
	{
		ta = julian;
	}

	long tb = ta + 1524;
	if (tb <= JB_MAX_WITHOUT_OVERFLOW)
	{
		tc = (tb*20 - 2442) / 7305;
	}
	else
	{
		tc = static_cast<long>((static_cast<unsigned long long>(tb)*20 - 2442) / 7305);
	}
	long td = 365 * tc + tc/4;
	long te = ((tb - td) * 10000)/306001;

	*dd = tb - td - (306001 * te) / 10000;

	*mm = te - 1;
	if (*mm > 12)
	{
		*mm -= 12;
	}
	*yy = tc - 4715;
	if (*mm > 2)
	{
		--(*yy);
	}
	if (julian < 0)
	{
		*yy -= 100 * (1 - julian / 36525);
	}
}

void getTimeFromJulianDay(const double julianDay, int *hour, int *minute, int *second, int *millis, bool *wrapDay)
{
	double frac = julianDay - (std::floor(julianDay));
	double secs = frac * 24.0 * 60.0 * 60.0 + 0.0001; // add constant to fix floating-point truncation error
	int s = int(std::floor(secs));

	*hour = ((s / (60 * 60))+12);
	if (*hour>=24)
	{
		*hour-=24;
		if (*hour>=24)
			qCritical() << "This is wrapping more than a day!";
		Q_ASSERT(*hour < 24);
		if (wrapDay) *wrapDay=true;
	}
	else
		if (wrapDay) *wrapDay=false;
	*minute = (s/(60))%60;
	*second = s % 60;
	if(millis)
	{
		*millis = int(std::floor((secs - std::floor(secs)) * 1000.0));
	}
	//qDebug() << "getTimeFromJulianDay:" << QString::number(frac, 'f', 18) << QString::number(secs, 'f', 5) << "~" << s << *hour << *minute << *second;
}

void getDateTimeFromJulianDay(const double julianDay, int *year, int *month, int *day, int *hour, int *minute, int *second, int *millis)
{
	bool wrapDay;
	getTimeFromJulianDay(julianDay, hour, minute, second, millis, &wrapDay);
	if (wrapDay)
		getDateFromJulianDay(julianDay+0.1, year, month, day);
	else
		getDateFromJulianDay(julianDay, year, month, day);
}

double getHoursFromJulianDay(const double julianDay)
{
	int hr, min, sec, millis;
	getTimeFromJulianDay(julianDay, &hr, &min, &sec, &millis);
	return static_cast<double>(hr)+static_cast<double>(min)/60.+static_cast<double>(sec + millis/1000.)/3600.;
}

QString julianDayToISO8601String(const double jd, bool addMS)
{
	int year, month, day, hour, minute, second, millis=0;
	getDateTimeFromJulianDay(jd, &year, &month, &day, &hour, &minute, &second, addMS ? &millis : Q_NULLPTR );

	QString res = QString("%1-%2-%3T%4:%5:%6")
				 .arg((year >= 0 ? year : -1* year),4,10,QLatin1Char('0'))
				 .arg(month,2,10,QLatin1Char('0'))
				 .arg(day,2,10,QLatin1Char('0'))
				 .arg(hour,2,10,QLatin1Char('0'))
				 .arg(minute,2,10,QLatin1Char('0'))
				 .arg(second,2,10,QLatin1Char('0'));

	if(addMS)
	{
		res.append(QString(".%1").arg(millis,3,10,QLatin1Char('0')));
	}
	if (year < 0)
	{
		res.prepend("-");
	}
	return res;
}

// Format the date per the fmt.
QString localeDateString(const int year, const int month, const int day, const int dayOfWeek, const QString &fmt)
{
	/* we have to handle the year zero, and the years before qdatetime can represent. */
	const QLatin1Char quote('\'');
	QString out;
	int quotestartedat = -1;

	for (int i = 0; i < fmt.length(); i++)
	{
		if (fmt.at(i) == quote)
		{
			if (quotestartedat >= 0)
			{
				if ((quotestartedat+1) == i)
				{
					out += quote;
					quotestartedat = -1;
				}
				else
				{
					quotestartedat = -1;
				}
			}
			else
			{
				quotestartedat = i;
			}
		}
		else if (quotestartedat > 0)
		{
			out += fmt.at(i);
		}
		else if (fmt.at(i) == QLatin1Char('d') ||
				 fmt.at(i) == QLatin1Char('M') ||
				 fmt.at(i) == QLatin1Char('y'))
		{
			int j = i+1;
			while ((j < fmt.length()) && (fmt.at(j) == fmt.at(i)) && (4 >= (j-i+1)))
			{
				j++;
			}

			QString frag = fmt.mid(i,(j-i));

			if (frag == "d")
			{
				out += QString("%1").arg(day);
			}
			else if (frag == "dd")
			{
				out += QString("%1").arg(day, 2, 10, QLatin1Char('0'));
			}
			else if (frag == "ddd")
			{
				out += StelLocaleMgr::shortDayName(dayOfWeek+1);
			}
			else if (frag == "dddd")
			{
				out += StelLocaleMgr::longDayName(dayOfWeek+1);
			}
			else if (frag == "M")
			{
				out += QString("%1").arg(month);
			}
			else if (frag == "MM")
			{
				out += QString("%1").arg(month, 2, 10, QLatin1Char('0'));
			}
			else if (frag == "MMM")
			{
				out += StelLocaleMgr::shortMonthName(month);
			}
			else if (frag == "MMMM")
			{
				out += StelLocaleMgr::longMonthName(month);
			}
			else if (frag == "y")
			{
				out += frag;
			}
			else if (frag == "yy")
			{
				int dispyear = year % 100;
				out += QString("%1").arg(dispyear,2,10,QLatin1Char('0'));
			}
			else if (frag == "yyy")
			{
				// assume greedy: understand yy before y.
				int dispyear = year % 100;
				out += QString("%1").arg(dispyear,2,10,QLatin1Char('0'));
				out += QLatin1Char('y');
			}
			else if (frag == "yyyy")
			{
				int dispyear = abs(year);
				if (year <  0)
				{
					out += QLatin1Char('-');
				}
				out += QString("%1").arg(dispyear,4,10,QLatin1Char('0'));
			}

			i = j-1;
		}
		else
		{
			out += fmt.at(i);
		}
	}

	return out;
}

//! try to get a reasonable locale date string from the system, trying to work around
//! limitations of qdatetime for large dates in the past.  see QDateTime::toString().
QString localeDateString(const int year, const int month, const int day, const int dayOfWeek)
{
	// try the QDateTime first
	QDate test(year, month, day);

	// try to avoid QDate's non-astronomical time here, don't do BCE or year 0.
	#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
	if (year > 0 && test.isValid() && !test.toString(QLocale().dateFormat(QLocale::ShortFormat)).isEmpty())
	{
		return test.toString(QLocale().dateFormat(QLocale::ShortFormat));
	}
	#else
	if (year > 0 && test.isValid() && !test.toString(Qt::DefaultLocaleShortDate).isEmpty())
	{
		return test.toString(Qt::DefaultLocaleShortDate);
	}
	#endif
	else
	{
		return localeDateString(year,month,day,dayOfWeek,QLocale().dateFormat(QLocale::ShortFormat));
	}
}

QString localeDiscoveryDateString(const QString& discovery)
{
	QString ddate = discovery; // YYYY
	QStringList date = discovery.split("-");
	if (date.count()==3) // YYYY-MM-DD
		ddate = QString("%1 %2 %3").arg(QString::number(date.at(2).toInt()), StelLocaleMgr::longGenitiveMonthName(date.at(1).toInt()), date.at(0));
	if (date.count()==2) // YYYY-MM
		ddate = QString("%1 %2").arg(StelLocaleMgr::longMonthName(date.at(1).toInt()), date.at(0));

	return ddate;
}

int getDayOfWeek(int year, int month, int day)
{
	double JD;
	getJDFromDate(&JD, year, month, day, 0, 0, 0);
	return getDayOfWeek(JD);
}

//! use QDateTime to get a Julian Date from the system's current time.
//! this is an acceptable use of QDateTime because the system's current
//! time is more than likely always going to be expressible by QDateTime.
double getJDFromSystem()
{
	return qDateTimeToJd(QDateTime::currentDateTimeUtc());
}

double getJDFromBesselianEpoch(const double epoch)
{
	return 2400000.5 + (15019.81352 + (epoch - 1900.0) * 365.242198781);
}

double getJDFromJulianEpoch(const double epoch)
{
	return 2451545.0 + (epoch - 2000.0) * 365.25;
}

double qTimeToJDFraction(const QTime& time)
{
	return static_cast<double>(1./(24*60*60*1000)*QTime(0, 0, 0, 0).msecsTo(time))-0.5;
}

QTime jdFractionToQTime(const double jd)
{
	double decHours = std::fmod(jd+0.5, 1.0) * 24.;
	int hours =int(std::floor(decHours));
	double decMins = (decHours-hours)*60.;
	int mins = int(std::floor(decMins));
	double decSec = (decMins-mins)*60.;
	int sec = int(std::floor(decSec));
	double decMsec = (decSec-sec)*1000.;
	int ms=int(std::round(decMsec));

	if (ms>=1000){
		ms-=1000;
		sec+=1;
	}
	if (sec>=60){
		sec-=60;
		mins+=1;
	}
	if (mins>=60){
		mins-=60;
		hours+=1;
	}
	if (hours >= 24)
		qWarning() << "Hours exceed a full day!" << hours;
	hours %= 24;

	QTime tm=QTime(hours, mins, sec, ms);
	if (!tm.isValid())
		qWarning() << "Invalid QTime:" << hours << "/" << mins << "/" << sec << "/" << ms << "-->" << tm;
	Q_ASSERT(tm.isValid());
	return tm;
}

// UTC !
bool getJDFromDate(double* newjd, const int y, const int m, const int d, const int h, const int min, const float s)
{
	static const long IGREG2 = 15+31L*(10+12L*1582);
	double deltaTime = (h / 24.0) + (min / (24.0*60.0)) + (static_cast<double>(s) / (24.0 * 60.0 * 60.0)) - 0.5;
	QDate test((y <= 0 ? y-1 : y), m, d);
	// if QDate will oblige, do so.
	// added hook for Julian calendar, because it has been removed from Qt5 --AW
	if ( test.isValid() && y>1582)
	{
		double qdjd = static_cast<double>(test.toJulianDay());
		qdjd += deltaTime;
		*newjd = qdjd;
		return true;
	}
	else
	{
		/*
		 * Algorithm taken from "Numerical Recipes in C, 2nd Ed." (1992), pp. 11-12
		 */
		long jy, jm;

		jy = y;
		if (m > 2)
		{
			jm = m + 1;
		}
		else
		{
			--jy;
			jm = m + 13;
		}

		long laa = 1461 * jy / 4;
		if (jy < 0 && jy % 4)
		{
			--laa;
		}
		long lbb = 306001 * jm / 10000;
		long ljul = laa + lbb + d + 1720995L;

		if (d + 31L*(m + 12L * y) >= IGREG2)
		{
			long lcc = jy/100;
			if (jy < 0 && jy % 100)
			{
				--lcc;
			}
			long lee = lcc/4;
			if (lcc < 0 && lcc % 4)
			{
				--lee;
			}
			ljul += 2 - lcc + lee;
		}
		double jd = static_cast<double>(ljul);
		jd += deltaTime;
		*newjd = jd;
		return true;
	}
}

double getJDFromDate_alg2(const int y, const int m, const int d, const int h, const int min, const int s)
{
	double extra = (100.0* y) + m - 190002.5;
	double rjd = 367.0 * y;
	rjd -= std::floor(7.0*(y+std::floor((m+9.0)/12.0))/4.0);
	rjd += std::floor(275.0*m/9.0) ;
	rjd += d;
	rjd += (h + (min + s/60.0)/60.)/24.0;
	rjd += 1721013.5;
	rjd -= 0.5*extra/std::fabs(extra);
	rjd += 0.5;
	return rjd;
}

int numberOfDaysInMonthInYear(const int month, const int year)
{
	switch(month)
	{
		case 1:
		case 3:
		case 5:
		case 7:
		case 8:
		case 10:
		case 12:
			return 31;
		case 4:
		case 6:
		case 9:
		case 11:
			return 30;
		case 2:
			if ( year > 1582 )
			{
				if ( year % 4 == 0 )
				{
					if ( year % 100 == 0 )
					{
						return ( year % 400 == 0 ? 29 : 28 );
					}
					else
					{
						return 29;
					}
				}
				else
				{
					return 28;
				}
			}
			else
			{
				return ( year % 4 == 0 ? 29 : 28 );
			}
		case 0:
			return numberOfDaysInMonthInYear(12, year-1);
		case 13:
			return numberOfDaysInMonthInYear(1, year+1);
		default:
			break;
	}

	return 0;
}

// return true if year is a leap year. Observes 1582 switch from Julian to Gregorian Calendar.
bool isLeapYear(const int year)
{
	if (year>1582)
	{
		if (year % 100 == 0)
			return (year % 400 == 0);
		else
			return (year % 4 == 0);
	}
	else
		return (year % 4 == 0); // astronomical year counting: strictly every 4th year.
}

// Find day number for date in year.
// Meeus, AA 2nd, 1998, ch.7 p.65
int dayInYear(const int year, const int month, const int day)
{
	const int k=(isLeapYear(year) ? 1:2);
	return static_cast<int>(275*month/9) - k*static_cast<int>((month+9)/12) + day -30;
}

// Find date from day number within year and the year.
// Meeus, AA 2nd, 1998, ch.7 p.66
Vec3i dateFromDayYear(const int day, const int year)
{
	const int k=(isLeapYear(year) ? 1:2);
	int month = day<32 ? 1 : static_cast<int>(9.f*(k+day)/275.f+0.98f);

	int monthDay = day - static_cast<int>(275.f*month/9.f) + k*static_cast<int>((month+9)/12.f) + 30;
	return {year, month, monthDay};
}

// Return a fractional year like YYYY.ddddd. For negative years, the year number is of course decrease. E.g. -500.5 occurs in -501.
double yearFraction(const int year, const int month, const double day)
{
	double d=dayInYear(year, month, 0)+day;
	double daysInYear=( isLeapYear(year) ? 366.0 : 365.0);
	return year+d/daysInYear;
}

//! given the submitted year/month/day hour:minute:second, try to
//! normalize into an actual year/month/day.  values can be positive, 0,
//! or negative.  start assessing from seconds to larger increments.
bool changeDateTimeForRollover(int oy, int om, int od, int oh, int omin, int os,
			       int* ry, int* rm, int* rd, int* rh, int* rmin, int* rs)
{
	bool change = false;

	while ( os > 59 ) 
	{
		os -= 60;
		omin += 1;
		change = true;
	}
	while ( os < 0 ) 
	{
		os += 60;
		omin -= 1;
		change = true;
	}

	while (omin > 59 ) 
	{
		omin -= 60;
		oh += 1;
		change = true;
	}
	while (omin < 0 ) 
	{
		omin += 60;
		oh -= 1;
		change = true;
	}

	while ( oh > 23 ) 
	{
		oh -= 24;
		od += 1;
		change = true;
	}
	while ( oh < 0 ) 
	{
		oh += 24;
		od -= 1;
		change = true;
	}

	while ( od > numberOfDaysInMonthInYear(om, oy) ) 
	{
		od -= numberOfDaysInMonthInYear(om, oy);
		om++;
		if ( om > 12 ) {
		om -= 12;
		oy += 1;
		}
		change = true;
	}
	while ( od < 1 ) 
	{
		od += numberOfDaysInMonthInYear(om-1,oy);
		om--;
		if ( om < 1 ) {
		om += 12;
		oy -= 1;
		}
		change = true;
	}

	while ( om > 12 ) 
	{
		om -= 12;
		oy += 1;
		change = true;
	}
	while ( om < 1 ) 
	{
		om += 12;
		oy -= 1;
		change = true;
	}

	// and the julian-gregorian epoch hole: round up to the 15th
	if ( oy == 1582 && om == 10 && ( od > 4 && od < 15 ) ) 
	{
		od = 15;
		change = true;
	}

	if ( change ) 
	{
		*ry = oy;
		*rm = om;
		*rd = od;
		*rh = oh;
		*rmin = omin;
		*rs = os;
	}
	return change;
}

void debugQVariantMap(const QVariant& m, const QString& indent, const QString& key)
{
	#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	QMetaType t = m.metaType();
	if (t == QMetaType(QMetaType::QVariantMap))
	#else
	QVariant::Type t = m.type();
	if (t == QVariant::Map)
	#endif
	{
		qDebug() << indent + key + "(map):";
		QList<QString> keys = m.toMap().keys();
		std::sort(keys.begin(), keys.end());
		for (auto &k : keys)
		{
			debugQVariantMap(m.toMap()[k], indent + "    ", k);
		}
	}
	#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	else if (t == QMetaType(QMetaType::QVariantList))
	#else
	else if (t == QVariant::List)
	#endif
	{
		qDebug() << indent + key + "(list):";
		const QList<QVariant> mList=m.toList();
		for (const auto& item : mList)
		{
			debugQVariantMap(item, indent + "    ");
		}
	}
	else
		qDebug() << indent + key + " => " + m.toString();
}

double getJulianDayFromISO8601String(const QString& iso8601Date, bool* ok)
{
	int y, m, d, h, min;
	float s;
	*ok = getDateTimeFromISO8601String(iso8601Date, &y, &m, &d, &h, &min, &s);	
	if (*ok)
	{
		double jd;
		if (!StelUtils::getJDFromDate(&jd, y, m, d, h, min, s))
		{
			*ok = false;
			return 0.0;
		}
		return jd;
	}
	return 0.0;
}

bool getDateTimeFromISO8601String(const QString& iso8601Date, int* y, int* m, int* d, int* h, int* min, float* s)
{
	// Represents an ISO8601 complete date string.
	static const QRegularExpression finalRe("^([+\\-]?\\d+)[:\\-](\\d\\d)[:\\-](\\d\\d)T(\\d?\\d):(\\d\\d):(\\d\\d(?:\\.\\d*)?)$");
	QRegularExpressionMatch match=finalRe.match(iso8601Date);
	if (match.hasMatch() && finalRe.captureCount()==6)
	{
		bool error = false;
		bool ok;
		*y = match.captured(1).toInt(&ok);
		error = error || !ok;
		*m = match.captured(2).toInt(&ok);
		error = error || !ok;
		*d = match.captured(3).toInt(&ok);
		error = error || !ok;
		*h = match.captured(4).toInt(&ok);
		error = error || !ok;
		*min = match.captured(5).toInt(&ok);
		error = error || !ok;
		*s = match.captured(6).toFloat(&ok);
		error = error || !ok;
		if (!error)
			return true;
	}
	return false;
}

QString getHoursMinutesFromJulianDay(const double julianDay)
{
	int hr, min, sec, millis;
	getTimeFromJulianDay(julianDay, &hr, &min, &sec, &millis);
	int m = qRound(min + sec/60.);
	if (m==60)
	{
		hr += 1;
		m = 0;
	}
	if (hr>=24)
	{
		hr -= 24;
	}
	return QString("%1:%2").arg(hr, 2, 10, QChar('0')).arg(m, 2, 10, QChar('0'));
}

QString hoursToHmsStr(const double hours, const bool minutesOnly, const bool colonFormat)
{
	// Round once at the shown precision and then split, so a carry always reaches the
	// minutes and hours, and keep the sign of values between -1h and 0.
	if (minutesOnly)
	{
		const qint64 minutes = std::llround(qAbs(hours) * 60.);
		const QString sign = (hours < 0. && minutes > 0) ? "-" : "";
		QString format = colonFormat ? "%1%2:%3" : "%1%2h%3m";
		return QString(format).arg(sign).arg(minutes / 60).arg(minutes % 60, 2, 10, QChar('0'));
	}
	else
	{
		// (SS) 2026-12-06 keep the extra precision seconds (8 decimals instead of 1), rounding once
		// in units of 10^-decimals second so the carry logic of master is preserved.
		const bool extra = extraPrecision();
		const int decimals = extra ? 8 : 1;
		const qint64 scale = extra ? 100000000 : 10; // sub-second units per second
		const qint64 perMinute = 60 * scale;
		const qint64 perHour = 3600 * scale;
		const qint64 units = std::llround(qAbs(hours) * 3600. * static_cast<double>(scale));
		const QString sign = (hours < 0. && units > 0) ? "-" : "";
		QString format = colonFormat ? "%1%2:%3:%4" : "%1%2h%3m%4s";
		return QString(format)
		        .arg(sign)
		        .arg(units / perHour)
		        .arg(units / perMinute % 60, 2, 10, QChar('0'))
		        .arg(static_cast<double>(units % perMinute) / static_cast<double>(scale), extra ? 11 : 4, 'f',
		             decimals, QChar('0'));
	}
}

QString hoursToHmsNarration(const double hours, const bool minutesOnly, const bool colonFormat)
{
	Q_UNUSED(colonFormat)
	const QString sHours=qc_("hours", "object narration");
	const QString sMinutes=qc_("minutes", "object narration");
	const QString sAndStr=qc_("and", "object narration");
	const QString sSeconds=qc_("seconds", "object narration");

	int h = static_cast<int>(hours);
	double minutes = (qAbs(hours)-qAbs(double(h)))*60.;
	if (minutesOnly)
	{
		int m = qRound(minutes);
		if (m==60)
		{
			h += 1;
			m = 0;
		}
		return QString("%1 %2, %3 %4 %5").arg(QString::number(h), sHours, sAndStr, QString::number(m), sMinutes);
	}
	else
	{
		int m = static_cast<int>(minutes);
		float s = static_cast<float>((((qAbs(hours)-qAbs(double(h)))*60.)-m)*60.);
		if (s>59.9f)
		{
			m += 1;
			s = 0.f;
		}
		if (m==60)
		{
			h += 1;
			m = 0;
		}
		return QString("%1 %2, %3 %4, %5 %6 %7").arg(QString::number(h), sHours, QString::number(m), sMinutes, sAndStr, narrateDecimal(s, 1), sSeconds);
	}
}

QString hoursToHmsStr(const float hours, const bool minutesOnly, const bool colonFormat)
{
	return hoursToHmsStr(static_cast<double>(hours), minutesOnly, colonFormat);
}

QString hoursToHmsNarration(const float hours, const bool minutesOnly, const bool colonFormat)
{
	return hoursToHmsNarration(static_cast<double>(hours), minutesOnly, colonFormat);
}

/*
QString hoursToNarration(const double hours, const bool minutesOnly)
{
	QString format;
	int h = static_cast<int>(hours);
	double minutes = (qAbs(hours)-qAbs(double(h)))*60.;
	if (minutesOnly)
	{
		int m = qRound(minutes);
		if (m==60)
		{
			h += 1;
			m = 0;
		}
		if (h>0)
			format=qc_("%1 hours and %2 minutes", "object narration");
		else
			format=qc_("%2 minutes", "object narration");

		return QString(format).arg(QString::number(h), QString::number(m));
	}
	else
	{
		int m = static_cast<int>(minutes);
		float s = static_cast<float>((((qAbs(hours)-qAbs(double(h)))*60.)-m)*60.);
		if (s>59.9f)
		{
			m += 1;
			s = 0.f;
		}
		if (m==60)
		{
			h += 1;
			m = 0;
		}
		if (h>0)
		{
			format=qc_("%1 hours, %2 minutes and %3 seconds", "object narration");
			return QString(format).arg(QString::number(h), QString::number(int(m)), QString::number(s,'f', 1));
		}
		else if (m>0)
		{
			format=qc_("%1 minutes and %2 seconds", "object narration");
			return QString(format).arg(QString::number(int(m)), QString::number(s,'f', 1));
		}
		else
		{
			format=qc_("%1 seconds", "object narration");
			return QString(format).arg(QString::number(s,'f', 1));
		}
	}
}

QString hoursToNarration(const float hours, const bool minutesOnly)
{
	return hoursToHmsStr(static_cast<double>(hours), minutesOnly);
}
*/

QString narrateDecimal(double num, int decimals)
{
	QString numStr=QString::number(fabs(num), 'f', decimals);
	QString lang=StelApp::getInstance().getLocaleMgr().getAppLanguage();
	if (lang=="de") // TODO: Which other languages use comma or other non-C-locale formulation when speaking?
		numStr=numStr.replace('.', ',');
	if (num<0.)
		numStr.prepend(q_("minus") + " ");
	return numStr;
}

namespace
{
//! Width of a single UTF-16 code unit in columns of half an em.
//! CJK ideographs, kana, hangul and full-width forms are about twice as wide as Latin
//! characters, so a 52-column line of CJK text is as wide as a 104-character Latin line.
int glyphColumns(const QChar c)
{
	const ushort u = static_cast<ushort>(c.unicode());
	if (u < 0x1100) // Latin, Greek, Cyrillic, Hebrew, Arabic, ...
		return 1;
	if ((u <= 0x115F) ||                // Hangul Jamo
	    (u >= 0x2E80 && u <= 0xA4CF) || // CJK radicals, Kana, CJK ideographs, Yi
	    (u >= 0xAC00 && u <= 0xD7A3) || // Hangul syllables
	    (u >= 0xF900 && u <= 0xFAFF) || // CJK compatibility ideographs
	    (u >= 0xFE30 && u <= 0xFE6F) || // CJK compatibility forms
	    (u >= 0xFF00 && u <= 0xFF60) || // Full-width forms
	    (u >= 0xFFE0 && u <= 0xFFE6))
		return 2;
	return 1;
}

//! @return the width of @p text in columns. For space-separated scripts this is identical
//! to QString::length(), which keeps the line breaking of those scripts unchanged.
int textColumns(const QString& text)
{
	int columns = 0;
	for (const QChar c : text)
		columns += glyphColumns(c);
	return columns;
}

//! @return true if @p text contains characters of a script which is written without spaces.
bool containsWideGlyphs(const QString& text)
{
	for (const QChar c : text)
	{
		if (glyphColumns(c) > 1)
			return true;
	}
	return false;
}

//! @return true if @p c must not start a line (CJK line breaking rules).
bool forbiddenAtLineStart(const QChar c)
{
	switch (c.unicode())
	{
		case 0x2014: case 0x201D: case 0x2026: case 0x3001: case 0x3002: case 0x3009: case 0x300B:
		case 0x300D: case 0x300F: case 0x3011: case 0x3015: case 0x3019:
		case 0x301B: case 0x301F: case 0xFF01: case 0xFF09: case 0xFF0C:
		case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F:
			return true;
		default:
			return false;
	}
}

//! @return true if @p c must not end a line (CJK line breaking rules).
bool forbiddenAtLineEnd(const QChar c)
{
	switch (c.unicode())
	{
		case 0x2018: case 0x201C: case 0x3008: case 0x300A: case 0x300C:
		case 0x300E: case 0x3010: case 0x3014: case 0x3018: case 0x301A:
		case 0x301D: case 0xFF08:
			return true;
		default:
			return false;
	}
}

//! @return true if @p c is a punctuation mark which is normally written twice in CJK typography
//! (em dash, ellipsis, exclamation and question mark), so that the two marks must not be
//! separated by a line break.
bool writtenInPairs(const QChar c)
{
	switch (c.unicode())
	{
		case 0x2014: // em dash, doubled in CJK text
		case 0x2026: // horizontal ellipsis, doubled in CJK text
		case 0xFF01: // fullwidth exclamation mark
		case 0xFF1F: // fullwidth question mark
			return true;
		default:
			return false;
	}
}

//! Insert line breaks into a token which is longer than @p limit and contains wide glyphs.
//! HTML tags and entities are copied verbatim and are never split.
//! @param lastLineColumns receives the width of the last, unterminated line.
QString breakWideToken(const QString& token, const int limit, int& lastLineColumns)
{
	const QLatin1String br("<br />");
	QString out;
	out.reserve(token.size() + 16);
	int columns = 0;
	int previousPosition = -1; // position of the last visible character in @p out
	int previousColumns = 0;
	QChar previousChar; // last visible character, markup does not update it
	bool previousIsOpening = false;

	for (int i = 0; i < token.size(); ++i)
	{
		const QChar c = token.at(i);
		if (c == QLatin1Char('<') || c == QLatin1Char('&'))
		{
			const QChar terminator = (c == QLatin1Char('<')) ? QLatin1Char('>') : QLatin1Char(';');
			int end = i + 1;
			while (end < token.size() && token.at(end) != terminator && end - i < 32)
				++end;
			if (end < token.size()) // complete markup: copy verbatim, it takes no columns
			{
				for (int k = i; k <= end; ++k)
					out.append(token.at(k));
				i = end;
				continue;
			}
		}

		const int w = glyphColumns(c);
		// Do not split a pair of dashes or ellipsis dots between its two characters.
		const bool splitsPair = (c == previousChar) && writtenInPairs(c);
		// A surrogate pair encodes one character (emoji and other astral characters), so a line
		// break must never fall between its two halves. Both halves count one column each, which
		// matches the width such a character occupies on screen.
		const bool splitsSurrogatePair = c.isLowSurrogate() && previousChar.isHighSurrogate();
		if (columns > 0 && columns + w > limit && !forbiddenAtLineStart(c) && !splitsPair && !splitsSurrogatePair)
		{
			// Do not leave an opening bracket or quote at the end of a line.
			if (previousIsOpening)
			{
				out.insert(previousPosition, br);
				columns = previousColumns;
			}
			else
			{
				out.append(br);
				columns = 0;
			}
		}

		previousPosition = out.size();
		previousColumns = w;
		previousChar = c;
		previousIsOpening = forbiddenAtLineEnd(c);
		out.append(c);
		columns += w;
	}
	lastLineColumns = columns;
	return out;
}
} // namespace

//! Insert explicit line breaks, see the description in StelUtils.hpp
QString wrapText(const QString& s, const int limit)
{
	//static const QString LRM{"\u200e"}; // left-to-right mark: zero-width char
	//static const QString RLM{"\u200f"}; // right-to-left mark: right to left zero-width non-Arabic char
	static const QString ZWS{"\u200b"}; // zero-width space (we use them to combine cultural label groups)

	QString result = "";
	if (textColumns(s)<=limit)
		result = s;
	else
	{
		int lastLineColumns = 0; // columns already used on the current output line
		const QStringList data = s.contains(ZWS) ? s.split(ZWS) : s.split(QLatin1Char(' '));
		for (int i = 0; i<data.size(); i++)
		{
			const QString token = data.at(i);
			const int columns = textColumns(token);
			if (containsWideGlyphs(token) && columns>limit)
			{
				// Text in CJK scripts has no spaces to break at, so the token itself must be split.
				// Note that the break positions below are computed on the visible text only, i.e.
				// HTML markup does not consume any columns.
				if (!result.isEmpty())
					result.append(QLatin1String("<br />"));
				result.append(breakWideToken(token, limit, lastLineColumns));
				lastLineColumns += 1; // account for the implied separator
			}
			else if (lastLineColumns + 1 + columns >= limit)
			{
				result.append(QLatin1String("<br />")).append(token);
				lastLineColumns = 0;
			}
			else
			{
				result.append(QLatin1Char(' ')).append(token);
				lastLineColumns += 1 + columns;
			}
		}
	}

	return result;
}

/* /////////////////// DELTA T VARIANTS
// For the standard epochs for many formulae, we use
// J2000.0=2000-jan-1.5=2451545.0,
//  1900.0=1900-jan-0.5=2415020.0
//  1820.0=1820-jan-0.5=2385800.0
//  1810.0=1810-jan-0.5=2382148.0
//  1800.0=1800-jan-0.5=2378496.0
//  1735.0=1735-jan-0.5=2354756.0
//  1625.0=1625-jan-0.5=2314579.0
//
// Up to V0.15.1, if the requested year was outside validity range, we returned zero or some useless value.
// Starting with V0.15.2 the value from the edge of the range is returned instead.
*/

double getDeltaTwithoutCorrection(const double jDay)
{
	Q_UNUSED(jDay)
	return 0.;
}

// Implementation of algorithm by Espenak & Meeus (2006) and Espenak (2014) for DeltaT computation
double getDeltaTByEspenakMeeus(const double jDay)
{
	int year, month, day;	
	getDateFromJulianDay(jDay, &year, &month, &day);

	// Note: the method here is adapted from
	// "Five Millennium Canon of Solar Eclipses" [Espenak and Meeus, 2006]
	// A summary is described here:
	// https://eclipse.gsfc.nasa.gov/SEhelp/deltatpoly2004.html
	// And updated version:
	// "Thousand Year Canon of Solar Eclipses 1501 to 2500" [Espenak, 2014]
	// https://eclipsewise.com/help/deltatpoly2014.html

	double y = yearFraction(year, month, day);

	// set the default value for Delta T
	double u = (y-1820)/100.;
	double r = (-20 + 32 * u * u);

	if (y < -500)
	{
		// values are equal to defaults!
		// u = (y-1820)/100.;
		// r = (-20 + 32 * u * u);
	}
	else if (y < 500)
	{
		u = y/100;
		//r = (10583.6 - 1014.41 * u + 33.78311 * std::pow(u,2) - 5.952053 * std::pow(u,3)
		//       - 0.1798452 * std::pow(u,4) + 0.022174192 * std::pow(u,5) + 0.0090316521 * std::pow(u,6));
		r = (((((0.0090316521*u + 0.022174192)*u - 0.1798452)*u - 5.952053)*u + 33.78311)*u -1014.41)*u +10583.6;
	}
	else if (y < 1600)
	{
		u = (y-1000)/100;
		//r = (1574.2 - 556.01 * u + 71.23472 * std::pow(u,2) + 0.319781 * std::pow(u,3)
		//       - 0.8503463 * std::pow(u,4) - 0.005050998 * std::pow(u,5) + 0.0083572073 * std::pow(u,6));
		r = (((((0.0083572073*u - 0.005050998)*u -0.8503463)*u +0.319781)*u + 71.23472)*u -556.01)*u + 1574.2;
	}
	else if (y < 1700)
	{
		double t = y - 1600;
		//r = (120 - 0.9808 * t - 0.01532 * std::pow(t,2) + std::pow(t,3) / 7129);
		r = ((t/7129.0 - 0.01532)*t - 0.9808)*t +120.0;
	}
	else if (y < 1800)
	{
		double t = y - 1700;
		//r = (8.83 + 0.1603 * t - 0.0059285 * std::pow(t,2) + 0.00013336 * std::pow(t,3) - std::pow(t,4) / 1174000);
		r = (((-t/1174000.0 + 0.00013336)*t - 0.0059285)*t + 0.1603)*t +8.83;
	}
	else if (y < 1860)
	{
		double t = y - 1800;
		//r = (13.72 - 0.332447 * t + 0.0068612 * std::pow(t,2) + 0.0041116 * std::pow(t,3) - 0.00037436 * std::pow(t,4)
		//       + 0.0000121272 * std::pow(t,5) - 0.0000001699 * std::pow(t,6) + 0.000000000875 * std::pow(t,7));
		r = ((((((.000000000875*t -.0000001699)*t + 0.0000121272)*t - 0.00037436)*t + 0.0041116)*t + 0.0068612)*t - 0.332447)*t +13.72;
	}
	else if (y < 1900)
	{
		double t = y - 1860;
		//r = (7.62 + 0.5737 * t - 0.251754 * std::pow(t,2) + 0.01680668 * std::pow(t,3)
		//	-0.0004473624 * std::pow(t,4) + std::pow(t,5) / 233174);
		r = ((((t/233174.0 -0.0004473624)*t + 0.01680668)*t - 0.251754)*t + 0.5737)*t + 7.62;
	}
	else if (y < 1920)
	{
		double t = y - 1900;
		//r = (-2.79 + 1.494119 * t - 0.0598939 * std::pow(t,2) + 0.0061966 * std::pow(t,3) - 0.000197 * std::pow(t,4));
		r = (((-0.000197*t + 0.0061966)*t - 0.0598939)*t + 1.494119)*t -2.79;
	}
	else if (y < 1941)
	{
		double t = y - 1920;
		//r = (21.20 + 0.84493*t - 0.076100 * std::pow(t,2) + 0.0020936 * std::pow(t,3));
		r = ((0.0020936*t - 0.076100)*t+ 0.84493)*t +21.20;
	}
	else if (y < 1961)
	{
		double t = y - 1950;
		//r = (29.07 + 0.407*t - std::pow(t,2)/233 + std::pow(t,3) / 2547);
		r = ((t/2547.0 -1.0/233.0)*t + 0.407)*t +29.07;
	}
	else if (y < 1986)
	{
		double t = y - 1975;
		//r = (45.45 + 1.067*t - std::pow(t,2)/260 - std::pow(t,3) / 718);
		r = ((-t/718.0 -1/260.0)*t + 1.067)*t +45.45;
	}
	else if (y < 2005)
	{
		double t = y - 2000;
		//r = (63.86 + 0.3345 * t - 0.060374 * std::pow(t,2) + 0.0017275 * std::pow(t,3) + 0.000651814 * std::pow(t,4) + 0.00002373599 * std::pow(t,5));
		r = ((((0.00002373599*t + 0.000651814)*t + 0.0017275)*t - 0.060374)*t + 0.3345)*t +63.86;
	}
	else if (y < 2015)
	{
		double t = y - 2005;
		r = 0.2930*t +64.69;
	}
	else if (y < 3000)
	{
		double t = y - 2015;
		r = (0.0039755*t + 0.3645)*t +67.62;
		// r = 4283.78 at year 3000
	}
	else if (y < 3100)
	{
		// Default value for Delta T gives r = 4435.68 at year 3000
		// and r = 5222.88 at year 3100
		// We introduce a simple method to patch the discontinuity
		r = 4283.78+(y-3000)*9.391;
	}

	return r;
}

// Values in second for interpolation table 2015..2033.
static const double IERSDeltaTTable[] = { 67.64, 68.10, 68.59, 68.97, 69.22, 69.36, 69.36, 69.29, 69.20, // observed values for 2015-2023
 69.11, 69.04, 69.05, 69.14, 69.34, 69.63, 69.97, 70.32, 70.62, 70.98}; // predicted values for 2024-2033
// Implementation of algorithm by Espenak & Meeus (2006, 2014) with interpolation and modified formula for 2015-2050
double getDeltaTByEspenakMeeusModified(const double jDay)
{
	int year, month, day;	
	getDateFromJulianDay(jDay, &year, &month, &day);

	// Note: the method here is adapted from
	// "Five Millennium Canon of Solar Eclipses" [Espenak and Meeus, 2006]
	// A summary is described here:
	// https://eclipse.gsfc.nasa.gov/SEhelp/deltatpoly2004.html
	// And updated version:
	// "Thousand Year Canon of Solar Eclipses 1501 to 2500" [Espenak, 2014]
	// https://eclipsewise.com/help/deltatpoly2014.html

	double y = yearFraction(year, month, day);

	// set the default value for Delta T
	double u = (y-1820)/100.;
	double r = (-20 + 32 * u * u);

	if (y < -500)
	{
		// values are equal to defaults!
	}
	else if (y < 500)
	{
		u = y/100;
		r = (((((0.0090316521*u + 0.022174192)*u - 0.1798452)*u - 5.952053)*u + 33.78311)*u -1014.41)*u +10583.6;
	}
	else if (y < 1600)
	{
		u = (y-1000)/100;
		r = (((((0.0083572073*u - 0.005050998)*u -0.8503463)*u +0.319781)*u + 71.23472)*u -556.01)*u + 1574.2;
	}
	else if (y < 1700)
	{
		double t = y - 1600;
		r = ((t/7129.0 - 0.01532)*t - 0.9808)*t +120.0;
	}
	else if (y < 1800)
	{
		double t = y - 1700;
		r = (((-t/1174000.0 + 0.00013336)*t - 0.0059285)*t + 0.1603)*t +8.83;
	}
	else if (y < 1860)
	{
		double t = y - 1800;
		r = ((((((.000000000875*t -.0000001699)*t + 0.0000121272)*t - 0.00037436)*t + 0.0041116)*t + 0.0068612)*t - 0.332447)*t +13.72;
	}
	else if (y < 1900)
	{
		double t = y - 1860;
		r = ((((t/233174.0 -0.0004473624)*t + 0.01680668)*t - 0.251754)*t + 0.5737)*t + 7.62;
	}
	else if (y < 1920)
	{
		double t = y - 1900;
		r = (((-0.000197*t + 0.0061966)*t - 0.0598939)*t + 1.494119)*t -2.79;
	}
	else if (y < 1941)
	{
		double t = y - 1920;
		r = ((0.0020936*t - 0.076100)*t+ 0.84493)*t +21.20;
	}
	else if (y < 1961)
	{
		double t = y - 1950;
		r = ((t/2547.0 -1.0/233.0)*t + 0.407)*t +29.07;
	}
	else if (y < 1986)
	{
		double t = y - 1975;
		r = ((-t/718.0 -1/260.0)*t + 1.067)*t +45.45;
	}
	else if (y < 2005)
	{
		double t = y - 2000;
		r = ((((0.00002373599*t + 0.000651814)*t + 0.0017275)*t - 0.060374)*t + 0.3345)*t +63.86;
	}
	else if (y < 2015)
	{
		double t = y - 2005;
		r = 0.2930*t +64.69;
	}
	// WB: Interpolation from IERS's DeltaT values between 2015-2023, including predicted values between 2024-2033
	// Data: https://maia.usno.navy.mil/ser7/deltat.data & https://maia.usno.navy.mil/ser7/deltat.preds
	else if (y < 2033)
	{
		double yeardec = yearFraction(year, month, day);
		int pos = (year-2015);
		r = IERSDeltaTTable[pos]+(yeardec-(pos+2015))*(IERSDeltaTTable[pos+1]-IERSDeltaTTable[pos]);
	}
	// WB: Formula to connect final predicted year and 2050
	// 85 is the predicted deltaT for 2050 (Espenak)
	// It looks more likely that this value is too high
	// But we will follow it for now until we have a better model
	// Last updated: 2023 Sep 9
	else if (y < 2050)
	{
		double finalPredictedYear = 2033.0;
		double finalPredictedDeltaT = 70.98;
		double t = y - finalPredictedYear;
		r = finalPredictedDeltaT + (85.-finalPredictedDeltaT) * t/(2050.-finalPredictedYear);
	}
	else if (y < 3000)
	{
		double t = y - 2015;
		r = (0.0039755*t + 0.3645)*t +67.62;
		// r = 4283.78 at year 3000
	}
	else if (y < 3100)
	{
		// Default value for Delta T gives r = 4435.68 at year 3000
		// and r = 5222.88 at year 3100
		// We introduce a simple method to patch the discontinuity
		r = 4283.78+(y-3000)*9.391;
	}
	return r;
}

// Implementation of algorithm by Schoch (1931) for DeltaT computation
double getDeltaTBySchoch(const double jDay)
{
	double u=(jDay-2378496.0)/36525.0; // (1800-jan-0.5)
	return -36.28 + 36.28*u*u;
}

// Implementation of algorithm by Clemence (1948) for DeltaT computation
double getDeltaTByClemence(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	return +8.72 + 26.75*u + 11.22*u*u;
}

// Implementation of algorithm by IAU (1952) for DeltaT computation
double getDeltaTByIAU(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)	
	return (29.950*u +72.318)*u +24.349 + 1.82144*getMoonFluctuation(jDay)  ;
}

// Implementation of algorithm by Astronomical Ephemeris (1960) for DeltaT computation, also used by Mucke&Meeus, Canon of Solar Eclipses, Vienna 1983
double getDeltaTByAstronomicalEphemeris(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	// TODO: Calculate Moon's longitude fluctuation
	// Note: also Mucke&Meeus 1983 ignore b
	return (29.949*u +72.3165)*u +24.349 /* + 1.821*b*/ ;
}

// Implementation of algorithm by Tuckerman (1962, 1964) & Goldstine (1973) for DeltaT computation
double getDeltaTByTuckermanGoldstine(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	return (36.79*u +35.06)*u + 4.87;
}

// Implementation of algorithm by Muller & Stephenson (1975) for DeltaT computation
double getDeltaTByMullerStephenson(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	return (45.78*u +120.38)*u +66.0;
}

// Implementation of algorithm by Stephenson (1978) for DeltaT computation
double getDeltaTByStephenson1978(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	return (38.30*u +114.0)*u +20.0;
}

// Implementation of algorithm by Stephenson (1997) for DeltaT computation
double getDeltaTByStephenson1997(const double jDay)
{
	double u=(jDay-2354756.0)/36525.0; // (1735-jan-0.5)
	return -20.0 + 35.0*u*u;
}

// Implementation of algorithm by Schmadel & Zech (1979) for DeltaT computation. STRICTLY 1800...1975 ONLY!! Now delivers values for the edges.
double getDeltaTBySchmadelZech1979(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	u=qBound(-1.0, u, 0.76);  // Limit range to 1800...1975. Else we have crazy values which cause strange artefacts.
	double deltaT=(((((((((((-0.089491*u -0.117389)*u + 0.185489)*u + 0.247433)*u - 0.159732)*u - 0.200097)*u + 0.075456)*u
			+ 0.076929)*u - 0.020446)*u - 0.013867)*u + 0.003081)*u + 0.001233)*u -0.000029;
	return deltaT * 86400.0;
}

// Implementation of algorithm by Morrison & Stephenson (1982) for DeltaT computation
double getDeltaTByMorrisonStephenson1982(const double jDay)
{
	double u=(jDay-2382148.0)/36525.0; // (1810-jan-0.5)
	return -15.0+32.50*u*u;
}

// Implementation of algorithm by Stephenson & Morrison (1984) for DeltaT computation
double getDeltaTByStephensonMorrison1984(const double jDay)
{
	int year, month, day;	
	double deltaT = 0.;
	getDateFromJulianDay(jDay, &year, &month, &day);

	// Limited years!
	year=qBound(-391, year, 1600);

	double u = (yearFraction(year, month, day)-1800)/100;

	if (-391 < year && year <= 948)
		deltaT = (44.3*u +320.0)*u +1360.0;
	if (948 < year && year <= 1600)
		deltaT = 25.5*u*u;

	return deltaT;
}

// Implementation of algorithm by Stephenson & Morrison (1995) for DeltaT computation
double getDeltaTByStephensonMorrison1995(const double jDay)
{
	double u=(jDay-2385800.0)/36525.0; // (1820-jan-0.5)
	return -20.0 + 31.0*u*u;
}

// Implementation of algorithm by Stephenson & Houlden (1986) for DeltaT computation
double getDeltaTByStephensonHoulden(const double jDay)
{
	int year, month, day;
	double u, deltaT = 0.;
	getDateFromJulianDay(jDay, &year, &month, &day);

	if (year <= 948)
	{
		//u = (year-948)/100;
		u = (yearFraction(year, month, day)-948)/100;
		deltaT = (46.5*u -405.0)*u +1830.0;
	}
	if (948 < year && year <= 1600)
	{
		//u = (year-1850)/100;
		u = (yearFraction(year, month, day)-1850)/100;
		deltaT = 22.5*u*u;
	}

	return deltaT;
	// This formula found in the cited book, page (ii), formula (1).
	//double T=(jDay-2415020.0)/36525; // centuries from J1900.0
	//return (36.79*T+35.06)*T+4.87;
}

// Implementation of algorithm by Espenak (1987, 1989) for DeltaT computation
double getDeltaTByEspenak(const double jDay)
{
	double u=(jDay-2451545.0)/36525.0; // (2000-jan-1.5)
	return (64.3*u +61.0)*u +67.0;
}

// Implementation of algorithm by Borkowski (1988) for DeltaT computation
// This is explicitly compatible with ELP2000-85.
double getDeltaTByBorkowski(const double jDay)
{
	double u=(jDay-2451545.0)/36525.0 + 3.75; // (2000-jan-1.5), deviation from 1625 as given in the paper.
	return 40.0 + 35.0*u*u;
}

// Implementation of algorithm by Schmadel & Zech (1988) for DeltaT computation. STRICTLY 1800...1988 ONLY!! Now delivers values for the edges.
double getDeltaTBySchmadelZech1988(const double jDay)
{
	double u=(jDay-2415020.0)/36525.0; // (1900-jan-0.5)
	u=qBound(-1.0, u, 0.89);  // Limit range to 1800...1988. Else we have crazy values which cause strange artefacts.
	double deltaT = (((((((((((-0.058091*u -0.067471)*u +.145932)*u +.161416)*u -.149279)*u -.146960)*u +.079441)*u +.062971)*u -.022542)*u -.012462)*u +.003357)*u +.001148)*u-.000014;
	return deltaT * 86400.0;
}

// Implementation of algorithm by Chapront-Touzé & Chapront (1991) for DeltaT computation
double getDeltaTByChaprontTouze(const double jDay)
{
	int year, month, day;	
	double deltaT = 0.;
	getDateFromJulianDay(jDay, &year, &month, &day);

	// Limited years!
	if (year < -391 || year > 1600)
		return deltaT;
	//year=qBound(-391, year, 1600);

	double u=(jDay-2451545.0)/36525.0; // (2000-jan-1.5)

	if (-391 < year && year <= 948)
		deltaT = (42.4*u +495.0)*u + 2177.0;
	if (948 < year) // && year <= 1600)
		deltaT = (23.6*u +100.0)*u + 102.0;

	return deltaT;
}

static const double StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[40][6] = {
	// Partial Table S15: The Polynomial Coefficients for DT -720.0 to 1965.0   v. 2020
	// Source: https://rs.figshare.com/collections/Supplementary_material_from_Addendum_2020_to_Measurement_of_the_Earth_s_rotation_720_BC_to_AD_2015_/5300925
	//	Row         Years                  Polynomial Coefficients
	//	  i      K_i     K_{i+1}        a_0         a_1         a_2         a_3
	//	- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	/*   1 */ {-720.0, -100.0, 20371.848, -9999.586, 776.247,  409.160 },
	/* 	 2 */ {-100.0, 400.0,  11557.668, -5822.270, 1303.151, -503.433},
	/*	 3 */ {400.0,  1000.0, 6535.116,  -5671.519, -298.291, 1085.087},
	/*	 4 */ {1000.0, 1150.0, 1650.393,  -753.210,  184.811,  -25.346 },
	/*	 5 */ {1150.0, 1300.0, 1056.647,  -459.628,  108.771,  -24.641 },
	/*	 6 */ {1300.0, 1500.0, 681.149,   -421.345,  61.953,   -29.414 },
	/*	 7 */ {1500.0, 1600.0, 292.343,   -192.841,  -6.572,   16.197  },
	/*	 8 */ {1600.0, 1650.0, 109.127,   -78.697,   10.505,   3.018   },
	/*	 9 */ {1650.0, 1720.0, 43.952,    -68.089,   38.333,   -2.127  },
	/*	10 */ {1720.0, 1800.0, 12.068,    2.507,     41.731,   -37.939 },
	/*	11 */ {1800.0, 1810.0, 18.367,    -3.481,    -1.126,   1.918   },
	/*	12 */ {1810.0, 1820.0, 15.678,    0.021,     4.629,    -3.812  },
	/*	13 */ {1820.0, 1830.0, 16.516,    -2.157,    -6.806,   3.250   },
	/*	14 */ {1830.0, 1840.0, 10.804,    -6.018,    2.944,    -0.096  },
	/*	15 */ {1840.0, 1850.0, 7.634,     -0.416,    2.658,    -0.539  },
	/*	16 */ {1850.0, 1855.0, 9.338,     1.642,     0.261,    -0.883  },
	/*	17 */ {1855.0, 1860.0, 10.357,    -0.486,    -2.389,   1.558   },
	/*	18 */ {1860.0, 1865.0, 9.040,     -0.591,    2.284,    -2.477  },
	/*	19 */ {1865.0, 1870.0, 8.255,     -3.456,    -5.148,   2.720   },
	/*	20 */ {1870.0, 1875.0, 2.371,     -5.593,    3.011,    -0.914  },
	/*	21 */ {1875.0, 1880.0, -1.126,    -2.314,    0.269,    -0.039  },
	/*	22 */ {1880.0, 1885.0, -3.210,    -1.893,    0.152,    0.563   },
	/*	23 */ {1885.0, 1890.0, -4.388,    0.101,     1.842,    -1.438  },
	/*	24 */ {1890.0, 1895.0, -3.884,    -0.531,    -2.474,   1.871   },
	/*	25 */ {1895.0, 1900.0, -5.017,    0.134,     3.138,    -0.232  },
	/*	26 */ {1900.0, 1905.0, -1.977,    5.715,     2.443,    -1.257  },
	/*	27 */ {1905.0, 1910.0, 4.923,     6.828,     -1.329,   0.720   },
	/*	28 */ {1910.0, 1915.0, 11.142,    6.330,     0.831,    -0.825  },
	/*	29 */ {1915.0, 1920.0, 17.479,    5.518,     -1.643,   0.262   },
	/*	30 */ {1920.0, 1925.0, 21.617,    3.020,     -0.856,   0.008   },
	/*	31 */ {1925.0, 1930.0, 23.789,    1.333,     -0.831,   0.127   },
	/*	32 */ {1930.0, 1935.0, 24.418,    0.052,     -0.449,   0.142   },
	/*	33 */ {1935.0, 1940.0, 24.164,    -0.419,    -0.022,   0.702   },
	/*	34 */ {1940.0, 1945.0, 24.426,    1.645,     2.086,    -1.106  },
	/*	35 */ {1945.0, 1950.0, 27.050,    2.499,     -1.232,   0.614   },
	/*	36 */ {1950.0, 1953.0, 28.932,    1.127,     0.220,    -0.277  },
	/*	37 */ {1953.0, 1956.0, 30.002,    0.737,     -0.610,   0.631   },
	/*	38 */ {1956.0, 1959.0, 30.760,    1.409,     1.282,    -0.799  },
	/*	39 */ {1959.0, 1962.0, 32.652,    1.577,     -1.115,   0.507   },
	/*	40 */ {1962.0, 1965.0, 33.621,    0.868,     0.406,    0.199   }
};

// (SS) 2026-10-03 Provider of TT - TDB (seconds) used by getDeltaTByJPLHorizons(). It is installed by StelCore, which owns the
// manager of the JPL SPK kernels (*.bsp), so that StelUtils needs no access to StelApp/StelCore (unit tests have none).
// With no provider installed, or when it cannot supply the date, the old DE440T Linux file is used (and then 0).
static TTminusTDBProvider ttMinusTdbProvider;

void setTTminusTDBProvider(const TTminusTDBProvider& provider)
{
	ttMinusTdbProvider = provider;
}

// (SS) 2025-11-27 JPL Horizons algorithm for DeltaT - REVISED
// (SS) 2026-11-03 NEW REVISION of the JPL Horizons algorithm for DeltaT
// This new revision is based on refining how year fraction is computed, and how the polynomial
// coefficients are interpolated between the two end years of each spline row. The new revision has
// eliminated the +/- 70 msec (max) discrepancy between the two algorithms for the time range of 9999BC to 721BC,
// and the +/- 40 msec (max) discrepancy between the two algorithms for the time range of 721BC to 1962-01-20.
double getDeltaTByJPLHorizons(const double jDay)
{ 
	int year, month, day;

	getDateFromJulianDay(jDay, &year, &month, &day);
	double fractionDay     = jDay + 0.5 - std::floor(jDay + 0.5);

	double deltaT = 0.;

	// Limited years!
	year = qBound(-9998, year, 9999);

	// For this first time range of 9999BC to 721BC the algorithm is based
	// on a communication with Jon Giorgini (JPL) in 2025 November 12th.
	//
	// The predictions are based on a nominal parabola equation -10.0 + 31.4 * u^2
	// where u is in centuries from the nominal year 1825.0
	//
	// In order to smooth the transition at 721BC-01-01 00:00 which is the beginning of
	// Stephenson/Morrison cubic splines, JPL have adjusted the two coefficients slightly.
	// and the formula becomes (-10.0 - CNST) + COEF * u^2 with the following values:
	//
	// CNST = -75.620819624176
	// COEF =  31.351922681896
	//
	// Note that JPL Horizons app compute DeltaT = TDB - UT1, while Stellarium compute
	// DeltaT = TT - UT1. The difference between TDB and TT is negligible in this historical
	// time interval (less than 2 msec), and could be ignored.
	//
	// Finally, this algorithm is based on n_dot = -25.82"/cy/cy.
	// However JPL Horizons app provides DeltaT values using DE441 Ephemerides, which has a
	// slightly different estimate for n_dot, -25.936"/cy/cy. A first order correction for
	// this difference is taken care by the getMoonSecularAcceleration() itself called
	// within computeDeltaT() in the StelCore.cpp file.

	// (SS) 2026-11-02 JPL Horizons works in uniform time, not calendar years. The previous BASE_YEAR (1824.968046255,
	// an empirical adjustment of the nominal 1825.0) is replaced by the nominal epoch 1825-01-01 00:00 (JD 2387627.5)
	// with a uniform time scale. This approach is more consistent with the JPL Horizons app and the DE441 Ephemerides.
	// It has eliminated the +/- 70 msec (max) discrepancy between the two algorithms for the time range of 9999BC to 721BC,
	// the match is now within few microseconds. The new approach is also more consistent with the DE441 Ephemerides,
	// which uses a nominal year of 1825.0.

	const double CNST                = -75.620819624176;
	const double COEF                = 31.351922681896;
	constexpr double JD_NOMINAL_1825 = 2387627.5; // 1825-01-01 00:00 Gregorian

	// JD_UT >= -1930633.5 or 9999BC-03-20 00:00
	// JD_UT <   1458077.5 or  721BC-01-01 00:00
	// deltaT values correspond to DeltaT = TDB - UT1 in this time range.
	if (-1930633.5 <= jDay && jDay < 1458077.5)
	{
		const double u = (jDay - JD_NOMINAL_1825) / 36525.0;
		deltaT         = (-10.0 - CNST) + COEF * u * u;
	}

	// In this second time range from 721BC to 1962-01-20 the algorithm is based
	// on the cubic spline polynomials as given by Stephenson, Morrison, Hohenkerk & Zawilski (2020).
	// JD_UT >= 1458077.5 or 721BC-01-01 00:00
	// JD_UT <  2437684.0 or  1962-01-19 12:00
	// deltaT values correspond to DeltaT = TDB - UT1 in this time range.
	else if (1458077.5 <= jDay && jDay < 2437684.0) // (SS) 2026-Apr-04 : Adjusted upper bound to 2437684.0 to better match JPL Horizons app
	{
		// (SS) 2026-11-03 Horizons interpolates linearly in JD between 1 January 00:00 of the
		// first and last year of each spline row (Julian calendar to 1582, Gregorian after).
		// These findings has eliminated the +/- 40 msec (max) discrepancy between the two algorithms
		// for the time range of 721BC to 1962-01-20. The match is now within few microseconds.
		static constexpr std::size_t nRows = sizeof(StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15) /
		                              sizeof(StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[0]);
		static const std::array<double, nRows + 1> knotJD = []()
		{
			std::array<double, nRows + 1> k{};
			for (std::size_t r = 0; r < nRows; ++r)
				getJDFromDate(&k[r], static_cast<int>(StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[r][0]), 1, 1, 0, 0, 0.f);
			getJDFromDate(&k[nRows], static_cast<int>(StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[nRows - 1][1]), 1, 1, 0, 0, 0.f);
			return k;
		}();

		std::size_t i = 0;
		while (i + 1 < nRows && jDay >= knotJD[i + 1]) ++i;
		const double jdStart = knotJD[i];
		const double jdEnd   = knotJD[i + 1];
		const double t       = (jDay - jdStart) / (jdEnd - jdStart);

		deltaT = ((StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[i][5]  * t +
		           StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[i][4]) * t +
		           StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[i][3]) * t +
		           StephensonMorrisonHohenkerkZawilski2020DeltaTtableS15[i][2];
	}

	// In this last time range from 1962-01-20 to 9999-12-30 the algorithm computes
	// TDB - UTC = (TDB - TAI) + (TAI - UTC) =  (TDB - TT) + 32.184s + (TAI - UTC).
	// TT  - TDB is extracted from "de431t.bsp" available from the JPL FTP website.
	// TAI - UTC is the leap seconds. It is obtained from a call to eraDat() of the ERFA library.
	//
	// Note: Actually the code takes TT-TDB from the provider first (de431t.bsp by default)
	// then the DE440T Linux file "linux_p1550p2650.440t" if the .bsp file is not available, and 
	// finally fall back to 0, when none of the above are available.
	// 
	// Note : The linux_p1550p2650.440t file is valid from 1549 DEC 31 to 2650 JAN 25. That is
	// TT - TDB values are only available within this limited time range. Fortunately, we could
	// now use JPL file de431t.bsp which covers a time range up to year AD9999, and this way avoid to
	// fall back to a default value of 0.0s. This ephemeris file, however, seems to
	// import a slightly different series of TT - TDB values compared to JPL Horizons resulting
	// in differences up to 30 microseconds at AD9999. Such a difference is negligible for Stellarium,
	// but it is worth noting.
	//
	// Note: The leap seconds are only defined for dates after 1960-01-01 (JD 2436934.5) and
	// before 5 years after the release year of the SOFA library. Since the current release is 2023
	// the maximum year of this time range is effectively 2028.0. However iauDat() allows us to enter
	// dates up to 9999-12-30 00:00 if so desired. For date beyond 2028 we simply clamp the leap seconds
	// to the last known value of 37s (as of 2025-11-27). This is consistent with the behavior of
	// the JPL Horizons app.
	//
	// source: https://www.iausofa.org/2023-10-11c
	// source: https://ssd.jpl.nasa.gov/ftp/eph/planets/bsp/
	//
	// JD_UT >= 2437684.0 or 1962-01-19 12:00
	// JD_UT <  5373482.5 or 9999-12-30 00:00 <-- though see limitation above....
	//
	// DeltaT values correspond to DeltaT = TDB - UTC for the valid time range. To get
	// TDB - UT1 we need to subtract DUT1 = (UT1 - UTC). The DUT1 values are typically provided by
	// IERS bulletins and is of the order of +/- one second. JPL Horizons app do not
	// apply this correction, and we won't do it here neither.
	else if (2437684.0 <= jDay && jDay <= 5373482.5) // (SS) 2026-Apr-15 Change lower limit from 2437684.5 to 2437684.0 to be consistent with JPL Horizons app.
	{
		const int TTmTDB_id = 17; // TT - TDB (JPL ID)
		double xyz[6];
		double leapSeconds = 0.0;
		double TTmTDB      = 0.0;

		// (SS) 2026-10-03 First choice: TT - TDB, in seconds, from the SPK kernel selected in Stellarium (de431t.bsp by default, which covers
		// BC10000..AD10000) through the provider installed by StelCore. jDay is JD(UTC) rather than JD(TDB), which is harmless here:
		// TT - TDB changes by less than 4e-10 s per second, so the ~69 s offset is worth less than 3e-8 s.
		bool ttOK = ttMinusTdbProvider && ttMinusTdbProvider(jDay, TTmTDB);

		// Second choice, if no provider is installed or the kernel does not cover this date: get TT - TDB from the JPL DE440T
		// ephemerides file. The central body is not relevant. We use the Sun (id=11) by default.
		// TT - TDB is given in seconds in the first entry of the output array: xyz[0]
		if (!ttOK)
		{
			bool deOK = GetDe440Coor(jDay, TTmTDB_id, xyz, 11);
			if (deOK)
				TTmTDB = xyz[0];
			else
				TTmTDB = 0.0; // Fallback to zero if DE440T data is not available
		}

		// Track whether we've already warned about dubious years
		static bool warnedDubiousYear = false;

		// Call eraDat() to get leap seconds for the given date
		int status = eraDat(year, month, day, fractionDay, &leapSeconds);

		// Valid date range
		if (status == 0)
		{
			warnedDubiousYear = false; // reset flag when back in valid range
		}
		else if (status == 1) // Dubious year (warning, not fatal) for up to 5 years beyond 2023
		{
			if (!warnedDubiousYear)
			{
				qWarning("eraDat(): Dubious year %d - leap seconds clamped to 37s", year);
				warnedDubiousYear = true;
			}
			leapSeconds = 37.0; // Clamp leapSeconds to last EOP prediction of 37s. Consistent with JPL Horizons app behavior
		}
		else
		{
			Q_ASSERT_X(status != -1, "eraDat()", "Invalid year");
			Q_ASSERT_X(status != -2, "eraDat()", "Invalid month");
			Q_ASSERT_X(status != -3, "eraDat()", "Invalid day");
			Q_ASSERT_X(status != -4, "eraDat()", "Invalid fraction day");
			Q_ASSERT_X(status != -5, "eraDat()", "Internal error");
			qCritical("eraDat(): Invalid date or internal error (status=%d)", status);

			leapSeconds = std::numeric_limits<double>::quiet_NaN(); // Indicate a date or internal error by NaN
		}

		deltaT = 32.184 - TTmTDB + leapSeconds; // DeltaT = TDB - UTC, not TDB - UT1!
	}

	return deltaT;
}

// Implementation of algorithm by Morrison & Stephenson (2004, 2005) for DeltaT computation
double getDeltaTByMorrisonStephenson2004(const double jDay)
{
	double u=(jDay-2385800.0)/36525.0; // (1820-jan-0.5)
	return -20.0 + 32.0 * u*u;
}

// Implementation of algorithm by Reijs (2006) for DeltaT computation
double getDeltaTByReijs(const double jDay)
{
	double OffSetYear = (2385800.0 - jDay)/365.25;

	return ((1.8 * OffSetYear*OffSetYear/200 + 1443*3.76/(2*M_PI)*(std::cos(2*M_PI*OffSetYear/1443)-1))*365.25)/1000;
}

// Implementation of algorithm by Chapront, Chapront-Touze & Francou (1997) & Meeus (1998) for DeltaT computation
// 191 values in tenths of second for interpolation table 1620..2000, every 2nd year.
static const int MeeusDeltaTTable[] = { 1210, 1120, 1030, 950, 880, 820, 770, 720, 680, 630, 600, 560, 530, 510, 480,
					460, 440, 420, 400, 380, 350, 330, 310, 290, 260, 240, 220, 200, 180, 160, 140, 120, 110, 100,  90,  80,  70,  70,  70,  70, // before 1700
					70,  70,  80,  80,  90,  90,  90,  90,  90, 100, 100, 100, 100, 100, 100, 100, 100, 110, 110, 110, 110, 110, 120, 120, 120, // before 1750
					120, 130, 130, 130, 140, 140, 140, 140, 150, 150, 150, 150, 150, 160, 160, 160, 160, 160, 160, 160, 160, 150, 150, 140, 130, // before 1800
					131, 125, 122, 120, 120, 120, 120, 120, 120, 119, 116, 110, 102,  92,  82,  71,  62,  56,  54,  53,  54,  56,  59,  62,  65, // before 1850
					68,  71,  73,  75,  76,  77,  73,  62,  52,  27,  14, -12, -28, -38, -48, -55, -53, -56, -57, -59, -60, -63, -65, -62, -47, // before 1900
					-28,  -1,  26,  53,  77, 104, 133, 160, 182, 202, 211, 224, 235, 238, 243, 240, 239, 239, 237, 240, 243, 253, 262, 273, 282, // before 1950
					291, 300, 307, 314, 322, 331, 340, 350, 365, 383, 402, 422, 445, 465, 485, 505, 522, 538, 549, 558, 569, 583, 600, 616, 630, 650}; //closing: 2000
double getDeltaTByChaprontMeeus(const double jDay)
{
	int year, month, day;
	double deltaT = 0.;
	getDateFromJulianDay(jDay, &year, &month, &day);

	//const double u19=(jDay-2415020.0)/36525.0; // (1900-jan-0.5) Only for approx form.
	const double u20=(jDay-2451545.0)/36525.0; // (2000-jan-1.5)

	if (year<948)
		deltaT=(44.1*u20 +497.0)*u20+2177.0;
	else if (year<1620)
		deltaT=(25.3*u20 + 102.0)*u20+102.0;
	// The next terms are the short approximative formulae. But Meeus gives exact values, table, etc. for 1620..2000.
	//else if (year<1900)
	//        deltaT= ((((((((( 123563.95*u19 + 727058.63)*u19 + 1818961.41)*u19 + 2513807.78)*u19 + 2087298.89)*u19 + 1061660.75)*u19 +
	//                     324011.78)*u19 + 56282.84)*u19 + 5218.61)*u19 + 228.95)*u19 - 2.50;
	//else if (year<1997)
	//        deltaT= (((((((( 58353.42*u19 -232424.66)*u19 +372919.88)*u19 - 303191.19)*u19 + 124906.15)*u19 - 18756.33)*u19 - 2637.80)*u19 + 815.20)*u19 + 87.24)*u19 - 2.44;
	else if (year <2000)
	{
		double yeardec=yearFraction(year, month, day);
		int pos=(year-1620)/2; // this is a deliberate integer division! 2->1, 3->1, 4->2, 5->2 etc.
		deltaT= MeeusDeltaTTable[pos]+ (yeardec-(2*pos+1620))*0.5  *(MeeusDeltaTTable[pos+1]-MeeusDeltaTTable[pos]);
		deltaT /= 10.0;
	}
	else if (year<2100)
		deltaT=(25.3*u20 + 102.0)*u20+102.0 + 0.37*(year-2100);
	else // year > 2100
		deltaT=(25.3*u20 + 102.0)*u20+102.0;
	return deltaT;
}

// Implementation of algorithm by Montenbruck & Pfleger (2000) for DeltaT computation
// Their implementation explicitly returns 0 for out-of-range data, so must ours!
// Note: the polynomes do not form a well-behaved continuous line.
// The source of their data is likely the data table from Meeus, Astr. Alg. 1991.
double getDeltaTByMontenbruckPfleger(const double jDay)
{
	double deltaT = 0.;
	const double T=(jDay-2451545.)/36525.;
	double t;
	if (jDay<2387627.5 || jDay >=2453736.5) // ...1825-01-01 0:00 or 2006-01-01 0:00...
		deltaT=0.0;
	else if (jDay < 2396758.5) // 1850-01-01 0:00
	{
		t=T+1.75;
		deltaT=(( -572.3*t+413.9)*t  -80.8)*t +10.4;
	}
	else if (jDay < 2405889.5) // 1875-01-01 0:00
	{
		t=T+1.50;
		deltaT=((   18.8*t-358.4)*t  +46.3)*t + 6.6;
	}
	else if (jDay < 2415020.5) // 1900-01-01 0:00
	{
		t=T+1.25;
		deltaT=((  867.4*t-166.2)*t  -10.8)*t - 3.9;
	}
	else if (jDay < 2424151.5) // 1925-01-01 0:00
	{
		t=T+1.00;
		deltaT=((-1467.4*t+327.5)*t +114.1)*t - 2.6;
	}
	else if (jDay < 2433282.5) // 1950-01-01 0:00
	{
		t=T+0.75;
		deltaT=((  483.4*t - 8.2)*t  - 6.3)*t +24.2;
	}
	else if (jDay < 2442413.5) // 1975-01-01 0:00
	{
		t=T+0.50;
		deltaT=((  550.7*t - 3.8)*t  +32.5)*t +29.3;
	}
	else if (jDay < 2451545.5) // 2000-01-01 0:00
	{
		t=T+0.25;
		deltaT=(( 1516.7*t-570.5)*t +130.5)*t +45.3;
	}
	else if (jDay < 2453736.5) // 2006-01-01 0:00 [extrapolation from 2000]
	{
		t=T+0.5;
		deltaT=(( 1516.7*t-570.5)*t +130.5)*t +45.3;
	}

	return deltaT;
}

// Implementation of algorithm by Meeus & Simons (2000) for DeltaT computation
// Zero outside defined range 1620..2000!
double getDeltaTByMeeusSimons(const double jDay)
{
	int year, month, day;
	double u;	
	double deltaT = 0.0;
	getDateFromJulianDay(jDay, &year, &month, &day);
	const double ub=(jDay-2451545.0)/36525.0; // (2000-jan-1.5)

	if (year<1620)
		deltaT = 0.0;
	else if (year < 1690)
	{
		u = 3.45 + ub;
		deltaT = (((1244.0*u -454.0)*u + 50.0)*u -107.0)*u +40.3;
	}
	else if (year < 1770)
	{
		u = 2.70 + ub;
		deltaT = (((70.0*u -16.0)*u -1.0)*u +11.3)*u +10.2;
	}
	else if (year < 1820)
	{
		u = 2.05 + ub;
		deltaT = (((6.0*u +173.0)*u -22.0)*u -18.8)*u +14.7;
	}
	else if (year < 1870)
	{
		u = 1.55 + ub;
		deltaT = (((-1654.0*u -534.0)*u +111)*u +12.7)*u +5.7;
	}
	else if (year < 1900)
	{
		u = 1.15 + ub;
		deltaT = (((8234.0*u +101.0)*u +27.0)*u - 14.6)*u -5.8;
	}
	else if (year < 1940)
	{
		u = 0.80 + ub;
		deltaT = (((4441.0*u + 19.0)*u -443.0)*u +67.0)*u +21.4;
	}
	else if (year < 1990)
	{
		u = 0.35 + ub;
		deltaT = (((-1883.0*u -140.0)*u +189.0)*u +74.0)*u +36.2;
	}
	else if (year <= 2000)
	{
		u = 0.05 + ub;
		deltaT = ((-5034.0*u -188.0)*u +82.0)*u +60.8;
	}

	return deltaT;
}

// Implementation of algorithm by Reingold & Dershowitz (Cal. Calc. 1997, 2001, 2007, 2018, Cal. Tab. 2002) for DeltaT computation.
// Created as yet another multi-segment polynomial fit through the table in Meeus: Astronomical Algorithms (1991).
// Note that only the Third edition (2007) adds the 1700-1799 term.
// Note that only the ultimate edition (2018) adds the -500..1699 and 2006..2150 terms.
// More efficient reimplementation with stricter adherence to the source.
double getDeltaTByReingoldDershowitz(const double jDay)
{
	int year, month, day;	
	getDateFromJulianDay(jDay, &year, &month, &day);
	// R&D don't use a float-fraction year, but explicitly only the integer year! And R&D use a proleptic Gregorian year before 1582.
	// We cannot do that, but the difference is negligible.
	double deltaT=0.0; // If it returns 0, there is a bug!

	if ((year>= 2051) && (year <= 2150))
	{
		// [2051..2150]
		const double x = (year-1820)/100.;
		deltaT = -20 + 32*x*x + 0.5628*(2150-year);
	}
	else if ((year >= 1987) && (year <= 2050))
	{
		const int y2000 = year-2000;
		if (year>=2006) // [2006..2050]
		{
			deltaT = ((0.005589*y2000 + 0.32217)*y2000 + 62.92);
		}
		else  // [1987..2005]
		{
			deltaT = (((((0.00002373599*y2000 + 0.000651814)*y2000 + 0.0017275)*y2000 - 0.060374)*y2000 + 0.3345)*y2000 + 63.86);
		}
	}
	else if ((year >= 1800) && (year <= 1986))
	{
		const double c = (getFixedFromGregorian(year, 7, 1)-getFixedFromGregorian(1900, 1, 1))/36525.;
		if (year >= 1900) // [1900..1986]
		{
			deltaT = ((((((-0.212591*c + 0.677066)*c - 0.861938)*c + 0.553040)*c - 0.181133)*c + 0.025184)*c + 0.000297)*c - 0.00002;
		}
		else    // [1800..1899]
		{
			deltaT = (((((((((2.043794*c + 11.636204)*c + 28.316289)*c + 38.291999)*c + 31.332267)*c + 15.845535)*c + 4.867575)*c + 0.865736)*c + 0.083563)*c + 0.003844)*c - 0.000009;
		}
		deltaT *= 86400.; // convert to seconds
	}
	else if ((year>=1700) && (year<=1799))
	{
		// [1700..1799]
		const int y1700 = year-1700;
		deltaT = (((-0.0000266484*y1700 + 0.003336121)*y1700 - 0.005092142)*y1700 + 8.118780842);
	}
	else if ((year>=1600) && (year<=1699))
	{
		// [1600..1699]
		const int y1600 = year-1600;
		deltaT = (((0.000140272128*y1600 - 0.01532)*y1600 - 0.9808)*y1600 + 120.);
	}
	else if ((year>=500) && (year<=1599))
	{
		// [500..1599]
		const double y1000 = (year-1000)/100.;
		deltaT = ((((((0.0083572073*y1000 - 0.005050998)*y1000 - 0.8503463)*y1000 + 0.319781)*y1000 + 71.23472)*y1000 - 556.01)*y1000 + 1574.2);
	}
	else if ((year>-500) && (year<500))
	{
		// (-500..500)
		const double y0 = year/100.;
		deltaT = ((((((0.0090316521*y0 + 0.022174192)*y0 - 0.1798452)*y0 - 5.952053)*y0 + 33.78311)*y0 - 1014.41)*y0 + 10583.6);
	}
	else
	{
		// otherwise
		const double x = (year-1820)/100.;
		deltaT = (-20 + 32*x*x);
	}

	return deltaT;
}

// Implementation of algorithm by Banjevic (2006) for DeltaT computation.
double getDeltaTByBanjevic(const double jDay)
{
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);
	double u, c;

	// Limited years!
	year=qBound(-2020, year, 1620);

	if (year<=-700)
	{
		u = (jDay-2378496.0)/36525.0; // 1800.0=1800-jan-0.5=2378496.0
		c = 30.86;
	}
	else //  if (year>-700 && year<=1620)
	{
		u = (jDay-2385800.0)/36525.0; // 1820.0=1820-jan-0.5=2385800.0
		c = 31;
	}

	return c*u*u;
}

// Implementation of algorithm by Islam, Sadiq & Qureshi (2008 + revisited 2013) for DeltaT computation.
double getDeltaTByIslamSadiqQureshi(const double jDay)
{
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);
	double deltaT; // Return deltaT for the edge year outside valid range.
	double u, ub;

	// Limited years: Apply border values!
	//year=qBound(1620, year, 2007);
	if (year<1620)
	{
		const double j1620=qDateTimeToJd(QDateTime(QDate(1620, 1, 1), QTime(0, 0, 0), QTimeZone(0)));
		ub=(j1620-2454101.0)/36525.0;
	}
	else if (year>2007)
	{
		const double j2008=qDateTimeToJd(QDateTime(QDate(2008, 1, 1), QTime(0, 0, 0), QTimeZone(0)));
		ub=(j2008-2454101.0)/36525.0;
	}
	else
		ub=(jDay-2454101.0)/36525.0; // (2007-jan-0.5)

	if (year <= 1698)
	{
		u = 3.48 + ub;
		deltaT = (((1162.805 * u - 273.116) * u + 14.523) * u - 105.262) * u + 38.067;
	}
	else if (year <= 1806)
	{
		u = 2.545 + ub;
		deltaT = (((-71.724 * u - 39.048) * u + 7.591) * u + 13.893) * u + 13.759;
	}
	else if (year <= 1872)
	{
		u = 1.675 + ub;
		deltaT = (((-1612.55 * u - 157.977) * u + 161.524) * u - 3.654) * u + 5.859;
	}
	else if (year <= 1906)
	{
		u = 1.175 + ub;
		deltaT = (((6250.501 * u + 1006.463) * u + 139.921) * u - 2.732) * u - 6.203;
	}
	else if (year <= 1953)
	{
		// revised 2013 per email
		u = 0.77 + ub;
		deltaT = (((-390.785 * u + 901.514) * u - 88.044) * u + 8.997) * u + 24.006;
	}
	else //if (year <= 2007)
	{
		// revised 2013 per email
		u = 0.265 + ub;
		deltaT = (((1314.759 * u - 296.018) * u - 101.898) * u + 88.659) * u + 49.997;
	}

	return deltaT;
}

// Implementation of polynomial approximation of time period 1620-2013 for DeltaT by M. Khalid, Mariam Sultana and Faheem Zaidi (2014).
double getDeltaTByKhalidSultanaZaidi(const double jDay)
{
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);
	//double a0, a1, a2, a3, a4;
	const double k[9] ={     3.670,    3.120,    2.495,     1.925,     1.525,    1.220,     0.880,     0.455,      0.115};
	const double a0[9]={    76.541,   10.872,   13.480,    12.584,     6.364,   -5.058,    13.392,    30.782,     55.281};
	const double a1[9]={  -253.532,  -40.744,   13.075,     1.929,    11.004,   -1.701,   128.592,    34.348,     91.248};
	const double a2[9]={   695.901,  236.890,    8.635,    60.896,   407.776,  -46.403,  -279.165,    46.452,     87.202};
	const double a3[9]={ -1256.982, -351.537,   -3.307, -1432.216, -4168.394, -866.171, -1282.050,  1295.550,  -3092.565};
	const double a4[9]={   627.152,   36.612, -128.294,  3129.071,  7561.686, 5917.585,  4039.490, -3210.913,   8255.422};
	int i;
	// Limited years! Deliver border values.
	year=qBound(1620, year, 2013);

	if (year<=1672)
		i=0;
	else if (year<=1729)
		i=1;
	else if (year<=1797)
		i=2;
	else if (year<=1843)
		i=3;
	else if (year<=1877)
		i=4;
	else if (year<=1904)
		i=5;
	else if (year<=1945)
		i=6;
	else if (year<=1989)
		i=7;
	else // if (year<=2013)
		i=8;

	double u = k[i] + (year - 2000.)/100.; // Avoid possible wrong calculations!

	return (((a4[i]*u + a3[i])*u + a2[i])*u + a1[i])*u + a0[i];
}

static const double StephensonMorrisonHohenkerk2016DeltaTtableS15[58][6]={
// Table S15: The Polynomial Coefficients for DT -720.0 to 2019.0   v. 2020
// Source: http://astro.ukho.gov.uk/nao/lvm/Table-S15.2020.txt
//	Row         Years                  Polynomial Coefficients
//	  i      K_i     K_{i+1}        a_0         a_1         a_2         a_3
//	- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
/*       1 */  { -720.0,    -100.0,   20371.848,   -9999.586,     776.247,     409.160 },
/* 	 2 */  { -100.0,     400.0,   11557.668,   -5822.270,    1303.151,    -503.433 },
/*	 3 */  {  400.0,    1000.0,    6535.116,   -5671.519,    -298.291,    1085.087 },
/*	 4 */  { 1000.0,    1150.0,    1650.393,    -753.210,     184.811,     -25.346 },
/*	 5 */  { 1150.0,    1300.0,    1056.647,    -459.628,     108.771,     -24.641 },
/*	 6 */  { 1300.0,    1500.0,     681.149,    -421.345,      61.953,     -29.414 },
/*	 7 */  { 1500.0,    1600.0,     292.343,    -192.841,      -6.572,      16.197 },
/*	 8 */  { 1600.0,    1650.0,     109.127,     -78.697,      10.505,       3.018 },
/*	 9 */  { 1650.0,    1720.0,      43.952,     -68.089,      38.333,      -2.127 },
/*	10 */  { 1720.0,    1800.0,      12.068,       2.507,      41.731,     -37.939 },
/*	11 */  { 1800.0,    1810.0,      18.367,      -3.481,      -1.126,       1.918 },
/*	12 */  { 1810.0,    1820.0,      15.678,       0.021,       4.629,      -3.812 },
/*	13 */  { 1820.0,    1830.0,      16.516,      -2.157,      -6.806,       3.250 },
/*	14 */  { 1830.0,    1840.0,      10.804,      -6.018,       2.944,      -0.096 },
/*	15 */  { 1840.0,    1850.0,       7.634,      -0.416,       2.658,      -0.539 },
/*	16 */  { 1850.0,    1855.0,       9.338,       1.642,       0.261,      -0.883 },
/*	17 */  { 1855.0,    1860.0,      10.357,      -0.486,      -2.389,       1.558 },
/*	18 */  { 1860.0,    1865.0,       9.040,      -0.591,       2.284,      -2.477 },
/*	19 */  { 1865.0,    1870.0,       8.255,      -3.456,      -5.148,       2.720 },
/*	20 */  { 1870.0,    1875.0,       2.371,      -5.593,       3.011,      -0.914 },
/*	21 */  { 1875.0,    1880.0,      -1.126,      -2.314,       0.269,      -0.039 },
/*	22 */  { 1880.0,    1885.0,      -3.210,      -1.893,       0.152,       0.563 },
/*	23 */  { 1885.0,    1890.0,      -4.388,       0.101,       1.842,      -1.438 },
/*	24 */  { 1890.0,    1895.0,      -3.884,      -0.531,      -2.474,       1.871 },
/*	25 */  { 1895.0,    1900.0,      -5.017,       0.134,       3.138,      -0.232 },
/*	26 */  { 1900.0,    1905.0,      -1.977,       5.715,       2.443,      -1.257 },
/*	27 */  { 1905.0,    1910.0,       4.923,       6.828,      -1.329,       0.720 },
/*	28 */  { 1910.0,    1915.0,      11.142,       6.330,       0.831,      -0.825 },
/*	29 */  { 1915.0,    1920.0,      17.479,       5.518,      -1.643,       0.262 },
/*	30 */  { 1920.0,    1925.0,      21.617,       3.020,      -0.856,       0.008 },
/*	31 */  { 1925.0,    1930.0,      23.789,       1.333,      -0.831,       0.127 },
/*	32 */  { 1930.0,    1935.0,      24.418,       0.052,      -0.449,       0.142 },
/*	33 */  { 1935.0,    1940.0,      24.164,      -0.419,      -0.022,       0.702 },
/*	34 */  { 1940.0,    1945.0,      24.426,       1.645,       2.086,      -1.106 },
/*	35 */  { 1945.0,    1950.0,      27.050,       2.499,      -1.232,       0.614 },
/*	36 */  { 1950.0,    1953.0,      28.932,       1.127,       0.220,      -0.277 },
/*	37 */  { 1953.0,    1956.0,      30.002,       0.737,      -0.610,       0.631 },
/*	38 */  { 1956.0,    1959.0,      30.760,       1.409,       1.282,      -0.799 },
/*	39 */  { 1959.0,    1962.0,      32.652,       1.577,      -1.115,       0.507 },
/*	40 */  { 1962.0,    1965.0,      33.621,       0.868,       0.406,       0.199 },
/*	41 */  { 1965.0,    1968.0,      35.093,       2.275,       1.002,      -0.414 },
/*	42 */  { 1968.0,    1971.0,      37.956,       3.035,      -0.242,       0.202 },
/*	43 */  { 1971.0,    1974.0,      40.951,       3.157,       0.364,      -0.229 },
/*	44 */  { 1974.0,    1977.0,      44.244,       3.199,      -0.323,       0.172 },
/*	45 */  { 1977.0,    1980.0,      47.291,       3.069,       0.193,      -0.192 },
/*	46 */  { 1980.0,    1983.0,      50.361,       2.878,      -0.384,       0.081 },
/*	47 */  { 1983.0,    1986.0,      52.936,       2.354,      -0.140,      -0.165 },
/*	48 */  { 1986.0,    1989.0,      54.984,       1.577,      -0.637,       0.448 },
/*	49 */  { 1989.0,    1992.0,      56.373,       1.648,       0.708,      -0.276 },
/*	50 */  { 1992.0,    1995.0,      58.453,       2.235,      -0.121,       0.110 },
/*	51 */  { 1995.0,    1998.0,      60.678,       2.324,       0.210,      -0.313 },
/*	52 */  { 1998.0,    2001.0,      62.898,       1.804,      -0.729,       0.109 },
/*	53 */  { 2001.0,    2004.0,      64.083,       0.674,      -0.402,       0.199 },
/*	54 */  { 2004.0,    2007.0,      64.553,       0.466,       0.194,      -0.017 },
/*	55 */  { 2007.0,    2010.0,      65.197,       0.804,       0.144,      -0.084 },
/*	56 */  { 2010.0,    2013.0,      66.061,       0.839,      -0.109,       0.128 },
/*	57 */  { 2013.0,    2016.0,      66.920,       1.007,       0.277,      -0.095 },
/*	58 */  { 2016.0,    2019.0,      68.109,       1.277,      -0.007,      -0.139 }
};
double getDeltaTByStephensonMorrisonHohenkerk2016(const double jDay)
{
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);
	double y=yearFraction(year, month, day);
	if ((y<-720.) || (y>2019.))
	{
		double fact=(y-1825.0)/100.;
		//return -320.0+32.5*fact*fact;
		return -10+31.4*fact*fact;
	}
	int i=0;
	while (StephensonMorrisonHohenkerk2016DeltaTtableS15[i][1]<y) i++;
	Q_ASSERT(i<58);
	double t=(y-StephensonMorrisonHohenkerk2016DeltaTtableS15[i][0]) / (StephensonMorrisonHohenkerk2016DeltaTtableS15[i][1]-StephensonMorrisonHohenkerk2016DeltaTtableS15[i][0]);
	return ((StephensonMorrisonHohenkerk2016DeltaTtableS15[i][5]*t + StephensonMorrisonHohenkerk2016DeltaTtableS15[i][4])*t
		+ StephensonMorrisonHohenkerk2016DeltaTtableS15[i][3])*t + StephensonMorrisonHohenkerk2016DeltaTtableS15[i][2];
}

// (SS) 2025-11-27 Implementation of secular acceleration of the Moon - REVISED
// Note: useDE43x and useDE44x are mutually exclusive; if both are true, useDE44x takes precedence.
// IMPORTANT NOTE: The secular acceleration formula is not valid after 1955.5 (start of atomic time).
//                 It must return 0.0 in that case.
// TODO: Evaluate impact on previous DeltaT calculations!
//
// (SS) 2026-11-03 NEW REVISION: yearFractionValue is computed directly from jDay. There is no need to
// compute year, month, day and fractionDay anymore.
//
// Adressing the TODO of 2025-11-27: The change shifts the argument of this correction by up to
// about 12 days for dates in the Julian era, for every caller. My earlier estimate of “about 8 ms
// at ±10,000 years” assumed nd differs from DE441 by 0.116 (the DE431 case). For other algorithms the
// gap in nd (the lunar secular acceleration they assume) can be up to about 2 (for example, ELP2000
// at −23.89 against DE441 at −25.936). The shift in ΔT then scales up to roughly 0.1 s at ±10,000 years
// and a few ms at ±3,000 years. That is still negligible compared with the minutes of uncertainty
// those algorithms have there.
double getMoonSecularAcceleration(const double jDay, const double nd, const bool useDE43x, const bool useDE44x)
{
	double yearFractionValue;
	yearFractionValue = 2000.0 + (jDay - 2451545.0) / 365.25; // uniform Julian years from J2000

	// Secular acceleration formula is not valid after 1955.5 (start of atomic time)
	if (yearFractionValue > 1955.5) return 0.0;

	double t     = (yearFractionValue - 1955.5);
	double ephND = 0.0;

	// n.dot for secular acceleration of the Moon in ELP2000-82B : -23.8946 "/cy/cy
	// n.dot for secular acceleration of the Moon in DE43x       : -25.82 "/cy/cy
	// n.dot for secular acceleration of the Moon in DE44x       : -25.936 "/cy/cy
	if (useDE44x)
		ephND = -25.936;
	else if (useDE43x)
		ephND = -25.82;
	else
		ephND = -23.8946;

	return -0.910719406E-04 * (ephND - nd) * t * t; // value -0.910719406E-04 provided by Jon Giorgini (JPL)
}

double getDeltaTStandardError(const double jDay)
{
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);

	double sigma = -1.;

	if (-1000 <= year && year <= 1600)
	{
		double cDiff1820= (jDay-2385800.0)/36525.0; //    1820.0=1820-jan-0.5=2385800.0
		// sigma = std::pow((yeardec-1820.0)/100,2); // sigma(DeltaT) = 0.8*u^2
		sigma = 0.8 * cDiff1820 * cDiff1820;
	}
	return sigma;
}

// Current table contains interpolated data of original table by Spencer Jones, H., "The Rotation of the Earth, and the Secular
// Accelerations of the Sun, Moon and Planets", Monthly Notices of the Royal Astronomical Society, 99 (1939), 541-558
// [http://adsabs.harvard.edu/abs/1939MNRAS..99..541S] see Table I.
static const double MoonFluctuationTable[2555] = {
	-12.720, -12.691, -12.662, -12.632, -12.603, -12.574, -12.545, -12.516, -12.486, -12.457, -12.428, -12.399, -12.369, -12.340,
	-12.311, -12.282, -12.253, -12.223, -12.194, -12.165, -12.136, -12.107, -12.077, -12.048, -12.019, -11.990, -11.960, -11.931,
	-11.902, -11.873, -11.843, -11.814, -11.785, -11.756, -11.726, -11.697, -11.668, -11.639, -11.609, -11.580, -11.551, -11.522,
	-11.492, -11.463, -11.434, -11.404, -11.375, -11.346, -11.317, -11.287, -11.258, -11.229, -11.199, -11.170, -11.141, -11.111,
	-11.082, -11.053, -11.023, -10.994, -10.965, -10.935, -10.906, -10.877, -10.847, -10.818, -10.788, -10.759, -10.730, -10.700,
	-10.671, -10.641, -10.612, -10.583, -10.553, -10.524, -10.494, -10.465, -10.435, -10.406, -10.376, -10.347, -10.317, -10.288,
	-10.258, -10.229, -10.199, -10.170, -10.140, -10.111, -10.081, -10.052, -10.022, -09.993, -09.963, -09.934, -09.904, -09.874,
	-09.845, -09.815, -09.786, -09.756, -09.726, -09.697, -09.667, -09.637, -09.608, -09.578, -09.548, -09.519, -09.489, -09.459,
	-09.430, -09.400, -09.370, -09.340, -09.311, -09.281, -09.251, -09.221, -09.191, -09.162, -09.132, -09.102, -09.072, -09.042,
	-09.013, -08.983, -08.953, -08.923, -08.893, -08.863, -08.833, -08.803, -08.773, -08.743, -08.713, -08.683, -08.653, -08.623,
	-08.593, -08.563, -08.533, -08.503, -08.473, -08.443, -08.413, -08.383, -08.353, -08.323, -08.293, -08.263, -08.232, -08.202,
	-08.172, -08.142, -08.112, -08.082, -08.051, -08.021, -07.991, -07.961, -07.930, -07.900, -07.870, -07.839, -07.809, -07.779,
	-07.748, -07.718, -07.688, -07.657, -07.627, -07.596, -07.566, -07.535, -07.505, -07.474, -07.444, -07.413, -07.383, -07.352,
	-07.322, -07.291, -07.261, -07.230, -07.199, -07.169, -07.138, -07.107, -07.077, -07.046, -07.015, -06.985, -06.954, -06.923,
	-06.892, -06.862, -06.831, -06.800, -06.769, -06.738, -06.707, -06.676, -06.646, -06.615, -06.584, -06.553, -06.522, -06.491,
	-06.460, -06.429, -06.398, -06.367, -06.336, -06.304, -06.273, -06.242, -06.211, -06.180, -06.149, -06.118, -06.086, -06.055,
	-06.024, -05.993, -05.961, -05.930, -05.899, -05.867, -05.836, -05.805, -05.773, -05.742, -05.710, -05.679, -05.647, -05.616,
	-05.584, -05.553, -05.521, -05.490, -05.458, -05.426, -05.395, -05.363, -05.331, -05.300, -05.268, -05.236, -05.204, -05.173,
	-05.141, -05.109, -05.077, -05.045, -05.013, -04.982, -04.950, -04.918, -04.886, -04.854, -04.822, -04.790, -04.758, -04.726,
	-04.693, -04.661, -04.629, -04.597, -04.565, -04.533, -04.500, -04.468, -04.436, -04.404, -04.371, -04.339, -04.307, -04.274,
	-04.242, -04.209, -04.177, -04.144, -04.112, -04.079, -04.047, -04.014, -03.982, -03.949, -03.916, -03.884, -03.851, -03.818,
	-03.785, -03.753, -03.720, -03.687, -03.654, -03.621, -03.588, -03.556, -03.523, -03.490, -03.457, -03.424, -03.391, -03.357,
	-03.324, -03.291, -03.258, -03.225, -03.192, -03.158, -03.125, -03.092, -03.058, -03.025, -02.992, -02.958, -02.925, -02.891,
	-02.858, -02.824, -02.791, -02.757, -02.723, -02.690, -02.656, -02.622, -02.589, -02.555, -02.521, -02.487, -02.453, -02.419,
	-02.385, -02.351, -02.317, -02.283, -02.249, -02.215, -02.181, -02.147, -02.112, -02.078, -02.044, -02.009, -01.975, -01.941,
	-01.906, -01.872, -01.837, -01.803, -01.768, -01.733, -01.699, -01.664, -01.629, -01.594, -01.559, -01.525, -01.490, -01.455,
	-01.420, -01.385, -01.350, -01.315, -01.279, -01.244, -01.209, -01.174, -01.138, -01.103, -01.068, -01.032, -00.997, -00.961,
	-00.926, -00.890, -00.854, -00.819, -00.783, -00.747, -00.711, -00.675, -00.639, -00.603, -00.567, -00.531, -00.495, -00.459,
	-00.423, -00.387, -00.350, -00.314, -00.278, -00.241, -00.205, -00.168, -00.132, -00.095, -00.058, -00.022,  00.015,  00.052,
	 00.089,  00.126,  00.163,  00.200,  00.237,  00.274,  00.311,  00.348,  00.385,  00.423,  00.460,  00.497,  00.535,  00.572,
	 00.610,  00.647,  00.685,  00.723,  00.761,  00.798,  00.836,  00.874,  00.912,  00.950,  00.988,  01.026,  01.065,  01.103,
	 01.141,  01.180,  01.218,  01.257,  01.295,  01.334,  01.372,  01.411,  01.450,  01.489,  01.527,  01.566,  01.605,  01.644,
	 01.683,  01.723,  01.762,  01.801,  01.840,  01.880,  01.919,  01.959,  01.998,  02.038,  02.078,  02.117,  02.157,  02.197,
	 02.237,  02.277,  02.317,  02.357,  02.397,  02.437,  02.478,  02.518,  02.558,  02.598,  02.639,  02.679,  02.720,  02.760,
	 02.800,  02.841,  02.881,  02.922,  02.962,  03.003,  03.043,  03.084,  03.124,  03.165,  03.205,  03.246,  03.286,  03.326,
	 03.367,  03.407,  03.448,  03.488,  03.528,  03.568,  03.609,  03.649,  03.689,  03.729,  03.769,  03.809,  03.849,  03.889,
	 03.929,  03.968,  04.008,  04.048,  04.087,  04.127,  04.166,  04.205,  04.245,  04.284,  04.323,  04.362,  04.401,  04.440,
	 04.478,  04.517,  04.555,  04.594,  04.632,  04.670,  04.708,  04.746,  04.784,  04.822,  04.859,  04.896,  04.934,  04.971,
	 05.008,  05.045,  05.082,  05.118,  05.155,  05.191,  05.227,  05.263,  05.299,  05.334,  05.370,  05.405,  05.440,  05.475,
	 05.510,  05.545,  05.579,  05.613,  05.647,  05.681,  05.715,  05.748,  05.782,  05.815,  05.848,  05.880,  05.913,  05.945,
	 05.977,  06.009,  06.040,  06.072,  06.103,  06.134,  06.165,  06.195,	 06.226,  06.256,  06.286,  06.315,  06.345,  06.374,
	 06.404,  06.433,  06.461,  06.490,  06.519,  06.547,  06.575,  06.603,  06.631,  06.659,  06.686,  06.713,  06.741,  06.768,
	 06.794,  06.821,  06.848,  06.874,  06.900,  06.927,  06.953,  06.979,  07.004,  07.030,  07.055,  07.081,  07.106,  07.131,
	 07.156,  07.181,  07.206,  07.231,  07.255,  07.280,  07.304,  07.329,  07.353,  07.377,  07.401,  07.425,  07.449,  07.472,
	 07.496,  07.520,  07.543,  07.567,  07.590,  07.613,  07.637,  07.660,  07.683,  07.706,  07.729,  07.752,  07.775,  07.798,
	 07.820,  07.843,  07.866,  07.889,  07.911,  07.934,  07.956,  07.979,  08.002,  08.024,  08.047,  08.069,  08.092,  08.114,
	 08.136,  08.159,  08.181,  08.204,  08.226,  08.248,  08.271,  08.293,  08.316,  08.338,  08.361,  08.383,  08.406,  08.428,
	 08.451,  08.473,  08.496,  08.518,  08.541,  08.564,  08.587,  08.609,  08.632,  08.655,  08.678,  08.700,  08.723,  08.746,
	 08.769,  08.792,  08.815,  08.838,  08.861,  08.884,  08.907,  08.930,  08.953,  08.976,  09.000,  09.023,  09.046,  09.069,
	 09.092,  09.115,  09.139,  09.162,  09.185,  09.208,  09.231,  09.255,  09.278,  09.301,  09.325,  09.348,  09.371,  09.394,
	 09.418,  09.441,  09.464,  09.488,  09.511,  09.534,  09.558,  09.581,  09.604,  09.628,  09.651,  09.674,  09.698,  09.721,
	 09.744,  09.768,  09.791,  09.814,  09.837,  09.861,  09.884,  09.907,  09.930,  09.954,  09.977,  10.000,  10.023,  10.047,
	 10.070,  10.093,  10.116,  10.139,  10.162,  10.185,  10.209,  10.232,  10.255,  10.278,  10.301,  10.324,  10.347,  10.370,
	 10.393,  10.415,  10.438,  10.461,  10.484,  10.507,  10.530,  10.552,  10.575,  10.598,  10.621,  10.643,  10.666,  10.688,
	 10.711,  10.734,  10.756,  10.779,  10.801,  10.824,  10.846,  10.868,  10.891,  10.913,  10.935,  10.958,  10.980,  11.002,
	 11.024,  11.047,  11.069,  11.091,  11.113,  11.135,  11.157,  11.179,	 11.201,  11.223,  11.245,  11.266,  11.288,  11.310,
	 11.332,  11.353,  11.375,  11.397,  11.418,  11.440,  11.462,  11.483,  11.504,  11.526,  11.547,  11.569,  11.590,  11.611,
	 11.632,  11.654,  11.675,  11.696,  11.717,  11.738,  11.759,  11.780,  11.801,  11.822,  11.843,  11.863,  11.884,  11.905,
	 11.926,  11.946,  11.967,  11.987,  12.008,  12.028,  12.049,  12.069,  12.089,  12.110,  12.130,  12.150,  12.170,  12.190,
	 12.210,  12.230,  12.250,  12.270,  12.290,  12.310,  12.330,  12.349,  12.369,  12.389,  12.408,  12.428,  12.447,  12.467,
	 12.486,  12.505,  12.525,  12.544,  12.563,  12.582,  12.601,  12.620,  12.639,  12.658,  12.677,  12.696,  12.714,  12.733,
	 12.752,  12.770,  12.789,  12.807,  12.826,  12.844,  12.862,  12.881,  12.899,  12.917,  12.935,  12.953,  12.971,  12.989,
	 13.007,  13.025,  13.042,  13.060,  13.078,  13.095,  13.113,  13.130,  13.148,  13.165,  13.182,  13.199,  13.216,  13.234,
	 13.251,  13.267,  13.284,  13.301,  13.318,  13.335,  13.351,  13.368,  13.384,  13.401,  13.417,  13.433,  13.450,  13.466,
	 13.482,  13.498,  13.514,  13.530,  13.546,  13.561,  13.577,  13.593,  13.608,  13.624,  13.639,  13.654,  13.670,  13.685,
	 13.700,  13.715,  13.730,  13.745,  13.760,  13.775,  13.789,  13.804,  13.818,  13.833,  13.847,  13.861,  13.876,  13.890,
	 13.904,  13.918,  13.932,  13.946,  13.959,  13.973,  13.986,  14.000,  14.013,  14.027,  14.040,  14.053,  14.066,  14.079,
	 14.092,  14.105,  14.117,  14.130,  14.142,  14.155,  14.167,  14.179,  14.192,  14.204,  14.216,  14.227,  14.239,  14.251,
	 14.262,  14.274,  14.285,  14.296,  14.308,  14.319,  14.330,  14.341,  14.351,  14.362,  14.373,  14.383,  14.394,  14.404,
	 14.414,  14.424,  14.434,  14.444,  14.454,  14.463,  14.473,  14.482,  14.492,  14.501,  14.510,  14.519,  14.528,  14.537,
	 14.545,  14.554,  14.562,  14.571,  14.579,  14.587,  14.595,  14.603,	 14.610,  14.618,  14.626,  14.633,  14.640,  14.647,
	 14.654,  14.661,  14.668,  14.675,  14.681,  14.688,  14.694,  14.700,  14.706,  14.712,  14.718,  14.724,  14.730,  14.735,
	 14.740,  14.745,  14.751,  14.755,  14.760,  14.765,  14.770,  14.774,  14.778,  14.782,  14.786,  14.790,  14.794,  14.798,
	 14.801,  14.805,  14.808,  14.811,  14.814,  14.817,  14.819,  14.822,  14.824,  14.826,  14.829,  14.831,  14.832,  14.834,
	 14.836,  14.837,  14.838,  14.839,  14.840,  14.841,  14.842,  14.842,  14.843,  14.843,  14.843,  14.843,  14.843,  14.843,
	 14.842,  14.841,  14.841,  14.840,  14.839,  14.837,  14.836,  14.834,  14.833,  14.831,  14.829,  14.827,  14.824,  14.822,
	 14.819,  14.817,  14.814,  14.811,  14.807,  14.804,  14.800,  14.797,  14.793,  14.789,  14.785,  14.780,  14.776,  14.771,
	 14.766,  14.761,  14.756,  14.751,  14.746,  14.740,  14.734,  14.728,  14.722,  14.716,  14.709,  14.703,  14.696,  14.689,
	 14.682,  14.675,  14.667,  14.660,  14.652,  14.644,  14.636,  14.628,  14.619,  14.611,  14.602,  14.593,  14.584,  14.575,
	 14.565,  14.555,  14.546,  14.536,  14.526,  14.515,  14.505,  14.494,  14.483,  14.472,  14.461,  14.450,  14.438,  14.427,
	 14.415,  14.403,  14.391,  14.379,  14.366,  14.354,  14.341,  14.329,  14.316,  14.303,  14.289,  14.276,  14.263,  14.249,
	 14.235,  14.222,  14.208,  14.194,  14.179,  14.165,  14.151,  14.136,  14.122,  14.107,  14.092,  14.077,  14.062,  14.047,
	 14.032,  14.017,  14.001,  13.986,  13.970,  13.955,  13.939,  13.923,  13.908,  13.892,  13.876,  13.860,  13.843,  13.827,
	 13.811,  13.795,  13.778,  13.762,  13.745,  13.729,  13.712,  13.695,  13.679,  13.662,  13.645,  13.628,  13.612,  13.595,
	 13.578,  13.561,  13.544,  13.527,  13.510,  13.493,  13.476,  13.459,  13.441,  13.424,  13.407,  13.390,  13.373,  13.356,
	 13.338,  13.321,  13.304,  13.287,  13.270,  13.253,  13.236,  13.218,	 13.201,  13.184,  13.167,  13.150,  13.133,  13.116,
	 13.099,  13.082,  13.065,  13.048,  13.031,  13.014,  12.998,  12.981,  12.964,  12.947,  12.931,  12.914,  12.897,  12.881,
	 12.864,  12.847,  12.831,  12.814,  12.798,  12.781,  12.765,  12.748,  12.732,  12.716,  12.699,  12.683,  12.667,  12.650,
	 12.634,  12.618,  12.602,  12.585,  12.569,  12.553,  12.537,  12.521,  12.504,  12.488,  12.472,  12.456,  12.440,  12.424,
	 12.408,  12.392,  12.376,  12.360,  12.344,  12.328,  12.312,  12.296,  12.280,  12.265,  12.249,  12.233,  12.217,  12.201,
	 12.185,  12.169,  12.154,  12.138,  12.122,  12.106,  12.090,  12.075,  12.059,  12.043,  12.027,  12.012,  11.996,  11.980,
	 11.965,  11.949,  11.933,  11.917,  11.902,  11.886,  11.870,  11.855,  11.839,  11.823,  11.808,  11.792,  11.776,  11.761,
	 11.745,  11.730,  11.714,  11.698,  11.683,  11.667,  11.652,  11.636,  11.621,  11.606,  11.590,  11.575,  11.560,  11.545,
	 11.530,  11.515,  11.500,  11.485,  11.470,  11.455,  11.441,  11.426,  11.412,  11.397,  11.383,  11.369,  11.355,  11.341,
	 11.327,  11.314,  11.300,  11.286,  11.273,  11.260,  11.247,  11.234,  11.221,  11.208,  11.196,  11.183,  11.171,  11.158,
	 11.146,  11.134,  11.122,  11.109,  11.097,  11.085,  11.074,  11.062,  11.050,  11.038,  11.026,  11.014,  11.003,  10.991,
	 10.979,  10.968,  10.956,  10.944,  10.932,  10.921,  10.909,  10.897,  10.885,  10.873,  10.861,  10.849,  10.837,  10.825,
	 10.813,  10.801,  10.789,  10.776,  10.764,  10.751,  10.738,  10.726,  10.713,  10.700,  10.687,  10.674,  10.660,  10.647,
	 10.633,  10.619,  10.605,  10.591,  10.577,  10.563,  10.548,  10.534,  10.519,  10.504,  10.488,  10.473,  10.457,  10.441,
	 10.425,  10.409,  10.392,  10.376,  10.359,  10.342,  10.324,  10.306,  10.288,  10.270,  10.252,  10.233,  10.214,  10.195,
	 10.175,  10.155,  10.135,  10.115,  10.094,  10.073,  10.052,  10.030,	 10.008,  09.985,  09.963,  09.940,  09.917,  09.893,
	 09.869,  09.845,  09.820,  09.795,  09.770,  09.745,  09.719,  09.693,  09.667,  09.641,  09.614,  09.587,  09.559,  09.532,
	 09.504,  09.476,  09.447,  09.419,  09.390,  09.361,  09.331,  09.301,  09.272,  09.242,  09.211,  09.181,  09.150,  09.119,
	 09.088,  09.056,  09.025,  08.993,  08.961,  08.928,  08.896,  08.863,  08.831,  08.798,  08.764,  08.731,  08.697,  08.664,
	 08.630,  08.596,  08.561,  08.527,  08.492,  08.458,  08.423,  08.388,  08.353,  08.317,  08.282,  08.246,  08.211,  08.175,
	 08.139,  08.103,  08.067,  08.030,  07.994,  07.957,  07.921,  07.884,  07.847,  07.810,  07.773,  07.736,  07.699,  07.662,
	 07.624,  07.587,  07.549,  07.512,  07.474,  07.437,  07.399,  07.361,  07.323,  07.285,  07.247,  07.209,  07.171,  07.133,
	 07.095,  07.057,  07.019,  06.980,  06.942,  06.904,  06.866,  06.827,  06.789,  06.751,  06.713,  06.674,  06.636,  06.598,
	 06.560,  06.522,  06.484,  06.446,  06.409,  06.371,  06.333,  06.296,  06.259,  06.221,  06.184,  06.148,  06.111,  06.074,
	 06.038,  06.002,  05.966,  05.931,  05.895,  05.860,  05.825,  05.790,  05.756,  05.722,  05.688,  05.654,  05.621,  05.588,
	 05.556,  05.523,  05.491,  05.460,  05.429,  05.398,  05.367,  05.337,  05.308,  05.279,  05.250,  05.221,  05.194,  05.166,
	 05.139,  05.113,  05.087,  05.061,  05.036,  05.011,  04.987,  04.964,  04.941,  04.919,  04.897,  04.875,  04.855,  04.835,
	 04.815,  04.796,  04.777,  04.759,  04.741,  04.724,  04.708,  04.691,  04.676,  04.661,  04.646,  04.631,  04.617,  04.604,
	 04.591,  04.578,  04.566,  04.554,  04.542,  04.531,  04.520,  04.510,  04.500,  04.490,  04.480,  04.471,  04.462,  04.454,
	 04.446,  04.438,  04.430,  04.422,  04.415,  04.408,  04.402,  04.395,  04.389,  04.383,  04.377,  04.371,  04.366,  04.361,
	 04.355,  04.350,  04.346,  04.341,  04.336,  04.332,  04.328,  04.323,	 04.319,  04.315,  04.311,  04.308,  04.304,  04.300,
	 04.296,  04.293,  04.289,  04.285,  04.282,  04.278,  04.275,  04.271,  04.268,  04.264,  04.261,  04.257,  04.253,  04.249,
	 04.246,  04.242,  04.238,  04.234,  04.230,  04.226,  04.221,  04.217,  04.212,  04.208,  04.203,  04.198,  04.193,  04.188,
	 04.183,  04.177,  04.171,  04.165,  04.159,  04.153,  04.147,  04.140,  04.133,  04.126,  04.118,  04.111,  04.103,  04.095,
	 04.086,  04.078,  04.069,  04.059,  04.050,  04.040,  04.030,  04.019,  04.009,  03.997,  03.986,  03.974,  03.962,  03.949,
	 03.937,  03.923,  03.910,  03.896,  03.882,  03.867,  03.853,  03.838,  03.823,  03.807,  03.791,  03.776,  03.760,  03.743,
	 03.727,  03.710,  03.693,  03.676,  03.659,  03.642,  03.625,  03.607,  03.590,  03.572,  03.554,  03.537,  03.519,  03.501,
	 03.483,  03.465,  03.447,  03.429,  03.412,  03.394,  03.376,  03.358,  03.340,  03.323,  03.305,  03.287,  03.270,  03.252,
	 03.235,  03.217,  03.200,  03.182,  03.164,  03.147,  03.129,  03.111,  03.094,  03.076,  03.058,  03.040,  03.022,  03.004,
	 02.985,  02.967,  02.949,  02.930,  02.911,  02.893,  02.874,  02.855,  02.835,  02.816,  02.796,  02.777,  02.757,  02.737,
	 02.716,  02.696,  02.675,  02.654,  02.633,  02.612,  02.590,  02.568,  02.546,  02.524,  02.501,  02.478,  02.455,  02.431,
	 02.407,  02.383,  02.359,  02.334,  02.309,  02.284,  02.258,  02.233,  02.206,  02.180,  02.153,  02.126,  02.099,  02.072,
	 02.044,  02.016,  01.988,  01.960,  01.931,  01.902,  01.873,  01.844,  01.814,  01.785,  01.755,  01.725,  01.694,  01.664,
	 01.633,  01.602,  01.571,  01.540,  01.509,  01.477,  01.445,  01.413,  01.381,  01.349,  01.317,  01.284,  01.252,  01.219,
	 01.186,  01.153,  01.120,  01.087,  01.054,  01.020,  00.987,  00.953,  00.920,  00.886,  00.852,  00.818,  00.784,  00.750,
	 00.715,  00.680,  00.645,  00.609,  00.574,  00.537,  00.500,  00.463,	 00.426,  00.387,  00.348,  00.309,  00.269,  00.228,
	 00.187,  00.145,  00.102,  00.058,  00.013, -00.032, -00.079, -00.126,	-00.174, -00.223, -00.274, -00.325, -00.378, -00.431,
	-00.486, -00.542, -00.599, -00.658, -00.718, -00.779, -00.841, -00.905,	-00.970, -01.037, -01.105, -01.175, -01.247, -01.320,
	-01.394, -01.471, -01.549, -01.628, -01.710, -01.793, -01.877, -01.964,	-02.051, -02.140, -02.230, -02.322, -02.415, -02.508,
	-02.603, -02.699, -02.796, -02.893, -02.992, -03.091, -03.191, -03.291,	-03.392, -03.494, -03.596, -03.698, -03.801, -03.903,
	-04.006, -04.109, -04.212, -04.315, -04.418, -04.521, -04.624, -04.726,	-04.828, -04.929, -05.030, -05.131, -05.231, -05.330,
	-05.428, -05.526, -05.623, -05.719, -05.813, -05.907, -06.000, -06.091,	-06.182, -06.271, -06.358, -06.444, -06.529, -06.612,
	-06.694, -06.775, -06.854, -06.932, -07.009, -07.084, -07.158, -07.231,	-07.302, -07.373, -07.442, -07.510, -07.578, -07.644,
	-07.708, -07.772, -07.835, -07.897, -07.958, -08.018, -08.077, -08.135,	-08.193, -08.249, -08.305, -08.360, -08.414, -08.467,
	-08.520, -08.572, -08.623, -08.674, -08.724, -08.773, -08.822, -08.870,	-08.918, -08.965, -09.011, -09.058, -09.103, -09.149,
	-09.194, -09.238, -09.282, -09.326, -09.370, -09.413, -09.456, -09.499,	-09.542, -09.584, -09.626, -09.668, -09.709, -09.751,
	-09.792, -09.833, -09.873, -09.914, -09.954, -09.994, -10.034, -10.073,	-10.113, -10.152, -10.191, -10.230, -10.269, -10.307,
	-10.346, -10.384, -10.422, -10.460, -10.498, -10.535, -10.573, -10.610,	-10.648, -10.685, -10.722, -10.759, -10.796, -10.832,
	-10.869, -10.905, -10.942, -10.978, -11.014, -11.051, -11.087, -11.123,	-11.159, -11.195, -11.231, -11.267, -11.302, -11.338,
	-11.374, -11.410, -11.445, -11.481, -11.517, -11.552, -11.588, -11.623,	-11.659, -11.694, -11.730, -11.765, -11.800, -11.836,
	-11.871, -11.906, -11.941, -11.976, -12.011, -12.047, -12.082, -12.117,	-12.151, -12.186, -12.221, -12.256, -12.291, -12.325,
	-12.360, -12.395, -12.429, -12.464, -12.498, -12.533, -12.567, -12.601,	-12.636, -12.670, -12.704, -12.738, -12.772, -12.807,
	-12.841, -12.875, -12.908, -12.942, -12.976, -13.010, -13.044, -13.077,	-13.111, -13.144, -13.178, -13.211, -13.245, -13.278,
	-13.311, -13.344, -13.378, -13.411, -13.444, -13.476, -13.509, -13.542,	-13.575, -13.607, -13.640, -13.673, -13.705, -13.737,
	-13.770, -13.802, -13.834, -13.866, -13.898, -13.930, -13.961, -13.993,	-14.024, -14.056, -14.087, -14.119, -14.150, -14.181,
	-14.212, -14.243, -14.273, -14.304, -14.335, -14.365, -14.395, -14.426,	-14.456, -14.486, -14.516, -14.546, -14.576, -14.605,
	-14.635, -14.665, -14.694, -14.724, -14.754, -14.783, -14.813, -14.842,	-14.871, -14.901, -14.930, -14.960, -14.989, -15.018,
	-15.048, -15.077, -15.107, -15.136, -15.166, -15.195, -15.225, -15.255,	-15.285, -15.314, -15.344, -15.373, -15.403, -15.432,
	-15.461, -15.490, -15.519, -15.547, -15.575, -15.603, -15.630, -15.657,	-15.684, -15.710, -15.735, -15.760, -15.784, -15.808,
	-15.831, -15.853, -15.875, -15.896, -15.916, -15.935, -15.954, -15.971,	-15.988, -16.003, -16.018, -16.031, -16.044, -16.055,
	-16.065, -16.074, -16.082, -16.089, -16.094, -16.098, -16.101, -16.102,	-16.102, -16.100, -16.097, -16.092, -16.086, -16.078,
	-16.068, -16.057, -16.044, -16.029, -16.013, -15.995, -15.974, -15.952,	-15.928, -15.902, -15.874, -15.844, -15.812, -15.778,
	-15.742, -15.705, -15.666, -15.626, -15.584, -15.541, -15.496, -15.451,	-15.404, -15.357, -15.309, -15.260, -15.211, -15.161,
	-15.110, -15.059, -15.008, -14.957, -14.906, -14.855, -14.804, -14.753,	-14.703, -14.653, -14.603, -14.554, -14.506, -14.459,
	-14.412, -14.367, -14.322, -14.278, -14.235, -14.192, -14.151, -14.110,	-14.070, -14.031, -13.993, -13.955, -13.918, -13.882,
	-13.847, -13.813, -13.779, -13.746, -13.714, -13.682, -13.652, -13.622,	-13.593, -13.564, -13.536, -13.509, -13.483, -13.458,
	-13.433, -13.409, -13.385, -13.363, -13.340, -13.319, -13.297, -13.276,	-13.256, -13.236, -13.216, -13.196, -13.176, -13.156,
	-13.137, -13.117, -13.097, -13.078, -13.058, -13.037, -13.017, -12.996,	-12.974, -12.953, -12.930, -12.907, -12.884, -12.860,
	-12.835, -12.809, -12.783, -12.755, -12.727, -12.698, -12.668, -12.637,	-12.606, -12.573, -12.540, -12.506, -12.471, -12.435,
	-12.399, -12.362, -12.324, -12.285, -12.246, -12.205, -12.165, -12.123,	-12.081, -12.038, -11.995, -11.951, -11.906, -11.860,
	-11.814, -11.768, -11.721, -11.673, -11.625, -11.576, -11.526, -11.477,	-11.427, -11.377, -11.326, -11.276, -11.226, -11.176,
	-11.127, -11.078, -11.029, -10.981, -10.934, -10.887, -10.842, -10.797,	-10.754, -10.711, -10.670, -10.631, -10.592, -10.556,
	-10.521, -10.488, -10.456, -10.427, -10.400, -10.375, -10.352, -10.331,	-10.313, -10.297, -10.283, -10.270, -10.260, -10.251,
	-10.243, -10.237, -10.232, -10.229, -10.226, -10.224, -10.223, -10.222,	-10.222, -10.222, -10.223, -10.223, -10.224, -10.224,
	-10.225, -10.224, -10.223, -10.222, -10.220, -10.217, -10.212, -10.207,	-10.201, -10.193, -10.183, -10.173, -10.162, -10.150,
	-10.138, -10.125, -10.112, -10.099, -10.087, -10.075, -10.063, -10.053,	-10.043, -10.035, -10.028, -10.022, -10.019, -10.017,
	-10.017, -10.020, -10.025, -10.033, -10.043, -10.057, -10.074, -10.094,	-10.118, -10.146, -10.178, -10.214, -10.254, -10.297,
	-10.344, -10.394, -10.447, -10.502, -10.560, -10.619, -10.680, -10.743,	-10.806, -10.871, -10.936, -11.001, -11.066, -11.131,
	-11.195, -11.259, -11.321, -11.382, -11.441, -11.498, -11.553, -11.605,	-11.655, -11.701, -11.744, -11.783, -11.818, -11.850,
	-11.877, -11.900, -11.921, -11.938, -11.953, -11.966, -11.978, -11.988,	-11.997, -12.005, -12.013, -12.021, -12.029, -12.038,
	-12.049, -12.061, -12.074, -12.091, -12.109, -12.131, -12.155, -12.182,	-12.212, -12.244, -12.278, -12.314, -12.352, -12.392,
	-12.434, -12.476, -12.520, -12.565, -12.612, -12.658, -12.706, -12.754,	-12.802, -12.850, -12.898, -12.947, -12.995, -13.042,
	-13.090, -13.137, -13.185, -13.232, -13.278, -13.325, -13.372, -13.418,	-13.464, -13.510, -13.556, -13.602, -13.648, -13.693,
	-13.739, -13.784, -13.829, -13.874, -13.919, -13.964, -14.009, -14.054,	-14.099, -14.145, -14.192, -14.238, -14.286, -14.334,
	-14.383, -14.432, -14.483, -14.534, -14.587, -14.640, -14.695, -14.751,	-14.809, -14.868, -14.928, -14.990, -15.052, -15.115,
	-15.178, -15.241, -15.304, -15.367, -15.430, -15.491, -15.552, -15.612,	-15.670, -15.727, -15.782, -15.835, -15.886, -15.934,
	-15.980, -16.022, -16.063, -16.100, -16.135, -16.168, -16.198, -16.227,	-16.254, -16.279, -16.302, -16.324, -16.344, -16.364,
	-16.382, -16.400, -16.417, -16.433, -16.449, -16.465, -16.480
};

double getMoonFluctuation(const double jDay)
{
	double f = 0.;
	int year, month, day;
	getDateFromJulianDay(jDay, &year, &month, &day);

	double t = yearFraction(year, month, day);
	if (t>=1681.0 && t<=1936.5) {
		int index = qRound(std::floor((t - 1681.0)*10));
		f = MoonFluctuationTable[index]*0.07; // Get interpolated data and convert to seconds of time
	}

	return f;
}

// Arrays to keep cos/sin of angles and multiples of angles. rho and theta are delta angles, and these arrays
#define MAX_STACKS 4096
static float cos_sin_rho[2*(MAX_STACKS+1)];
#define MAX_SLICES 4096
static float cos_sin_theta[2*(MAX_SLICES+1)];

//! Compute cosines and sines around a circle which is split in "segments" parts.
//! Values are stored in the global static array cos_sin_theta.
//! Used for the sin/cos values along a latitude circle, equator, etc. for a spherical mesh.
//! @param slices number of partitions (elsewhere called "segments") for the circle
float* ComputeCosSinTheta(const unsigned int slices)
{
	Q_ASSERT(slices<=MAX_SLICES);
	
	// Difference angle between the stops. Always use 2*M_PI/slices!
	const float dTheta = 2.f * M_PIf / static_cast<float>(slices);
	float *cos_sin = cos_sin_theta;
	float *cos_sin_rev = cos_sin + 2*(slices+1);
	const float c = std::cos(dTheta);
	const float s = std::sin(dTheta);
	*cos_sin++ = 1.f;
	*cos_sin++ = 0.f;
	*--cos_sin_rev = -cos_sin[-1];
	*--cos_sin_rev =  cos_sin[-2];
	*cos_sin++ = c;
	*cos_sin++ = s;
	*--cos_sin_rev = -cos_sin[-1];
	*--cos_sin_rev =  cos_sin[-2];
	while (cos_sin < cos_sin_rev)   // compares array address indices only!
	{
		// avoid expensive trig functions by use of the addition theorem.
		cos_sin[0] = cos_sin[-2]*c - cos_sin[-1]*s;
		cos_sin[1] = cos_sin[-2]*s + cos_sin[-1]*c;
		cos_sin += 2;
		*--cos_sin_rev = -cos_sin[-1];
		*--cos_sin_rev =  cos_sin[-2];
	}
	return cos_sin_theta;
}

//! Compute cosines and sines around a half-circle which is split in "segments" parts.
//! Values are stored in the global static array cos_sin_rho.
//! Used for the sin/cos values along a meridian for a spherical mesh.
//! @param segments number of partitions (elsewhere called "stacks") for the half-circle
float* ComputeCosSinRho(const unsigned int segments)
{
	Q_ASSERT(segments<=MAX_STACKS);
	
	// Difference angle between the stops. Always use M_PI/segments!
	const float dRho = M_PIf / static_cast<float>(segments);
	float *cos_sin = cos_sin_rho;
	float *cos_sin_rev = cos_sin + 2*(segments+1);
	const float c = cosf(dRho);
	const float s = sinf(dRho);
	*cos_sin++ = 1.f;
	*cos_sin++ = 0.f;
	*--cos_sin_rev =  cos_sin[-1];
	*--cos_sin_rev = -cos_sin[-2];
	*cos_sin++ = c;
	*cos_sin++ = s;
	*--cos_sin_rev =  cos_sin[-1];
	*--cos_sin_rev = -cos_sin[-2];
	while (cos_sin < cos_sin_rev)    // compares array address indices only!
	{
		// avoid expensive trig functions by use of the addition theorem.
		cos_sin[0] = cos_sin[-2]*c - cos_sin[-1]*s;
		cos_sin[1] = cos_sin[-2]*s + cos_sin[-1]*c;
		cos_sin += 2;
		*--cos_sin_rev =  cos_sin[-1];
		*--cos_sin_rev = -cos_sin[-2];
	}
	
	return cos_sin_rho;
}

//! Compute cosines and sines around part of a circle (from top to bottom) which is split in "segments" parts.
//! Values are stored in the global static array cos_sin_rho.
//! Used for the sin/cos values along a meridian.
//! This allows leaving away pole caps. The array now contains values for the region minAngle+segments*phi
//! @param dRho a difference angle between the stops
//! @param segments number of segments
//! @param minAngle start angle inside the half-circle. maxAngle=minAngle+segments*phi
float *ComputeCosSinRhoZone(const float dRho, const unsigned int segments, const float minAngle)
{
	Q_ASSERT(segments<=MAX_STACKS);

	float *cos_sin = cos_sin_rho;
	const float c = cosf(dRho);
	const float s = sinf(dRho);
	*cos_sin++ = cosf(minAngle);
	*cos_sin++ = sinf(minAngle);
	for (unsigned int i=0; i<segments; ++i) // we cannot mirror this, it may be unequal.
	{   // efficient computation, avoid expensive trig functions by use of the addition theorem.
		cos_sin[0] = cos_sin[-2]*c - cos_sin[-1]*s;
		cos_sin[1] = cos_sin[-2]*s + cos_sin[-1]*c;
		cos_sin += 2;
	}
	return cos_sin_rho;
}

int getFixedFromGregorian(const int year, const int month, const int day)
{
	bool leap = false;
	if (year % 100 == 0)
		leap = (year % 400 == 0);
	else
		leap = (year % 4 == 0);
	int y = year - 1;
	int r = 365*y + intFloorDiv(y, 4) - intFloorDiv(y, 100) + intFloorDiv(y, 400) + (367*month-362)/12 + day;
	if (month>2)
		r += (leap ? -1 : -2);

	return r;
}

int compareVersions(const QString v1, const QString v2)
{
	// result (-1: v1<v2; 0: v1==v2; 1: v1>v2)
	// Compare the versions part by part, so that a part above 9 (e.g. "3.23") or above 99
	// (the day of the year in snapshot versions like "26.2.349") cannot outweigh the part
	// before it. A missing part counts as 0: "26.3" is equal to "26.3.0".
	const QStringList v1s = v1.split(".");
	const QStringList v2s = v2.split(".");
	const int parts = static_cast<int>(qMax(v1s.count(), v2s.count()));
	for (int i=0; i<parts; ++i)
	{
		const int p1 = v1s.value(i).toInt();
		const int p2 = v2s.value(i).toInt();
		if (p1!=p2)
			return (p1<p2) ? -1 : 1;
	}
	return 0;
}

int gcd(int a, int b)
{
	return b ? gcd(b, a % b) : a;
}

int lcm(int a, int b)
{
	return (a*b/gcd(a, b));
}

//! Uncompress gzip or zlib compressed data.
QByteArray uncompress(const QByteArray& data)
{
	if (data.size() <= 4)
		return QByteArray();

	//needed for const-correctness, no deep copy performed
	QByteArray dataNonConst(data);
	QBuffer buf(&dataNonConst);
	buf.open(QIODevice::ReadOnly);

	return uncompress(buf);
}

//! Uncompress (gzip/zlib) data from this QIODevice, which must be open and readable.
//! @param device The device to read from, must already be opened with an OpenMode supporting reading
//! @param maxBytes The max. amount of bytes to read from the device, or -1 to read until EOF.  Note that it
//! always stops when inflate() returns Z_STREAM_END. Positive values can be used for interleaving compressed data
//! with other data.
QByteArray uncompress(QIODevice& device, qint64 maxBytes)
{
	// this is a basic zlib decompression routine, similar to:
	// http://zlib.net/zlib_how.html

	// buffer size 256k, zlib recommended size
	static const int CHUNK = 262144;
	QByteArray readBuffer(CHUNK, 0);
	QByteArray inflateBuffer(CHUNK, 0);
	QByteArray out;

	// zlib stream
	z_stream strm;
	strm.zalloc = Q_NULLPTR;
	strm.zfree = Q_NULLPTR;
	strm.opaque = Q_NULLPTR;
	strm.avail_in = Z_NULL;
	strm.next_in = Q_NULLPTR;

	// the amount of bytes already read from the device
	qint64 bytesRead = 0;

	// initialize zlib
	// 15 + 32 for gzip automatic header detection.
	int ret = inflateInit2(&strm, 15 +  32);
	if (ret != Z_OK)
	{
		qWarning()<<"zlib init error ("<<ret<<"), can't uncompress";
		if(strm.msg)
			qWarning()<<"zlib message: "<<QString(strm.msg);
		return QByteArray();
	}

	//zlib double loop - one for reading from file, one for inflating
	do
	{
		qint64 bytesToRead = CHUNK;
		if(maxBytes>=0)
		{
			//check if we reach the desired limit with the next read
			bytesToRead = qMin(static_cast<qint64>(CHUNK),maxBytes-bytesRead);
		}

		if(bytesToRead==0)
			break;

		//perform read from device
		qint64 read = device.read(readBuffer.data(), bytesToRead);
		if (read<0)
		{
			qWarning()<<"Error while reading from device";
			inflateEnd(&strm);
			return QByteArray();
		}

		bytesRead += read;
		strm.next_in = reinterpret_cast<Bytef*>(readBuffer.data());
		strm.avail_in = static_cast<unsigned int>(read);

		if(read==0)
			break;

		//inflate loop
		do
		{
			strm.avail_out = CHUNK;
			strm.next_out = reinterpret_cast<Bytef*>(inflateBuffer.data());
			ret = inflate(&strm,Z_NO_FLUSH);
			Q_ASSERT(ret != Z_STREAM_ERROR); // must never happen, indicates a programming error

			if(ret < 0 || ret == Z_NEED_DICT)
			{
				qWarning()<<"zlib inflate error ("<<ret<<"), can't uncompress";
				if(strm.msg)
					qWarning()<<"zlib message: "<<QString(strm.msg);
				inflateEnd(&strm);
				return QByteArray();
			}

			out.append(inflateBuffer.constData(), CHUNK - static_cast<int>(strm.avail_out));
		} while(strm.avail_out == 0); //if zlib has more data for us, repeat
	} while(ret!=Z_STREAM_END);

	// close zlib
	inflateEnd(&strm);

	if(ret!=Z_STREAM_END)
	{
		qWarning()<<"Premature end of compressed stream";
		if(strm.msg)
			qWarning()<<"zlib message: "<<QString(strm.msg);
		return QByteArray();
	}

	return out;
}

qint64 getLongLong(const QJsonValue& v)
{
	const auto reportError = [&v]{
		qWarning().nospace() << "Cannot obtain an integer from JSON value "
		                     << v << ". Please format it as a JSON string or"
		                     " make sure it's an integer smaller than 2^53.";
		return 0;
	};

	bool ok = false;
	if(v.isString())
	{
		const auto integer = v.toString().toLongLong(&ok);
		if(!ok) return reportError();
		return integer;
	}
	const auto value = v.toDouble();
	constexpr qint64 max = (1LL<<std::numeric_limits<double>::digits) - 1;

	if(std::abs(value) > max) return reportError();

	const auto integer = static_cast<qint64>(value);
	if(value != integer) // fractional part must be zero
		return reportError();
	return integer;
}

// Convert otherwise unspeakable (usually) Greek characters from star labels (Bayer, Struve, ...) into speech compatible output.
// When preparing speech output, just apply this as filter.
QString narrateGreekChars(const QString &input)
{
	QHash<QChar,QString> greekLetters = {
		{QChar(0x0391), q_("Alpha")   }, {QChar(0x03B1), q_("alpha")   },
		{QChar(0x0392), q_("Beta")    }, {QChar(0x03B2), q_("beta")    },
		{QChar(0x0393), q_("Gamma")   }, {QChar(0x03B3), q_("gamma")   },
		{QChar(0x0394), q_("Delta")   }, {QChar(0x03B4), q_("delta")   },
		{QChar(0x0395), q_("Epsilon") }, {QChar(0x03B5), q_("epsilon") },

		{QChar(0x0396), q_("Zeta")    }, {QChar(0x03B6), q_("zeta")    },
		{QChar(0x0397), q_("Eta")     }, {QChar(0x03B7), q_("eta")     },
		{QChar(0x0398), q_("Theta")   }, {QChar(0x03B8), q_("theta")   },
		{QChar(0x0399), q_("Iota")    }, {QChar(0x03B9), q_("iota")    },
		{QChar(0x039A), q_("Kappa")   }, {QChar(0x03BA), q_("kappa")   },

		{QChar(0x039B), q_("Lambda")  }, {QChar(0x03BB), q_("lambda")  },
		{QChar(0x039C), q_("Mu")      }, {QChar(0x03BC), q_("mu")      },
		{QChar(0x039D), q_("Nu")      }, {QChar(0x03BD), q_("nu")      },
		{QChar(0x039E), q_("Xi")      }, {QChar(0x03BE), q_("xi")      },
		{QChar(0x039F), q_("Omicron") }, {QChar(0x03BF), q_("omicron") },

		{QChar(0x03A0), q_("Pi")      }, {QChar(0x03C0), q_("pi")      },
		{QChar(0x03A1), q_("Rho")     }, {QChar(0x03C1), q_("rho")     },
		{QChar(0x03A3), q_("Sigma")   }, {QChar(0x03C3), q_("sigma")   }, // second lower-case sigma shouldn't affect anything
		{QChar(0x03A4), q_("Tau")     }, {QChar(0x03C4), q_("tau")     },
		{QChar(0x03A5), q_("Upsilon") }, {QChar(0x03C5), q_("upsilon") },

		{QChar(0x03A6), q_("Phi")     }, {QChar(0x03C6), q_("phi")     },
		{QChar(0x03A7), q_("Chi")     }, {QChar(0x03C7), q_("chi")     },
		{QChar(0x03A8), q_("Psi")     }, {QChar(0x03C8), q_("psi")     },
		{QChar(0x03A9), q_("Omega")   }, {QChar(0x03C9), q_("omega")   }};

	// This may still be inefficient. Any ideas to improve?
	QString res=input;
	QHashIterator<QChar, QString> i(greekLetters);
	while (i.hasNext())
	{
	    i.next();
	    res=res.replace(i.key(), i.value());
	}
	return res;
}

QString substituteGreek(const QString& keyString)
{
	if (!keyString.contains(' '))
		return getGreekLetterByName(keyString);
	else
	{
		#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
		QStringList nameComponents = keyString.split(" ", Qt::SkipEmptyParts);
		#else
		QStringList nameComponents = keyString.split(" ", QString::SkipEmptyParts);
		#endif
		if(!nameComponents.empty())
			nameComponents[0] = getGreekLetterByName(nameComponents[0]);
		return nameComponents.join(" ");
	}
}

QString getGreekLetterByName(const QString& potentialGreekLetterName)
{
	if(StelUtils::greekLetters.contains(potentialGreekLetterName))
		return StelUtils::greekLetters[potentialGreekLetterName];

	// There can be indices (e.g. "α1 Cen" instead of "α Cen A"), so strip
	// any trailing digit.
	int lastCharacterIndex = potentialGreekLetterName.length()-1;
	if(potentialGreekLetterName.at(lastCharacterIndex).isDigit())
	{
		QChar digit = potentialGreekLetterName.at(lastCharacterIndex);
		QString name = potentialGreekLetterName.left(lastCharacterIndex);
		if(StelUtils::greekLetters.contains(name))
			return StelUtils::greekLetters[name] + digit;
	}

	return potentialGreekLetterName;
}

// Reverse of getGreekLetterByName: turn a Latin or abbreviated Bayer-letter name
// (e.g. "alpha", "alf", "Beta", "bet") into the corresponding Greek character,
// so that searches like "alf Lup" resolve to the built-in designation "α Lup".
QString getGreekCharByName(const QString& potentialLatinLetterName)
{
	struct GreekLetterName
	{
		const char* name;
		ushort codePoint;
	};
	// Full English names (lowercase Greek letters are contiguous except for the
	// final sigma U+03C2, so the code points are spelled out).
	static const GreekLetterName fullNames[] =
	{
		{"alpha", 0x03B1}, {"beta", 0x03B2}, {"gamma", 0x03B3}, {"delta", 0x03B4},
		{"epsilon", 0x03B5}, {"zeta", 0x03B6}, {"eta", 0x03B7}, {"theta", 0x03B8},
		{"iota", 0x03B9}, {"kappa", 0x03BA}, {"lambda", 0x03BB}, {"mu", 0x03BC},
		{"nu", 0x03BD}, {"xi", 0x03BE}, {"omicron", 0x03BF}, {"pi", 0x03C0},
		{"rho", 0x03C1}, {"sigma", 0x03C3}, {"tau", 0x03C4}, {"upsilon", 0x03C5},
		{"phi", 0x03C6}, {"chi", 0x03C7}, {"psi", 0x03C8}, {"omega", 0x03C9}
	};
	// Abbreviations that are not a prefix of the full English name.
	static const QHash<QString, QChar> aliases =
	{
		{"alf", QChar(0x03B1)}, // alpha
		{"tet", QChar(0x03B8)}  // theta
	};

	const QString lower = potentialLatinLetterName.toLower();
	QString core = lower;
	QString suffix;
	// Keep a possible trailing index, e.g. "alf1" -> "α1". Some catalogs zero-pad
	// the index ("alf01 And"), so accept arbitrary digits and strip leading zeros
	// to match the built-in designation "α1 And".
	int digitStart = lower.size();
	while (digitStart > 0 && lower.at(digitStart - 1).isDigit())
		--digitStart;
	if (digitStart > 0 && digitStart < lower.size())
	{
		core = lower.left(digitStart);
		suffix = lower.mid(digitStart);
		while (suffix.size() > 1 && suffix.startsWith(QLatin1Char('0')))
			suffix.remove(0, 1);
	}

	for (const GreekLetterName& entry : fullNames)
	{
		if (core == QLatin1String(entry.name))
			return QString(QChar(entry.codePoint)) + suffix;
	}
	if (aliases.contains(core))
		return QString(aliases.value(core)) + suffix;

	// Accept any prefix of at least 3 letters of a full English name as well as
	// the explicit abbreviations ("omic" -> omicron, "alph" -> alpha). An
	// ambiguous prefix stays unconverted.
	if (core.size() >= 3)
	{
		int matchedCode = -1;
		for (const GreekLetterName& entry : fullNames)
		{
			if (!QString::fromLatin1(entry.name).startsWith(core))
				continue;
			if (matchedCode >= 0)
				return potentialLatinLetterName;
			matchedCode = entry.codePoint;
		}
		if (matchedCode >= 0)
			return QString(QChar(matchedCode)) + suffix;
	}
	return potentialLatinLetterName;
}

// Convert the leading Bayer-letter token of a designation from its Latin or
// abbreviated spelling to the Greek character (e.g. "alf Lup" -> "α Lup").
// A single-token input like "alf" is converted as well.
QString substituteGreekReverse(const QString& keyString)
{
	if (!keyString.contains(' '))
		return getGreekCharByName(keyString);

	#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
	QStringList nameComponents = keyString.split(" ", Qt::SkipEmptyParts);
	#else
	QStringList nameComponents = keyString.split(" ", QString::SkipEmptyParts);
	#endif
	if (!nameComponents.isEmpty())
		nameComponents[0] = getGreekCharByName(nameComponents[0]);
	return nameComponents.join(" ");
}

// Some published catalogs zero-pad the star index ("alf01 And", "b04 Hya"),
// while Stellarium's designations store it unpadded ("α1 And", "b4 Hya").
// Strip the padding of the leading token so such input can match.
QString unpadDesignationIndex(const QString& keyString)
{
	const QString trimmed = keyString.trimmed();
	if (trimmed.isEmpty())
		return keyString;

	const int spacePos = trimmed.indexOf(' ');
	const QString head = (spacePos >= 0) ? trimmed.left(spacePos) : trimmed;
	const QString tail = (spacePos >= 0) ? trimmed.mid(spacePos) : QString();

	int digitStart = head.size();
	while (digitStart > 0 && head.at(digitStart-1).isDigit())
		--digitStart;

	// The token must keep a non-numeric part, otherwise it is a plain catalog
	// number (e.g. "00323") which must not be modified.
	if (digitStart == 0 || digitStart == head.size())
		return keyString;

	QString number = head.mid(digitStart);
	if (number.size() < 2 || number.at(0) != '0')
		return keyString;

	while (number.size() > 1 && number.startsWith('0'))
		number.remove(0, 1);

	return head.left(digitStart) + number + tail;
}

double circlesIntersectionArea(double R1, double R2, double d)
{
	using namespace std;
	if(d+min(R1,R2)<max(R1,R2)) return M_PI*sqr(min(R1,R2));
	if(d>=R1+R2) return 0;

	// Return area of the lens with radii R1 and R2 and offset d
	return sqr(R1)*acos(clamp( (sqr(d)+sqr(R1)-sqr(R2))/(2*d*R1) ,-1.,1.)) +
	       sqr(R2)*acos(clamp( (sqr(d)+sqr(R2)-sqr(R1))/(2*d*R2) ,-1.,1.)) -
	       0.5*sqrt(max( (-d+R1+R2)*(d+R1-R2)*(d-R1+R2)*(d+R1+R2) ,0.));
}

double visibleSolidAngleOfSun(const double sunAngularRadius, const double moonAngularRadius, const double angleBetweenSunAndMoon)
{
	const double Rs = sunAngularRadius;
	const double Rm = moonAngularRadius;
	double visibleSolidAngle = M_PI*sqr(Rs);

	const double dSM = angleBetweenSunAndMoon;
	if(dSM < Rs+Rm)
	{
		visibleSolidAngle -= circlesIntersectionArea(Rm,Rs,dSM);
	}

	return visibleSolidAngle;
}

double sunVisibilityDueToMoon(const double sunAngularRadius, const double moonAngularRadius, const double angleBetweenSunAndMoon)
{
	return visibleSolidAngleOfSun(sunAngularRadius, moonAngularRadius, angleBetweenSunAndMoon)/(M_PI*sqr(sunAngularRadius));
}

QList<double> findSameSkyPosition(const std::function<Vec3d(double)>& directionAt, const Vec3d& target,
				  const double startJD, const double endJD, const double tolerance)
{
	QList<double> result;
	if (endJD <= startJD)
		return result;

	auto wrapAngle = [](double a) { return std::remainder(a, 2.*M_PI); }; // to [-pi, pi]
	// Angle between the hour circles of the object and of the target
	const double targetPhase = std::atan2(target[1], target[0]);
	auto phaseOffset = [&](const Vec3d& v) { return wrapAngle(std::atan2(v[1], v[0]) - targetPhase); };

	// Rate of change of that angle (about -2pi per day on Earth; positive for planets with retrograde rotation)
	// and the resulting length of the object's diurnal cycle
	const double step = 0.01; // days
	const double rate = wrapAngle(phaseOffset(directionAt(startJD + step)) - phaseOffset(directionAt(startJD))) / step; // rad/day
	if (std::fabs(rate) < 1.e-6) // rad/day, i.e. less than one turn in ~17000 years
		return result; // no diurnal motion
	const double period = 2.*M_PI / std::fabs(rate);

	// Each pass solves for the crossing nearest to t with Newton's method, then moves on by one cycle.
	double t = startJD;
	while (t < endJD + 0.5 * period)
	{
		double jd = t;
		Vec3d v;
		bool converged = false;
		for (int i = 0; i < 10 && !converged; i++)
		{
			v = directionAt(jd);
			const double dt = -phaseOffset(v) / rate;
			jd += dt;
			converged = std::fabs(dt) < 1.e-6; // days (~0.1 s)
		}
		if (!converged)
		{
			t += period; // e.g. object near the celestial pole: skip this cycle
			continue;
		}
		const bool newCrossing = result.isEmpty() || jd - result.last() > 0.5 * period;
		if (newCrossing && startJD <= jd && jd <= endJD && v.angle(target) <= tolerance)
			result.append(jd);
		t = jd + period; // the nearest crossing is at most half a cycle before t, so t always moves forward
	}
	return result;
}

QList<double> findSamplesAfterLocalMinima(const std::function<double(double)>& f, const double startJD, const double stopJD, const double step)
{
	QList<double> result;
	if (step <= 0.)
		return result;

	// The step stays constant. A function like the distance of two objects is smallest at the very events
	// searched for, and a longer step taken there can jump past the minimum (issue #5228).
	double prevValue = f(startJD);
	int prevSign = 0;
	for (double jd = startJD + step; jd <= stopJD; jd += step)
	{
		const double value = f(jd);
		const int valueSign = sign(value - prevValue);
		if (prevSign == -1 && valueSign != -1)
			result.append(jd);
		prevValue = value;
		prevSign = valueSign;
	}
	return result;
}

} // end of the StelUtils namespace

