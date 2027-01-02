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

#ifndef ASTROCALCPOSITIONSELECTION_HPP
#define ASTROCALCPOSITIONSELECTION_HPP

#include <QObject>
#include <QModelIndex>

class QTreeWidget;

//! Handles row selection and activation for an AstroCalc positions table.
//! Selection follows the focused row; activation is explicit (Enter or double-click).
class AstroCalcPositionSelection : public QObject
{
	Q_OBJECT

public:
	//! Connect to a positions table and install its keyboard event filter.
	//! @param tree The positions table, which owns this handler.
	explicit AstroCalcPositionSelection(QTreeWidget* tree);

signals:
	//! Emitted when the current row changes to a valid position.
	void positionChanged(const QModelIndex& index);
	//! Emitted when a valid position is activated.
	void positionActivated(const QModelIndex& index);

protected:
	//! Handle Return and keypad Enter independently of platform item activation behavior.
	//! @param object The watched object.
	//! @param event The event to filter.
	//! @return true if a position activation key or its shortcut override was handled.
	bool eventFilter(QObject* object, QEvent* event) override;

private:
	QTreeWidget* const tree;
};

#endif // ASTROCALCPOSITIONSELECTION_HPP
