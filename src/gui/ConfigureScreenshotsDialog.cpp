/*
 * Stellarium
 * Copyright (C) 2022 Alexander Wolf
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
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Suite 500, Boston, MA  02110-1335, USA.
*/

#include "ConfigureScreenshotsDialog.hpp"
#include "ui_configureScreenshotsDialog.h"

#include "Dialog.hpp"
#include "StelApp.hpp"

ConfigureScreenshotsDialog::ConfigureScreenshotsDialog() : StelDialog("ConfigureScreenshotsDialog")
{
	ui = new Ui_configureScreenshotsDialogForm;
}

ConfigureScreenshotsDialog::~ConfigureScreenshotsDialog()
{
	delete ui;
	ui=Q_NULLPTR;
}

void ConfigureScreenshotsDialog::retranslate()
{
	if (dialog)
	{
		ui->retranslateUi(dialog);
	}
}

void ConfigureScreenshotsDialog::createDialogContent()
{
	ui->setupUi(dialog);

	//Signals and slots
	connect(&StelApp::getInstance(), &StelApp::languageChanged, this, &ConfigureScreenshotsDialog::retranslate);
	connect(ui->titleBar, &TitleBar::closeClicked, this, &StelDialog::close);
	connect(ui->titleBar, &TitleBar::movedTo, this, &ConfigureScreenshotsDialog::handleMovedTo);

	connectBoolProperty(ui->useDateTimeFileMask, "MainView.flagScreenshotDateFileName");
	connectStringProperty(ui->maskLineEdit, "MainView.screenShotFileMask");
#ifdef HAVE_EXIV2
	connectBoolProperty(ui->exifGroupBox, "MainView.flagScreenShotWriteExif");
	connectBoolProperty(ui->exifHostIDCheckBox, "MainView.flagScreenShotWriteHostID");
	connectStringProperty(ui->artistLineEdit, "MainView.screenShotArtist");
	connectStringProperty(ui->copyrightLineEdit, "MainView.screenShotCopyright");
	connectStringProperty(ui->copyrightTermsLineEdit, "MainView.screenShotTerms");
#else
	ui->artistLabel->hide();
	ui->artistLineEdit->hide();
	ui->copyrightLabel->hide();
	ui->copyrightLineEdit->hide();
#endif
}

