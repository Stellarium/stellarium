/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#ifndef TESTSTELTOAST_HPP
#define TESTSTELTOAST_HPP

#include <QObject>
#include <QtTest>

#include "VecMath.hpp"

class SphericalCap;
class ToastSurvey;

class TestStelToast : public QObject
{
	Q_OBJECT
private slots:
	void shiftedTileVisibilityAndCoverage();
	void shiftedVerticesRemainVisible();
	void highAberrationLimitsTileSelection();

private:
	static int countTiles(ToastSurvey& survey, int level, int x, int y, int maxLevel,
	                      const SphericalCap& viewport, const Vec3d& velocity);
};

#endif // TESTSTELTOAST_HPP
