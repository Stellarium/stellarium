/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#ifndef TESTSTELHIPS_HPP
#define TESTSTELHIPS_HPP

#include <QObject>
#include <QtTest>

class SphericalCap;
template<class T> class Vector3;

class TestStelHips : public QObject
{
	Q_OBJECT
private slots:
	void aberratedSkyTileSelection();
	void shiftedTileBoundsContainVertices();
	void highAberrationLimitsTileSelection();

private:
	static int countTiles(int order, int pix, int maxOrder, const SphericalCap& viewport,
	                      const Vector3<double>& velocity, bool shiftedBounds);
};

#endif // TESTSTELHIPS_HPP
