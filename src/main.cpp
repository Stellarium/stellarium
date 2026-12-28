/*
 * Stellarium
 * Copyright (C) 2002 Fabien Chereau
 * Copyright (C) 2012 Timothy Reaves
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

#include "StelMainView.hpp"
#include "StelSplashScreen.hpp"
#include "StelTranslator.hpp"
#include "StelLogger.hpp"
#include "StelSystemInfo.hpp"
#include "StelFileMgr.hpp"
#include "CLIProcessor.hpp"
#include "StelIniParser.hpp"
#include "StelUtils.hpp"
#include "core/StelVersion.hpp"
#ifdef ENABLE_SCRIPTING
#include "StelScriptOutput.hpp"
#endif

#include <QDebug>

#include <QApplication>
#include <QMessageBox>
#include <QStyleFactory>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScreen>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QTranslator>
#include <QNetworkDiskCache>
#include <QThread>
#include <QThreadPool>


#ifdef Q_OS_MACOS
#include <QEvent>
#include <QFileOpenEvent>
#endif

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QJniEnvironment>
#include <QtCore/private/qjnihelpers_p.h>
#include <QtCore/private/qandroidextras_p.h>
#endif

#include <clocale>

#ifdef Q_OS_WIN
	#include <Windows.h>
	//we use WIN32_LEAN_AND_MEAN so this needs to be included
	//to use timeBeginPeriod/timeEndPeriod
	#include <mmsystem.h>
#endif //Q_OS_WIN

//! @class CustomQTranslator
//! Provides custom i18n support.
class CustomQTranslator : public QTranslator
{
	using QTranslator::translate;
public:
	bool isEmpty() const override { return false; }

	//! Overrides QTranslator::translate().
	//! Calls StelTranslator::qtranslate().
	//! @param context Qt context string - IGNORED.
	//! @param sourceText the source message.
	//! @param comment optional parameter
	QString translate(const char *context, const char *sourceText, const char *disambiguation = Q_NULLPTR, int n = -1) const override
	{
		Q_UNUSED(context)
		Q_UNUSED(n)
		return StelTranslator::globalTranslator->qtranslate(sourceText, disambiguation);
	}
};

class StelApplication : public QApplication
{
public:
	StelApplication(int &argc, char **argv)
		: QApplication(argc, argv)
	{
	}

	#ifdef Q_OS_MACOS
	bool event(QEvent *event) override
	{
		if (event->type() == QEvent::FileOpen)
		{
			QFileOpenEvent *openEvent = static_cast<QFileOpenEvent *>(event);
			QString script = openEvent->file();
			if (script.endsWith(".ssc"))
				qApp->setProperty("onetime_startup_script", script);
		}

		return QApplication::event(event);
	}
	#endif
};


//! Copies the default configuration file.
//! This function copies the default_cfg.ini file to config.ini (or other
//! name specified on the command line located in the user data directory.
void copyDefaultConfigFile(const QString& newPath)
{
	QString defaultConfigFilePath = StelFileMgr::findFile("data/default_cfg.ini");
	if (defaultConfigFilePath.isEmpty())
		qFatal("ERROR copyDefaultConfigFile failed to locate data/default_cfg.ini. Please check your installation.");
	QFile defaultConfigFile(defaultConfigFilePath);
	if (!StelFileMgr::exists(newPath) && !defaultConfigFile.copy(newPath))
	{
		qFatal("ERROR copyDefaultConfigFile failed to copy %s to %s: %s",
		       qPrintable(defaultConfigFilePath), qPrintable(newPath),
		       qPrintable(defaultConfigFile.errorString()));
	}
	QFile::setPermissions(newPath, QFile::permissions(newPath) | QFileDevice::WriteOwner);
}

//! Removes all items from the cache.
void clearCache()
{
	QNetworkDiskCache* cacheMgr = new QNetworkDiskCache();
	cacheMgr->setCacheDirectory(StelFileMgr::getCacheDir());
	cacheMgr->clear(); // Removes all items from the cache.
}

// Main stellarium procedure
int main(int argc, char **argv)
{
#ifdef Q_OS_ANDROID
	// adb logcat output already contains timestamps and log level, no need to add them to our emitted string
	qSetMessagePattern("%{if-category}[%{category}] %{endif}%{message}");
#else
	qSetMessagePattern("[%{time process}][%{if-debug}DBG %{endif}"
	                                     "%{if-info}INFO%{endif}"
	                                     "%{if-warning}WARN%{endif}"
	                                     "%{if-critical}CRIT%{endif}"
	                                     "%{if-fatal}FATAL%{endif}]%{if-category} [%{category}]%{endif} %{message}");
#endif
	Q_INIT_RESOURCE(mainRes);
#ifndef NO_GUI
	Q_INIT_RESOURCE(guiRes);
#endif

	// Log command line arguments.
	QString argStr;
	QStringList argList;
	for (int i=0; i<argc; ++i)
	{
		argList << argv[i];
		argStr += QString("%1 ").arg(argv[i]);
	}

#ifdef Q_OS_WIN
	// Fix for the speeding system clock bug on systems that use ACPI
	// See http://support.microsoft.com/kb/821893
	UINT timerGrain = 1;
	if (timeBeginPeriod(timerGrain) == TIMERR_NOCANDO)
	{
		// If this is too fine a grain, try the lowest value used by a timer
		timerGrain = 5;
		if (timeBeginPeriod(timerGrain) == TIMERR_NOCANDO)
			timerGrain = 0;
	}
#endif

	// Fix for ugly display some glyphs in Qt 6.9+
	// See https://github.com/Stellarium/stellarium/issues/4284
	qputenv("QT_DISABLE_EMOJI_SEGMENTER", "1");

	QCoreApplication::setApplicationName("stellarium");
	QCoreApplication::setApplicationVersion(StelUtils::getApplicationPublicVersion());
	QCoreApplication::setOrganizationDomain("stellarium.org");
	QCoreApplication::setOrganizationName("stellarium");
	QGuiApplication::setDesktopFileName("org.stellarium.Stellarium");

	QCoreApplication::setAttribute(Qt::AA_CompressHighFrequencyEvents);
	// Support high DPI pixmaps and fonts
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps, true);
	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
#endif
	if (argList.contains("--scale-gui")) // Variable QT_SCALE_FACTOR should be defined before app will be created!
		qputenv("QT_SCALE_FACTOR", CLIProcessor::argsGetOptionWithArg(argList, "", "--scale-gui", "").toString().toLatin1());

	#if defined(Q_OS_MACOS)
	QFileInfo appInfo(QString::fromUtf8(argv[0]));
	QDir appDir(appInfo.absolutePath());
	appDir.cdUp();
	QCoreApplication::addLibraryPath(appDir.absoluteFilePath("PlugIns"));
	#elif defined(Q_OS_WIN)
	QFileInfo appInfo(QString::fromUtf8(argv[0]));
	QCoreApplication::addLibraryPath(appInfo.absolutePath());
	#endif	

	StelApplication::setDesktopSettingsAware(false);

	// This must be run before QGuiApplication, otherwise it'll have no effect.
	CLIProcessor::parseCLIArgsPreQApp(argList);

	StelApplication::setStyle(QStyleFactory::create("Fusion"));
	// The QApplication MUST be created before the StelFileMgr is initialized.
	StelApplication app(argc, argv);

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	// Follow vague hint from https://stackoverflow.com/questions/70152818/no-space-between-letters-in-text
	// For some absurd reason, Qt6 needs some initialisation kick so that the font engine starts working.
	// Else all characters are squashed together.
	QSize absurdInitBugSize=QFontMetrics(qApp->font()).size(Qt::TextSingleLine, "A really absurd bug!");
	Q_ASSERT(absurdInitBugSize.width()>0);
	Q_UNUSED(absurdInitBugSize)
#endif

	// QApplication sets current locale, but
	// we need scanf()/printf() and friends to always work in the C locale,
	// otherwise configuration/INI file parsing will be erroneous.
	setlocale(LC_NUMERIC, "C");

#ifdef Q_OS_ANDROID
	const int sdkVersion = QNativeInterface::QAndroidApplication::sdkVersion();
	if (sdkVersion >= 23 && sdkVersion < 30)
	{
		// StelFileMgr needs to read the data files installed on shared storage before startup can continue.
		const QString permission = QStringLiteral("android.permission.READ_EXTERNAL_STORAGE");
		const QString dataRoot = qEnvironmentVariable("STELLARIUM_DATA_ROOT", ".");
		if (QtAndroidPrivate::checkPermission(permission).result() != QtAndroidPrivate::Authorized &&
		    !QFile(dataRoot + "/" CHECK_FILE).open(QIODevice::ReadOnly) &&
		    !QFile::exists("assets:/" CHECK_FILE))
		{
			auto request = QtAndroidPrivate::requestPermission(permission);
			request.waitForFinished();
			if (request.resultCount() == 0 || request.result() != QtAndroidPrivate::Authorized)
			{
				qCritical() << "Read access to shared Stellarium data denied.";
				return 1;
			}
		}
	}
	// The all-files access check and settings action require Android 11 (API level 30).
	else if (sdkVersion >= 30 &&
	         !QJniObject::callStaticMethod<jboolean>("android/os/Environment", "isExternalStorageManager"))
	{
		QJniEnvironment env;
		QJniObject activity = QtAndroidPrivate::activity();
		jclass android_content_Context =env->GetObjectClass(activity.object());
		jmethodID midGetPackageName = env->GetMethodID(android_content_Context,"getPackageName", "()Ljava/lang/String;");
		QJniObject packageName= env->CallObjectMethod(activity.object(), midGetPackageName);
		QJniObject filepermit = QJniObject::getStaticObjectField( "android/provider/Settings", "ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION","Ljava/lang/String;" );
		QJniObject parsedUri  = QJniObject::callStaticObjectMethod("android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", QJniObject::fromString("package:"+packageName.toString()).object());
		QJniObject intent("android/content/Intent", "(Ljava/lang/String;Landroid/net/Uri;)V", filepermit.object<jstring>(), parsedUri.object());
		QtAndroidPrivate::startActivity(intent, 0);
	}
#endif

	// Init the file manager
	StelFileMgr::init();

	// add contents of STEL_OPTS environment variable.
	QString envStelOpts(qgetenv("STEL_OPTS").constData());
	if (!envStelOpts.isEmpty())
	{
		argList+= envStelOpts.split(" ");
		argStr += " " + envStelOpts;
	}
	//save the modified arg list as an app property for later use
	qApp->setProperty("stelCommandLine", argList);

	// Parse for first set of CLI arguments - stuff we want to process before other
	// output, such as --help and --version
	#ifdef Q_OS_WIN
	if (argList.contains("--help") || argList.contains("--version") || argList.contains("--list-landscapes"))
	{
		// attach console of parent process and redirect output stream
		AttachConsole(ATTACH_PARENT_PROCESS);
		freopen("CONOUT$", "w", stdout);
	}
	#endif
	CLIProcessor::parseCLIArgsPreConfig(argList);

	// Start logging.
	QString logName = StelFileMgr::getUserDir()+ "/log.txt"; // Default file path and file name
	try
	{
		// Expected: absolute file path or empty string (default file path and file name)
		QString logFileName = CLIProcessor::argsGetOptionWithArg(argList, "-l", "--log-file", "").toString();
		if (!logFileName.isEmpty())
		{
			if (logFileName.contains("/") || logFileName.contains("\\"))
			{
				QFileInfo fi(logFileName);
				logName = fi.absoluteFilePath();
			}
			else
				logName = StelFileMgr::getUserDir()+ "/" + logFileName; // just a file name - let's use User Directory
		}
	}
	catch (std::runtime_error& e)
	{
		qWarning() << "While processing --log-file option: " << e.what() << ". Using \"log.txt\"";
		logName = StelFileMgr::getUserDir()+ "/log.txt"; // Back to default value
	}
	StelLogger::init(logName);
	StelLogger::writeLog(argStr);

	// OK we start the full program.
	// Print the console splash and get on with loading the program
	QString versionLine = QString("This is %1 (v%2) - %3").arg(StelUtils::getApplicationName(), StelUtils::getApplicationVersion(), STELLARIUM_URL);
	QString copyrightLine = STELLARIUM_COPYRIGHT;
	int maxLength = qMax(versionLine.size(), copyrightLine.size());
	qInfo() << qPrintable(QString(" %1").arg(QString().fill('-', maxLength+2)));
	qInfo() << qPrintable(QString("[ %1 ]").arg(versionLine.leftJustified(maxLength, ' ')));
	qInfo() << qPrintable(QString("[ %1 ]").arg(copyrightLine.leftJustified(maxLength, ' ')));
	qInfo() << qPrintable(QString(" %1").arg(QString().fill('-', maxLength+2)));
	printSystemInfo();
	qInfo().noquote() << "Writing log file to:" << QDir::toNativeSeparators(StelLogger::getLogFileName());
	qInfo() << "File search paths:";
	int n=0;
	for (const auto& i : StelFileMgr::getSearchPaths())
	{
		qInfo().noquote().nospace() << "- [" << n << "]: " << QDir::toNativeSeparators(i);
		++n;
	}

	// Now manage the loading of the proper config file
	QString configName;
	try
	{
		configName = CLIProcessor::argsGetOptionWithArg(argList, "-c", "--config-file", "config.ini").toString();
	}
	catch (std::runtime_error& e)
	{
		qWarning().noquote() << "While looking for --config-file option:" << e.what() << ". Using \"config.ini\"";
		configName = "config.ini";
	}

	QString configFileFullPath = StelFileMgr::findFile(configName, StelFileMgr::Flags(StelFileMgr::Writable|StelFileMgr::File));
	if (configFileFullPath.isEmpty())
	{
		configFileFullPath = StelFileMgr::findFile(configName, StelFileMgr::New);
		if (configFileFullPath.isEmpty())
			qFatal("Could not create configuration file %s.", qPrintable(configName));
	}

	QSettings* confSettings = Q_NULLPTR;
	if (StelFileMgr::exists(configFileFullPath))
	{
		confSettings = new QSettings(configFileFullPath, StelIniFormat, Q_NULLPTR);
		// Implement "restore default settings" feature.
		bool restoreDefaultConfigFile = false;
		if (CLIProcessor::argsGetOption(argList, "", "--restore-defaults"))
			restoreDefaultConfigFile=true;
		else
			restoreDefaultConfigFile = confSettings->value("main/restore_defaults", false).toBool();

		if (!restoreDefaultConfigFile)
		{
			QString version = confSettings->value("main/version", "0.0.0").toString();
			if (version!=QString(STELLARIUM_PUBLIC_VERSION))
			{
				QTextStream istr(&version);
				char tmp;
				int v1=0;
				int v2=0;
				istr >> v1 >> tmp >> v2;
				// Config versions less than 0.6.0 are not supported, otherwise we will try to use it
				if (v1==0 && v2<6)
				{
					// The config file is too old to try an import
					qDebug().noquote() << "The current config file is from a version too old for parameters to be imported ("
							 << (version.isEmpty() ? "<0.6.0" : version) << ").\n"
							 << "It will be replaced by the default config file.";
					restoreDefaultConfigFile = true;
				}
				else
				{
					qDebug() << "Attempting to use an existing older config file.";
					confSettings->setValue("main/version", QString(STELLARIUM_PUBLIC_VERSION)); // Upgrade version of config.ini
					clearCache();
					qDebug() << "Cleared cache and updated config.ini...";
				}
			}
		}

		if (restoreDefaultConfigFile)
		{
			if (confSettings)
				delete confSettings;

			QString backupFile(configFileFullPath.left(configFileFullPath.length()-3) + QString("old"));
			if (QFileInfo::exists(backupFile))
				QFile(backupFile).remove();

			QFile(configFileFullPath).rename(backupFile);
			copyDefaultConfigFile(configFileFullPath);
			confSettings = new QSettings(configFileFullPath, StelIniFormat);
			qWarning().noquote() << "Resetting defaults config file. Previous config file was backed up in" << QDir::toNativeSeparators(backupFile);
			clearCache();
		}
	}
	else
	{
		qDebug().noquote() << "Config file" << QDir::toNativeSeparators(configFileFullPath) << "does not exist. Copying the default file.";
		copyDefaultConfigFile(configFileFullPath);
		confSettings = new QSettings(configFileFullPath, StelIniFormat);
	}

	Q_ASSERT(confSettings);
	qInfo().noquote() << "Config file:" << QDir::toNativeSeparators(configFileFullPath);

	QSurfaceFormat::setDefaultFormat(StelMainView::getDesiredGLFormat(confSettings));

	#ifdef ENABLE_SCRIPTING
	QString outputFile = StelFileMgr::getUserDir()+"/output.txt";
	if (confSettings->value("main/use_separate_output_file", false).toBool())
		outputFile = StelFileMgr::getUserDir()+"/output-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")+".txt";
	StelScriptOutput::init(outputFile);
	#endif

	// Override config file values from CLI.
	CLIProcessor::parseCLIArgsPostConfig(argList, confSettings);

	StelFileMgr::setObsListDir(confSettings->value("main/observinglists_dir", StelFileMgr::getUserDir()).toString());

	// Add the Noto & DejaVu fonts that we use everywhere in the program
	const QStringList customFonts = { "NotoSans-Regular.ttf", "NotoSansMono-Regular.ttf", "NotoSansSC-Regular.otf", "DejaVuSans.ttf", "DejaVuSansMono.ttf" };
	for (auto &font: std::as_const(customFonts))
	{
		QString customFont = StelFileMgr::findFile(QString("data/%1").arg(font));
		if (!customFont.isEmpty())
			QFontDatabase::addApplicationFont(customFont);
	}
	
	QString fileFont = confSettings->value("gui/base_font_file", "").toString();
	if (!fileFont.isEmpty())
	{
		const QString& afName = StelFileMgr::findFile(QString("data/%1").arg(fileFont));
		if (!afName.isEmpty() && !afName.contains("file not found"))
			QFontDatabase::addApplicationFont(afName);
		else
			qWarning().noquote() << "ERROR while loading custom font:" << QDir::toNativeSeparators(fileFont);
	}

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	// Set OS-dependent fallback fonts to retrieve missing glyphs if the main font does not provide them
#ifdef Q_OS_WIN
	QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Cuneiform, "Segoe UI Historic");
	QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_EgyptianHieroglyphs, "Segoe UI Historic");
	QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Mongolian, "Mongolian Baiti");
#endif
#endif

	// Set the default application font and font size.
	// Note that style sheet will possibly override this setting.
	// Use QApplication::setFont() rather than QGuiApplication::setFont(): only the former also resets
	// the per-widget-class fonts that some platform themes (notably macOS) assign to e.g. QCheckBox,
	// QLabel and QPushButton, which would otherwise keep the system font and ignore our font size.
	QString baseFont = confSettings->value("gui/base_font_name", "Noto Sans").toString();
	QFont tmpFont(baseFont);
	tmpFont.setPixelSize(confSettings->value("gui/gui_font_size", DEFAULT_FONT_SIZE).toInt());
	QApplication::setFont(tmpFont);

	if (qApp->property("onetime_fontinfo").toBool())
	{
		qInfo() << "=======================================================================";
		StelApp::getInstance().dumpFontInfo();
		qInfo() << "=======================================================================";
	}

	// Initialize translator feature
	StelTranslator::init(StelFileMgr::getInstallationDir() + "/data/languages.tab");
	
	// Use our custom translator for Qt translations as well
	CustomQTranslator trans;
	app.installTranslator(&trans);

	StelMainView mainWin(confSettings);

	int screen = confSettings->value("video/screen_number", 0).toInt();
	if (screen < 0 || screen >= qApp->screens().count())
	{
		qWarning().noquote() << "Screen" << screen << "not found";
		screen = 0;
	}
	const auto qscreen = qApp->screens().at(screen);
	const QRect screenGeom = qscreen->geometry();

	const auto virtSize = QSize(confSettings->value("video/screen_w", screenGeom.width()).toInt(),
								confSettings->value("video/screen_h", screenGeom.height()).toInt());
	const auto pixelRatio = qscreen->devicePixelRatio();
	const auto size = QSize(std::lround(virtSize.width()/pixelRatio),
				    std::lround(virtSize.height()/pixelRatio));
	mainWin.resize(size);

	const bool fullscreen = confSettings->value("video/fullscreen", true).toBool();
	if (fullscreen)
	{
		// The "+1" below is to work around Linux/Gnome problem with mouse focus.
		mainWin.move(screenGeom.x()+1, screenGeom.y()+1);
		// The fullscreen window appears on screen where is the majority of
		// the normal window. Therefore we crop the normal window to the
		// screen area to ensure that the majority is not on another screen.
		mainWin.setGeometry(mainWin.geometry() & screenGeom);
		// This shows the window. Don't call mainWin.show() after this, or
		// it will replace fullscreen with the platform default, which is
		// "maximized" on Android, not "fullscreen".
		// A notable difference is that in maximized state the notification
		// bar overlap the app screen, absorbing taps and making it impossible
		// to drag windows from there or select stars.
		mainWin.setFullScreen(true);
	}
	else
	{
		const int x = confSettings->value("video/screen_x", 0).toInt();
		const int y = confSettings->value("video/screen_y", 0).toInt();
		mainWin.move(screenGeom.x() + x/pixelRatio,
			     screenGeom.y() + y/pixelRatio);
		mainWin.show();
	}

	SplashScreen::finish(&mainWin);
	qDebug() << "Max thread count (Global Pool): " << QThreadPool::globalInstance()->maxThreadCount();
	// Share available cores with the TextureLoader and other jobs
	//QThreadPool::globalInstance()->setMaxThreadCount(qMax(1,QThread::idealThreadCount()/2-1));
	app.exec();
	mainWin.deinit();

	delete confSettings;
	StelLogger::deinit();

	#ifdef Q_OS_WIN
	if(timerGrain)
		timeEndPeriod(timerGrain);
	#endif //Q_OS_WIN

	return 0;
}

