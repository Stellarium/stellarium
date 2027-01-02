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

#include "AstroCalcPositionSelection.hpp"

#include <QKeyEvent>
#include <QTreeWidget>

AstroCalcPositionSelection::AstroCalcPositionSelection(QTreeWidget* tree)
	: QObject(tree)
	, tree(tree)
{
	tree->installEventFilter(this);
	connect(tree->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex& index)
	{
		if (index.isValid())
			emit positionChanged(index);
	});
	connect(tree, &QTreeWidget::doubleClicked, this, &AstroCalcPositionSelection::positionActivated);
}

bool AstroCalcPositionSelection::eventFilter(QObject* object, QEvent* event)
{
	if (object != tree || (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride))
		return QObject::eventFilter(object, event);

	const auto keyEvent = static_cast<QKeyEvent*>(event);
	if (keyEvent->key() != Qt::Key_Enter && keyEvent->key() != Qt::Key_Return)
		return QObject::eventFilter(object, event);

	// Reserve both keys for the positions table, rather than a global shortcut.
	if (event->type() == QEvent::ShortcutOverride)
	{
		keyEvent->accept();
		return true;
	}

	const QModelIndex index = tree->currentIndex();
	if (index.isValid())
		emit positionActivated(index);
	return true;
}
