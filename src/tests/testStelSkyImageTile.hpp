/*
 * Stellarium
 * Copyright (C) 2026 KainanP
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

#ifndef TESTSTELSKYIMAGETILE_HPP
#define TESTSTELSKYIMAGETILE_HPP

#include <QObject>
#include <QtTest>

#include "VecMath.hpp"

class StelSkyImageTile;

class TestStelSkyImageTile : public QObject
{
Q_OBJECT
private slots:
	void tilesOutOfViewAreSkipped();
	void progressCountsOnlyTilesInView();
	void tilesDrawnByThePainterAreKept_data();
	void tilesDrawnByThePainterAreKept();
	void centerTileSurvivesWideFisheye();
	void aberratedTilesRemainVisible();
	void aberratedPolygonVerticesAreNormalized();

private:
	//! A 2° wide tile around @p center, with a texture not loaded yet
	static StelSkyImageTile* makeTile(const Vec3d& center);
	static void setTextureLoaded(StelSkyImageTile* tile, bool loaded);
};

#endif // TESTSTELSKYIMAGETILE_HPP
