/*
 * Stellarium
 * Copyright (C) 2026 T R Revanth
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

#include "tests/testAstroCalcPositionSelection.hpp"
#include "AstroCalcPositionSelection.hpp"

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QTreeWidget>

QTEST_MAIN(TestAstroCalcPositionSelection)

namespace
{
void populate(QTreeWidget& tree)
{
	tree.setColumnCount(2);
	tree.setSelectionBehavior(QAbstractItemView::SelectRows);
	tree.setEditTriggers(QAbstractItemView::NoEditTriggers);
	for (const QString& name : {QString("Venus"), QString("Mars"), QString("Jupiter")})
		tree.addTopLevelItem(new QTreeWidgetItem({name, QString("1")}));
}
}

void TestAstroCalcPositionSelection::rowNavigationAndActivation()
{
	// StelDialog embeds its widgets in a graphics scene.
	QGraphicsScene scene;
	QGraphicsView view(&scene);
	auto* tree = new QTreeWidget;
	populate(*tree);
	scene.addWidget(tree);
	view.show();
	QCoreApplication::processEvents();

	auto* selection = new AstroCalcPositionSelection(tree);
	QSignalSpy changed(selection, &AstroCalcPositionSelection::positionChanged);
	QSignalSpy activated(selection, &AstroCalcPositionSelection::positionActivated);
	tree->setCurrentItem(tree->topLevelItem(2));
	changed.clear();

	QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
	                 tree->visualItemRect(tree->topLevelItem(0)).center());
	QCOMPARE(changed.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(changed.takeFirst().at(0)).row(), 0);
	QVERIFY(activated.isEmpty());

	QTest::keyClick(tree, Qt::Key_Down);
	QCOMPARE(changed.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(changed.takeFirst().at(0)).row(), 1);
	QTest::keyClick(tree, Qt::Key_Down);
	QCOMPARE(changed.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(changed.takeFirst().at(0)).row(), 2);
	QTest::keyClick(tree, Qt::Key_Up);
	QCOMPARE(changed.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(changed.takeFirst().at(0)).row(), 1);
	QVERIFY(activated.isEmpty());

	QTest::keyClick(tree, Qt::Key_Return);
	QCOMPARE(activated.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(activated.takeFirst().at(0)).row(), 1);
	QTest::keyClick(tree, Qt::Key_Enter);
	QCOMPARE(activated.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(activated.takeFirst().at(0)).row(), 1);

	const QPoint point = tree->visualItemRect(tree->topLevelItem(2)).center();
	QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, point);
	QTest::mouseDClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, point);
	QCOMPARE(activated.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(activated.takeFirst().at(0)).row(), 2);
}

void TestAstroCalcPositionSelection::emptyAndRefilledTable()
{
	QTreeWidget tree;
	populate(tree);
	AstroCalcPositionSelection selection(&tree);
	QSignalSpy changed(&selection, &AstroCalcPositionSelection::positionChanged);
	QSignalSpy activated(&selection, &AstroCalcPositionSelection::positionActivated);
	tree.setCurrentItem(tree.topLevelItem(0));
	changed.clear();

	tree.clear();
	QTest::keyClick(&tree, Qt::Key_Return);
	QTest::keyClick(&tree, Qt::Key_Enter);
	QVERIFY(changed.isEmpty());
	QVERIFY(activated.isEmpty());

	populate(tree);
	tree.setCurrentItem(tree.topLevelItem(1));
	QCOMPARE(changed.size(), 1);
	QCOMPARE(qvariant_cast<QModelIndex>(changed.takeFirst().at(0)).row(), 1);
	QVERIFY(activated.isEmpty());
}

void TestAstroCalcPositionSelection::activationShortcutOverride()
{
	QTreeWidget tree;
	populate(tree);
	AstroCalcPositionSelection selection(&tree);
	QSignalSpy activated(&selection, &AstroCalcPositionSelection::positionActivated);
	tree.setCurrentItem(tree.topLevelItem(0));

	for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter})
	{
		QKeyEvent event(QEvent::ShortcutOverride, key, Qt::NoModifier);
		event.ignore();
		QCoreApplication::sendEvent(&tree, &event);
		QVERIFY(event.isAccepted());
	}
	QVERIFY(activated.isEmpty());
}
