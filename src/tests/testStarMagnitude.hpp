/*
 * Stellarium
 * Copyright (C) 2026 gordovsilva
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

#ifndef TESTSTARMAGNITUDE_HPP
#define TESTSTARMAGNITUDE_HPP

#include <QObject>
#include <QtTest>

//! Tests the time-dependent apparent magnitude of stars caused by their changing distance
//! (Star::getMagOffset() and StarWrapper::getVMagnitude()).
//! Stars are built in memory, so no star catalog files are needed.
class TestStarMagnitude : public QObject
{
	Q_OBJECT
private slots:
	void testZeroAtCatalogEpoch();
	void testApproachingStar();
	void testRecedingStar();
	void testMatchesFull6DSolution();
	void testNoPreciseAstrometry();
	void testVMagnitudeWithoutCore();
	void testBinaryFollowsBarycentre();
};

#endif // TESTSTARMAGNITUDE_HPP
