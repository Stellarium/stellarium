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

#ifndef TESTSTELLOADINGBARDEBOUNCER_HPP
#define TESTSTELLOADINGBARDEBOUNCER_HPP

#include <QObject>
#include <QtTest>

class TestStelLoadingBarDebouncer : public QObject
{
	Q_OBJECT

private slots:
	void noBarForShortLoads();
	void barForSlowLoads();
	void barForStalledLoads();
	void barForStalledLoadsPastHalfway();
	void noBarWhenAboutToFinish();
	void barHidesAtCompletion();
	void percentReportedForEachLoad();
	void percentIsLoadedFraction();
	void barForLoadsStartingAtZero();
	void etaCountsRemainingPercent();
	void barShownByTimerWhenStalled();
	void noBarWhileInactive();
	void barForLoadStalledNearTheEnd();
	void noStallWhileProgressing();
	void percentKeptWhenDrawnAgain();
	void jsonParsedInThread();
	void layerDeletedWhileParsingJson();
	void layerDeletedWithoutEventLoop();
	void layerDeletedWhileDownloadingJson();
	void noBlinkWhenProgressDrops();
	//! Runs the application's event loop and quits it: keep it last.
	void layerDeletedBeforeExit();
};

#endif // TESTSTELLOADINGBARDEBOUNCER_HPP
