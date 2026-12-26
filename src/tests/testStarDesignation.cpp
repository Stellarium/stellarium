/*
 * Stellarium
 * Copyright (C) 2026 The Stellarium contributors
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

#include "tests/testStarDesignation.hpp"

#include "StelUtils.hpp"

QTEST_GUILESS_MAIN(TestStarDesignation)

void TestStarDesignation::testDesignationMatches_data()
{
	QTest::addColumn<QString>("name");
	QTest::addColumn<QString>("query");
	QTest::addColumn<bool>("matches");
	QTest::addColumn<bool>("exact");

	// Bayer designations, Greek character and Latin spellings
	QTest::newRow("greek exact")        << "α And" << "α And" << true << true;
	QTest::newRow("greek abbreviation") << "α Lup" << "alf Lup" << true << true;
	QTest::newRow("greek full name")    << "α Lup" << "alpha Lup" << true << true;
	QTest::newRow("greek prefix name")  << "ο And" << "omic And" << true << true;
	QTest::newRow("greek beta")         << "β Per" << "bet Per" << true << true;
	QTest::newRow("greek underscore")   << "α And" << "α_And" << true << true;

	// Indexed variants: omitted index matches, explicit index must agree,
	// zero padding is ignored
	QTest::newRow("index omitted")      << "θ1 Ori" << "θ Ori" << true << true;
	QTest::newRow("index explicit")     << "θ1 Ori" << "θ1 Ori" << true << true;
	QTest::newRow("index zero padded")  << "α1 And" << "alf01 And" << true << true;
	QTest::newRow("index mismatch")     << "α2 And" << "α1 And" << false << false;

	// Flamsteed numbers
	QTest::newRow("flamsteed")          << "22 And" << "22 And" << true << true;
	QTest::newRow("flamsteed case")     << "22 And" << "22 and" << true << true;
	QTest::newRow("flamsteed padded")   << "22 And" << "022 And" << true << true;
	QTest::newRow("flamsteed mismatch") << "22 And" << "23 And" << false << false;

	// Latin-letter Bayer designations are case sensitive stars, but both
	// spellings complete; the score ordering test checks the ranking
	QTest::newRow("latin lower")        << "a Car" << "a Car" << true << true;
	QTest::newRow("latin upper query")  << "a Car" << "A Car" << true << true;
	QTest::newRow("latin indexed")      << "b4 Hya" << "b04 Hya" << true << true;

	// Component suffixes
	QTest::newRow("component")          << "γ And B" << "γ And B" << true << true;
	QTest::newRow("component omitted")  << "γ And B" << "γ And" << true << false;
	QTest::newRow("component of plain") << "α Cen C" << "α Cen" << true << false;

	// Gould designations
	QTest::newRow("gould joined")       << "82G Eri" << "82G Eri" << true << true;
	QTest::newRow("gould spaced")       << "82 G. Eri" << "82 G. Eri" << true << true;
	QTest::newRow("gould incomplete")   << "82 G. Eri" << "82 G Eri" << false << false;

	// Constellation prefix completes, but a bare designation does not match
	QTest::newRow("constellation prefix") << "α And" << "α A" << true << false;
	QTest::newRow("bare greek")         << "α And" << "α" << false << false;
	QTest::newRow("bare greek name")    << "α And" << "alp" << false << false;
	QTest::newRow("bare flamsteed")     << "22 And" << "22" << false << false;
	QTest::newRow("wrong constellation") << "α And" << "α Per" << false << false;
}

void TestStarDesignation::testDesignationMatches()
{
	QFETCH(QString, name);
	QFETCH(QString, query);
	QFETCH(bool, matches);
	QFETCH(bool, exact);

	const StelUtils::DesignationQuery designationQuery(query);
	QCOMPARE(StelUtils::designationMatchesQuery(name, designationQuery), matches);
	QCOMPARE(StelUtils::designationExactMatchScore(name, designationQuery) >= 0, exact);
	// StarMgr::searchByName() scores only the designations which have the key of the query
	if (exact)
		QCOMPARE(StelUtils::designationConstellationKey(name), StelUtils::designationConstellationKey(query));
	if (matches)
		QVERIFY(StelUtils::designationMatchScore(name, designationQuery) >= 0);
	else
		QCOMPARE(StelUtils::designationMatchScore(name, designationQuery), -1);
}

void TestStarDesignation::testDesignationScoreOrdering()
{
	// Exact letter case wins: "a Car" and "A Car" are different stars
	const StelUtils::DesignationQuery lowerQuery("a Car");
	QVERIFY(StelUtils::designationExactMatchScore("a Car", lowerQuery)
		> StelUtils::designationExactMatchScore("A Car", lowerQuery));
	const StelUtils::DesignationQuery upperQuery("A Car");
	QVERIFY(StelUtils::designationExactMatchScore("A Car", upperQuery)
		> StelUtils::designationExactMatchScore("a Car", upperQuery));

	// A complete designation outranks a component of it, so an exact lookup
	// for "γ And" resolves to an indexed variant, not to "γ And B"
	const StelUtils::DesignationQuery gammaQuery("γ And");
	QVERIFY(StelUtils::designationMatchScore("γ1 And", gammaQuery)
		> StelUtils::designationMatchScore("γ And B", gammaQuery));

	// A complete constellation outranks a constellation prefix match
	const StelUtils::DesignationQuery alphaQuery("α And");
	QVERIFY(StelUtils::designationMatchScore("α And", alphaQuery)
		> StelUtils::designationMatchScore("α And", StelUtils::DesignationQuery("α A")));
}

void TestStarDesignation::testDesignationConstellationKey()
{
	QCOMPARE(StelUtils::designationConstellationKey("α1 Cen"), QString("cen"));
	QCOMPARE(StelUtils::designationConstellationKey(" alf_CEN "), QString("cen"));
	QCOMPARE(StelUtils::designationConstellationKey("γ And B"), QString("and"));
	QCOMPARE(StelUtils::designationConstellationKey("82 G. Eri"), QString("eri"));
	// no constellation: one token, or only a designation and a component
	QCOMPARE(StelUtils::designationConstellationKey("Sirius"), QString());
	QCOMPARE(StelUtils::designationConstellationKey("α B"), QString());
	QCOMPARE(StelUtils::designationConstellationKey(""), QString());
}

void TestStarDesignation::testGreekCharByName_data()
{
	QTest::addColumn<QString>("input");
	QTest::addColumn<QString>("expected");

	QTest::newRow("full name")   << "alpha" << "α";
	QTest::newRow("abbrev alf")  << "alf" << "α";
	QTest::newRow("abbrev tet")  << "tet" << "θ";
	QTest::newRow("prefix omic") << "omic" << "ο";
	QTest::newRow("indexed")     << "alf1" << "α1";
	QTest::newRow("zero padded") << "alf01" << "α1";
	QTest::newRow("not greek")   << "xyz" << "xyz";
	QTest::newRow("ambiguous")   << "a" << "a";
}

void TestStarDesignation::testGreekCharByName()
{
	QFETCH(QString, input);
	QFETCH(QString, expected);
	QCOMPARE(StelUtils::getGreekCharByName(input), expected);
}
