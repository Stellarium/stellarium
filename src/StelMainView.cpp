/*
 * Stellarium
 * Copyright (C) 2007 Fabien Chereau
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

#define MOUSE_TRACKING

#include "StelMainView.hpp"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelFileMgr.hpp"
#include "StelProjector.hpp"
#include "StelPainter.hpp"
#include "StelGui.hpp"
#include "SkyGui.hpp"
#include "StelTranslator.hpp"
#include "StelUtils.hpp"
#include "StelActionMgr.hpp"
#include "StelOpenGL.hpp"
#include "StelOpenGLArray.hpp"
#include "StelProjector.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QOpenGLWidget>
#include <QApplication>
#include <QGuiApplication>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsAnchorLayout>
#include <QGraphicsWidget>
#include <QGraphicsEffect>
#include <QIcon>
#include <QImageWriter>
#include <QMoveEvent>
#include <QPluginLoader>
#include <QScreen>
#include <QSettings>
#include <QRegularExpression>
#include <QtPlugin>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStorageInfo>
#ifdef HAVE_EXIV2
// To write EXIF metadata in screenshots
#include <cstdlib>
#include <limits>
#include <sstream>
#include <exiv2/exiv2.hpp>
#include "StelObjectMgr.hpp"
#include "StelModuleMgr.hpp"
#include "StelMovementMgr.hpp"
#include "Landscape.hpp"
#include "LandscapeMgr.hpp"
#include "StelPropertyMgr.hpp"
#include "StelLocation.hpp"
#include "CustomObjectMgr.hpp"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#endif
#ifdef Q_OS_ANDROID
	#include "StelMovementMgr.hpp"
	#include "StelObjectMgr.hpp"
	#include <QGraphicsProxyWidget>
	#include <QJniObject>
	#include <QShortcut>
#endif
#ifdef Q_OS_WIN
	#include <Windows.h>
	#include <WinUser.h>
#endif
#include <QPinchGesture>
#include <QOpenGLShader>
#include <QOpenGLShaderProgram>
#include <QOpenGLFramebufferObject>
#include <QOpenGLPaintDevice>
#ifdef OPENGL_DEBUG_LOGGING
#include <QOpenGLDebugLogger>
#endif
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(mainview, "stel.MainView")

#include <clocale>

#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY
# define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

// Initialize static variables
StelMainView* StelMainView::singleton = Q_NULLPTR;

class StelGLWidget : public QOpenGLWidget
{
public:
	StelGLWidget(const QSurfaceFormat& fmt, StelMainView* parent)
		:
		  QOpenGLWidget(parent),
		  parent(parent),
		  initialized(false)
	{
		qDebug()<<"StelGLWidget constructor";
		setFormat(fmt);

		//because we always draw the full background,
		//lets skip drawing the system background
		setAttribute(Qt::WA_OpaquePaintEvent);
		setAttribute(Qt::WA_AcceptTouchEvents);
		setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents);
		setAutoFillBackground(false);
	}

	~StelGLWidget() override
	{
		qDebug()<<"StelGLWidget destroyed";
	}

	void initializeGL() override
	{
		if(initialized)
		{
			qWarning()<<"Double initialization, should not happen";
			Q_ASSERT(false);
			return;
		}

		//This seems to be the correct place to initialize all
		//GL related stuff of the application
		//this includes all the init() calls of the modules

		QOpenGLContext* ctx = context();
		Q_ASSERT(ctx == QOpenGLContext::currentContext());
		StelOpenGL::mainContext = ctx; //throw an error when StelOpenGL functions are executed in another context

		qDebug().nospace() << "initializeGL(windowWidth = " << width() << ", windowHeight = " << height() << ")";
		qInfo() << "OpenGL supported version: " << QString(reinterpret_cast<const char*>(ctx->functions()->glGetString(GL_VERSION)));
		qInfo() << "Current Format: " << this->format();

		if (qApp->property("onetime_opengl_compat").toBool())
		{
			// This may not return the version number set previously!
			qDebug() << "StelGLWidget context format version:" << ctx->format().majorVersion() << "." << context()->format().minorVersion();
			qDebug() << "StelGLWidget has CompatibilityProfile:" << (ctx->format().profile()==QSurfaceFormat::CompatibilityProfile ? "yes" : "no") << "(" <<context()->format().profile() << ")";
		}

		// A message box which opens during the initialization lets Qt paint the main view too early: the OpenGL
		// widget has no framebuffer yet, and the plugins are not initialized. So no updates until all is ready.
		parent->setUpdatesEnabled(false);
		parent->init();
		initialized = true;
		parent->setUpdatesEnabled(true);
	}

protected:
	void paintGL() override
	{
		//this is actually never called because the
		//QGraphicsView intercepts the paint event
		//we have to draw in the background of the scene
		//or as a QGraphicsItem
		qDebug()<<"paintGL";
	}
	void resizeGL(int w, int h) override
	{
		//we probably can ignore this method,
		//it seems it is also never called
		qDebug()<<"resizeGL"<<w<<h;
	}

private:
	StelMainView* parent;
	bool initialized;
};

// A custom QGraphicsEffect to apply the night mode on top of the screen.
class NightModeGraphicsEffect : public QGraphicsEffect
{
public:
	NightModeGraphicsEffect(StelMainView* parent = Q_NULLPTR)
		: QGraphicsEffect(parent),
		  parent(parent), fbo(Q_NULLPTR),
		  vbo(QOpenGLBuffer::VertexBuffer)
	{
		Q_ASSERT(parent->glContext() == QOpenGLContext::currentContext());

		program = new QOpenGLShaderProgram(this);
		const auto vertexCode = StelOpenGL::globalShaderPrefix(StelOpenGL::VERTEX_SHADER) +
				"ATTRIBUTE highp vec4 a_pos;\n"
				"ATTRIBUTE highp vec2 a_texCoord;\n"
				"VARYING highp   vec2 v_texCoord;\n"
				"void main(void)\n"
				"{\n"
				"v_texCoord = a_texCoord;\n"
				"gl_Position = a_pos;\n"
				"}\n";
		const auto fragmentCode = StelOpenGL::globalShaderPrefix(StelOpenGL::FRAGMENT_SHADER) +
				"VARYING highp vec2 v_texCoord;\n"
				"uniform sampler2D  u_source;\n"
				"void main(void)\n"
				"{\n"
				"	mediump vec3 color = texture2D(u_source, v_texCoord).rgb;\n"
				"	mediump float luminance = max(max(color.r, color.g), color.b);\n"
				"	FRAG_COLOR = vec4(luminance, luminance * 0.3, 0.0, 1.0);\n"
				"}\n";
		program->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexCode);
		program->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentCode);
		program->link();
		vars.pos = program->attributeLocation("a_pos");
		vars.texCoord = program->attributeLocation("a_texCoord");
		vars.source = program->uniformLocation("u_source");

		vbo.create();
		struct VBOData
		{
			const GLfloat pos[8] = {-1, -1, +1, -1, -1, +1, +1, +1};
			const GLfloat texCoord[8] = {0, 0, 1, 0, 0, 1, 1, 1};
		} vboData;
		posOffset = offsetof(VBOData, pos);
		texCoordOffset = offsetof(VBOData, texCoord);
		vbo.bind();
		vbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
		vbo.allocate(&vboData.pos, sizeof vboData);
		if(vao.create())
		{
			vao.bind();
			setupCurrentVAO();
			vao.release();
		}
		vbo.release();
	}

	~NightModeGraphicsEffect() override
	{
		// NOTE: Why Q_ASSERT is here?
		//Q_ASSERT(parent->glContext() == QOpenGLContext::currentContext());
		//clean up fbo
		delete fbo;
	}
protected:
	void draw(QPainter* painter) override
	{
		Q_ASSERT(parent->glContext() == QOpenGLContext::currentContext());
		QOpenGLFunctions* gl = QOpenGLContext::currentContext()->functions();

		QPaintDevice* paintDevice = painter->device();

		int mainFBO;
		gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &mainFBO);

		double pixelRatio = paintDevice->devicePixelRatioF();
		QSize size(static_cast<int>(paintDevice->width() * pixelRatio), static_cast<int>(paintDevice->height() * pixelRatio));
		if (fbo && fbo->size() != size)
		{
			delete fbo;
			fbo = Q_NULLPTR;
		}
		if (!fbo)
		{
			QOpenGLFramebufferObjectFormat format;
			format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
			format.setInternalTextureFormat(GL_RGBA);
			fbo = new QOpenGLFramebufferObject(size, format);
		}

		// we have to use our own paint device
		// we need this because using the original paint device (QOpenGLWidgetPaintDevice when used with QOpenGLWidget) will rebind the default FBO randomly
		// but using 2 GL painters at the same time can mess up the GL state, so we should close the old one first

		// stop drawing to the old paint device to make sure state is reset correctly
		painter->end();

		// create our paint device
		QOpenGLPaintDevice fboPaintDevice(size);
		fboPaintDevice.setDevicePixelRatio(pixelRatio);

		fbo->bind();
		painter->begin(&fboPaintDevice);
		drawSource(painter);
		painter->end();

		painter->begin(paintDevice);

		bindVAO();
		//painter->beginNativePainting();
		program->bind();
		program->setUniformValue(vars.source, 0);
		gl->glBindTexture(GL_TEXTURE_2D, fbo->texture());
		gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		program->release();
		//painter->endNativePainting();
		releaseVAO();
	}

	//! Binds actual VAO if it's supported, sets up the relevant state manually otherwise.
	void bindVAO()
	{
		if(vao.isCreated())
			vao.bind();
		else
			setupCurrentVAO();
	}
	//! Sets the vertex attribute states for the currently bound VAO so that glDraw* commands can work.
	void setupCurrentVAO()
	{
		vbo.bind();
		program->setAttributeBuffer(vars.pos, GL_FLOAT, posOffset, 2, 0);
		program->setAttributeBuffer(vars.texCoord, GL_FLOAT, texCoordOffset, 2, 0);
		vbo.release();
		program->enableAttributeArray(vars.pos);
		program->enableAttributeArray(vars.texCoord);
	}
	//! Binds zero VAO if VAO is supported, manually disables the relevant vertex attributes otherwise.
	void releaseVAO()
	{
		if(vao.isCreated())
		{
			vao.release();
		}
		else
		{
			program->disableAttributeArray(vars.pos);
			program->disableAttributeArray(vars.texCoord);
		}
	}

private:
	StelMainView* parent;
	QOpenGLFramebufferObject* fbo;
	QOpenGLShaderProgram *program;
	struct {
		int pos;
		int texCoord;
		int source;
	} vars;
	int posOffset, texCoordOffset;
	QOpenGLVertexArrayObject vao;
	QOpenGLBuffer vbo;
};

class StelGraphicsScene : public QGraphicsScene
{
public:
	StelGraphicsScene(StelMainView* parent)
		: QGraphicsScene(parent), parent(parent)
	{
		qDebug()<<"StelGraphicsScene constructor";
	}

protected:
	void keyPressEvent(QKeyEvent* event) override
	{
		// Try to trigger a global shortcut.
		StelActionMgr* actionMgr = StelApp::getInstance().getStelActionManager();
		if (actionMgr->pushKey(event->key() + int(event->modifiers()), true)) {
			event->setAccepted(true);
			parent->thereWasAnEvent(); // Refresh screen ASAP
			return;
		}
		//pass event on to items otherwise
		QGraphicsScene::keyPressEvent(event);
	}

private:
	StelMainView* parent;
};

class StelRootItem : public QGraphicsObject
{
public:
	StelRootItem(StelMainView* mainView, QGraphicsItem* parent = Q_NULLPTR)
		: QGraphicsObject(parent),
		  mainView(mainView),
		  skyBackgroundColor(0.f,0.f,0.f)
	{
		setFlags(QGraphicsItem::ItemClipsToShape | QGraphicsItem::ItemClipsChildrenToShape | QGraphicsItem::ItemIsFocusable);

		setAcceptHoverEvents(true);

		setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
		previousPaintTime = StelApp::getTotalRunTime();
	}

	void setSize(const QSize& size)
	{
		prepareGeometryChange();
		rect.setSize(size);
		if (StelApp::isInitialized())
		{
			const auto& app = StelApp::getInstance();
			StelCore *core = app.getCore();
			if (core && core->getJD()!=0.0)
				core->setClearSkyOnce();
		}
	}

	//! Set the sky background color. Everything else than black creates a work of art!
	void setSkyBackgroundColor(Vec3f color) { skyBackgroundColor=color; }

	//! Get the sky background color. Everything else than black creates a work of art!
	Vec3f getSkyBackgroundColor() const { return skyBackgroundColor; }


protected:
	void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override
	{
		Q_UNUSED(option)
		Q_UNUSED(widget)

		//a sanity check
		Q_ASSERT(mainView->glContext() == QOpenGLContext::currentContext());

		StelApp& app = StelApp::getInstance();

		// This can change even on the screen even without actual system settings change.
		// E.g. in KWin 6.1.5 with Wayland backend, if we set 150% scale in System Settings,
		// the app first gets device pixel ratio of 200%, then the widgets are rescaled to 150%
		// while the screen still remains at 200%. This is ugly, and shouldn't behave like this,
		// but the following call seems to be enough to get things working right.
		app.setDevicePixelsPerPixel(mainView->devicePixelRatioF());

		const double now = StelApp::getTotalRunTime();
		double dt = now - previousPaintTime;
		//qDebug()<<"dt"<<dt;
		previousPaintTime = now;

		//important to call this, or Qt may have invalid state after we have drawn (wrong textures, etc...)
		painter->beginNativePainting();

		//fix for bug LP:1628072 caused by QTBUG-56798
#ifndef QT_NO_DEBUG
		StelOpenGL::clearGLErrors();
#endif

		//update and draw
		app.update(dt); // may also issue GL calls
		app.draw();
		painter->endNativePainting();

		mainView->drawEnded();
	}

	QRectF boundingRect() const override
	{
		return rect;
	}

	//*** Main event handlers to pass on to StelApp ***//
	void mousePressEvent(QGraphicsSceneMouseEvent *event) override
	{
		QMouseEvent ev = convertMouseEvent(event);
		StelApp::getInstance().handleClick(&ev);
		event->setAccepted(ev.isAccepted());
		if(ev.isAccepted())
			mainView->thereWasAnEvent();
	}

	void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override
	{
		QMouseEvent ev = convertMouseEvent(event);
		StelApp::getInstance().handleClick(&ev);
		event->setAccepted(ev.isAccepted());
		if(ev.isAccepted())
			mainView->thereWasAnEvent();
	}

#ifndef MOUSE_TRACKING
	void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override
	{
		QMouseEvent ev = convertMouseEvent(event);
		QPointF pos = ev.pos();
		event->setAccepted(StelApp::getInstance().handleMove(pos.x(), pos.y(), ev.buttons()));
		if(event->isAccepted())
			mainView->thereWasAnEvent();
	}
#endif

	void wheelEvent(QGraphicsSceneWheelEvent *event) override
	{
		QPointF pos = event->scenePos();
		pos.setY(rect.height() - 1 - pos.y());
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
		QWheelEvent newEvent(pos, event->screenPos(), QPoint(event->delta(), 0), QPoint(event->delta(), 0), event->buttons(), event->modifiers(), Qt::ScrollUpdate, false);
#else
		QWheelEvent newEvent(QPoint(static_cast<int>(pos.x()),static_cast<int>(pos.y())), event->delta(), event->buttons(), event->modifiers(), event->orientation());
#endif
		StelApp::getInstance().handleWheel(&newEvent);
		event->setAccepted(newEvent.isAccepted());
		if(newEvent.isAccepted())
			mainView->thereWasAnEvent();
	}

	void keyPressEvent(QKeyEvent *event) override
	{
		StelApp::getInstance().handleKeys(event);
		if(event->isAccepted())
			mainView->thereWasAnEvent();
	}

	void keyReleaseEvent(QKeyEvent *event) override
	{
		StelApp::getInstance().handleKeys(event);
		if(event->isAccepted())
			mainView->thereWasAnEvent();
	}

private:
	//! Helper function to convert a QGraphicsSceneMouseEvent to a QMouseEvent suitable for StelApp consumption
	QMouseEvent convertMouseEvent(QGraphicsSceneMouseEvent *event) const
	{
		//convert graphics scene mouse event to widget style mouse event
		QEvent::Type t = QEvent::None;
		switch(event->type())
		{
			case QEvent::GraphicsSceneMousePress:
				t = QEvent::MouseButtonPress;
				break;
			case QEvent::GraphicsSceneMouseRelease:
				t = QEvent::MouseButtonRelease;
				break;
			case QEvent::GraphicsSceneMouseMove:
				t = QEvent::MouseMove;
				break;
			case QEvent::GraphicsSceneMouseDoubleClick:
				//note: the old code seems to have ignored double clicks
				// and handled them the same as normal mouse presses
				//if we ever want to handle double clicks, switch out these lines
				t = QEvent::MouseButtonDblClick;
				//t = QEvent::MouseButtonPress;
				break;
			default:
				//warn in release and assert in debug
				qWarning("Unhandled mouse event type %d",event->type());
				Q_ASSERT(false);
		}

		QPointF pos = event->scenePos();
		//Y needs to be inverted
		pos.setY(rect.height() - 1 - pos.y());
		return QMouseEvent(t,pos,event->button(),event->buttons(),event->modifiers());
	}

	QRectF rect;
	double previousPaintTime;
	StelMainView* mainView;
	Vec3f skyBackgroundColor;           //! color which is used to initialize the frame. Should be black, but for some applications e.g. dark blue may be preferred.
};

//! Initialize and render Stellarium gui.
class StelGuiItem : public QGraphicsWidget
{
public:
	StelGuiItem(const QSize& size, QGraphicsItem* parent = Q_NULLPTR)
		: QGraphicsWidget(parent)
	{
		resize(size);
		StelApp::getInstance().getGui()->init(this);
		inited=true;
	}

protected:
	void resizeEvent(QGraphicsSceneResizeEvent* event) override
	{
		if(!inited) return;

		Q_UNUSED(event)
		//widget->setGeometry(0, 0, size().width(), size().height());
		StelApp::getInstance().getGui()->forceRefreshGui();
	}
private:
	//QGraphicsWidget *widget;
	// void onSizeChanged();
	bool inited = false; // guards resize during construction
};

StelMainView::StelMainView(QSettings* settings)
	: QGraphicsView(),
	  configuration(settings),
	  guiItem(Q_NULLPTR),
	  gui(Q_NULLPTR),
	  stelApp(Q_NULLPTR),
	  updateQueued(false),
	  flagInvertScreenShotColors(false),
	  flagScreenshotDateFileName(false),
	  flagOverwriteScreenshots(false),
	  flagUseCustomScreenshotSize(false),
	  customScreenshotWidth(1024),
	  customScreenshotHeight(768),
	  screenshotDpi(72),
	  screenShotPrefix("stellarium-"),
	  screenShotFormat("png"),
	  screenShotFileMask("yyyyMMdd-hhmmssz"),
	  screenShotDir(""),
#ifdef HAVE_EXIV2
	  flagScreenShotWriteExif(true),
	  flagScreenShotWriteHostID(false),
#endif
	  flagCursorTimeout(false),
	  lastEventTimeSec(0.0),
	  minfps(1.f),
	  maxfps(10000.f),
	  minTimeBetweenFrames(5),
	  fpsTimer(nullptr),
	  screensaverInhibitorTimer(nullptr)
{
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_AcceptTouchEvents);
	setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents);
	// Register on the top-level view so Qt's pinch recognizer sees touch events before they are
	// dispatched to child widgets and scene items. Those may leave TouchBegin unhandled to retain
	// mouse synthesis for taps and drags, and consequently may not receive subsequent touch updates.
	// Exclude child delivery from recognition to avoid processing events twice.
	grabGesture(Qt::PinchGesture, Qt::DontStartGestureOnChildren);
	setAutoFillBackground(false);
	setMouseTracking(true);

	StelApp::initStatic();

	fpsTimer = new QTimer(this);
	fpsTimer->setTimerType(Qt::PreciseTimer);
	fpsTimer->setInterval(qRound(1000.f/minfps));
	connect(fpsTimer, &QTimer::timeout, this, &StelMainView::fpsTimerUpdate);

	cursorTimeoutTimer = new QTimer(this);
	cursorTimeoutTimer->setSingleShot(true);
	connect(cursorTimeoutTimer, &QTimer::timeout, this, &StelMainView::hideCursor);

	// Can't create 2 StelMainView instances
	Q_ASSERT(!singleton);
	singleton = this;

	qApp->installEventFilter(this);

	setWindowIcon(QIcon(":/mainWindow/icon.bmp"));
	initTitleI18n();
	setObjectName("MainView");
#ifdef HAVE_EXIV2
	setAcceptDrops(true); // screenshots with embedded settings. Must be set before setViewport().
#endif

	setViewportUpdateMode(QGraphicsView::NoViewportUpdate);
	setFrameShape(QFrame::NoFrame);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	//because we only want child elements to have focus, we turn it off here
	setFocusPolicy(Qt::NoFocus);
	connect(this, &StelMainView::screenshotRequested, this, &StelMainView::doScreenshot);

#ifdef OPENGL_DEBUG_LOGGING
	if (QApplication::testAttribute(Qt::AA_UseOpenGLES))
	{
		// QOpenGLDebugLogger doesn't work with OpenGLES's GL_KHR_debug.
		// See Qt Bug 62070: https://bugreports.qt.io/browse/QTBUG-62070

		glLogger = Q_NULLPTR;
	}
	else
	{
		glLogger = new QOpenGLDebugLogger(this);
		connect(glLogger, &QOpenGLDebugLogger::messageLogged, this, &StelMainView::logGLMessage);
	}
#endif

	QSurfaceFormat glFormat = getDesiredGLFormat(configuration);
	glWidget = new StelGLWidget(glFormat, this);
	setViewport(glWidget);

	stelScene = new StelGraphicsScene(this);
	setScene(stelScene);
	scene()->setItemIndexMethod(QGraphicsScene::NoIndex);
	rootItem = new StelRootItem(this);

#ifdef Q_OS_ANDROID
	auto* back = new QShortcut(QKeySequence(Qt::Key_Back), this);
	back->setAutoRepeat(false);
	connect(back, &QShortcut::activated, this, &StelMainView::handleAndroidBack);
#endif

	// Workaround (see Bug #940638) Although we have already explicitly set
	// LC_NUMERIC to "C" in main.cpp there seems to be a bug in OpenGL where
	// it will silently reset LC_NUMERIC to the value of LC_ALL during OpenGL
	// initialization. This has been observed on Ubuntu 11.10 under certain
	// circumstances, so here we set it again just to be on the safe side.
	setlocale(LC_NUMERIC, "C");
	// End workaround

	// We cannot use global mousetracking. Only if mouse is hidden!
	//setMouseTracking(true);

    setRenderHint(QPainter::Antialiasing);
}

#ifdef Q_OS_ANDROID
void StelMainView::handleAndroidBack()
{
	QGraphicsWidget* window = scene()->activeWindow();
	if (!window)
	{
		// Without an active window, try to deselect the currently selected object, if any exists
		if (StelApp::isInitialized() && StelApp::getInstance().getStelObjectMgr().getWasSelected())
		{
			StelApp::getInstance().getCore()->getMovementMgr()->deselection();
			thereWasAnEvent();
			return;
		}

		// So there's no selected object, let's go through inactive but visible windows and close the topmost one.
		// The rectangular query respects stacking order even with NoIndex; the all-items overload ignores its sort order in that mode.
		for (auto* item : scene()->items(scene()->itemsBoundingRect(), Qt::IntersectsItemBoundingRect, Qt::DescendingOrder))
		{
			if (item->isWindow() && item->isVisible())
			{
				window = static_cast<QGraphicsWidget*>(item);
				break;
			}
		}
	}
	if (window)
	{
		// Close the embedded dialog so its rejected/visibleChanged signals are emitted.
		const auto proxy = qobject_cast<QGraphicsProxyWidget*>(window);
		if (proxy && proxy->widget())
			proxy->widget()->close();
		else
			window->close();
		thereWasAnEvent();
		return;
	}

	using Android = QNativeInterface::QAndroidApplication;
	Android::runOnAndroidMainThread([]
	{
		if (Android::isActivityContext())
		{
			QJniObject activity = Android::context();
			activity.callMethod<jboolean>("moveTaskToBack", "(Z)Z", jboolean(JNI_TRUE));
		}
	});
}
#endif

void StelMainView::resizeEvent(QResizeEvent* event)
{
	if(scene())
	{
		const QSize& sz = event->size();
		scene()->setSceneRect(QRect(QPoint(0, 0), sz));
		rootItem->setSize(sz);
		if(guiItem)
			guiItem->setGeometry(QRectF(0.0,0.0,sz.width(),sz.height()));
		if (StelApp::isInitialized()  && !isFullScreen())
		{
			StelApp::immediateSave("video/screen_w", int(std::lround(sz.width() *devicePixelRatio())));
			StelApp::immediateSave("video/screen_h", int(std::lround(sz.height()*devicePixelRatio())));
		}
		emit sizeChanged(sz);
	}
	QGraphicsView::resizeEvent(event);
}

bool StelMainView::event(QEvent* event)
{
	if (!StelApp::isInitialized())
		return QGraphicsView::event(event);

	if (event->type() == QEvent::Gesture)
	{
		const auto gestureEvent = static_cast<QGestureEvent*>(event);
		if (const auto pinch = static_cast<QPinchGesture*>(gestureEvent->gesture(Qt::PinchGesture)))
		{
			const bool startedOrUpdated = pinch->state() == Qt::GestureStarted ||
			                              pinch->state() == Qt::GestureUpdated;
			if (startedOrUpdated && (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged))
			{
				const qreal zoom = pinch->scaleFactor();
				if (0.5 < zoom && zoom < 2)
				{
					StelApp::getInstance().handlePinch(zoom, true);
					thereWasAnEvent();
				}
			}
			gestureEvent->accept(pinch);
			return true;
		}
	}
	return QGraphicsView::event(event);
}

bool StelMainView::eventFilter(QObject *obj, QEvent *event)
{
	if(event->type() == QEvent::FileOpen)
	{
		QFileOpenEvent *openEvent = static_cast<QFileOpenEvent *>(event);
		//qDebug() << "load script:" << openEvent->file();
		qApp->setProperty("onetime_startup_script", openEvent->file());
	}
	return QGraphicsView::eventFilter(obj, event);
}

void StelMainView::mouseMoveEvent(QMouseEvent *event)
{
	if (flagCursorTimeout) 
	{
		// Show the previous cursor and reset the timeout if the current is "hidden"
		if (QGuiApplication::overrideCursor() && (QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor) )
		{
			QGuiApplication::restoreOverrideCursor();
		}

		cursorTimeoutTimer->start();
	}
	
#ifdef MOUSE_TRACKING
	QPointF pos = event->pos();
	//Y needs to be inverted
	int height1 = StelApp::getInstance().mainWin->height();
	pos.setY(height1 - 1 - pos.y());
	event->setAccepted(StelApp::getInstance().handleMove(pos.x(), pos.y(), event->buttons()));
	if(event->isAccepted())
		thereWasAnEvent();
#endif

	QGraphicsView::mouseMoveEvent(event);
}


void StelMainView::focusSky() {
	//scene()->setActiveWindow(0);
	rootItem->setFocus();
}

StelMainView::~StelMainView()
{
	//delete the night view graphic effect here while GL context is still valid
	rootItem->setGraphicsEffect(Q_NULLPTR);
	StelApp::deinitStatic();
	delete guiItem;
	guiItem=Q_NULLPTR;
}

QSurfaceFormat StelMainView::getDesiredGLFormat(QSettings* configuration)
{
	//use the default format as basis
	QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
	qDebug() << "Default surface format: " << fmt;

	//if on an GLES build, do not set the format
	const auto openGLModuleType = QOpenGLContext::openGLModuleType();
	qInfo() << "OpenGL module type:" << (openGLModuleType==QOpenGLContext::LibGL
	                                      ? "desktop OpenGL"
	                                      : openGLModuleType==QOpenGLContext::LibGLES
	                                        ? "OpenGL ES 2 or higher"
	                                        : std::to_string(openGLModuleType).c_str());
	if (openGLModuleType==QOpenGLContext::LibGL)
	{
		fmt.setRenderableType(QSurfaceFormat::OpenGL);
		fmt.setVersion(3, 3);
		fmt.setProfile(QSurfaceFormat::CoreProfile);

		if (qApp && qApp->property("onetime_opengl_compat").toBool())
		{
			qInfo() << "Setting OpenGL Compatibility profile from command line...";
			fmt.setProfile(QSurfaceFormat::CompatibilityProfile);
			fmt.setOption(QSurfaceFormat::DeprecatedFunctions);
		}
		// FIXME: temporary hook for Qt5-based macOS bundles
		#if defined(Q_OS_MACOS) && (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
		fmt.setProfile(QSurfaceFormat::CompatibilityProfile);
		#endif
	}

	// NOTE: multisampling is implemented via FBO now, so it's not requested here.

	//request some sane buffer formats
	fmt.setRedBufferSize(8);
	fmt.setGreenBufferSize(8);
	fmt.setBlueBufferSize(8);
	fmt.setDepthBufferSize(24);
	// Without stencil buffer the debug versions of Qt will repeatedly emit warnings like:
	// "OpenGL paint engine: attempted to use stencil test without requesting a stencil buffer."
	fmt.setStencilBufferSize(8);

	if(qApp && qApp->property("onetime_single_buffer").toBool())
		fmt.setSwapBehavior(QSurfaceFormat::SingleBuffer);

	// VSync control. NOTE: it must be applied to the default format (QSurfaceFormat::setDefaultFormat) to take effect.
#ifdef Q_OS_MACOS
	// FIXME: workaround for bug LP:#1705832 (https://bugs.launchpad.net/stellarium/+bug/1705832)
	// Qt: https://bugreports.qt.io/browse/QTBUG-53273
	const bool vsdef = false; // use vsync=false by default on macOS
#else
	const bool vsdef = true;
#endif
	if (configuration && configuration->value("video/vsync", vsdef).toBool())
		fmt.setSwapInterval(1);
	else
		fmt.setSwapInterval(0);

#ifdef OPENGL_DEBUG_LOGGING
	//try to enable GL debugging using GL_KHR_debug
	fmt.setOption(QSurfaceFormat::DebugContext);
#endif

	return fmt;
}

void StelMainView::init()
{
#ifdef OPENGL_DEBUG_LOGGING
	if (glLogger)
	{
		if(!QOpenGLContext::currentContext()->hasExtension(QByteArrayLiteral("GL_KHR_debug")))
			qWarning()<<"GL_KHR_debug extension missing, OpenGL debug logger will likely not work";
		if(glLogger->initialize())
		{
			qInfo()<<"OpenGL debug logger initialized";
			glLogger->disableMessages(QOpenGLDebugMessage::AnySource, QOpenGLDebugMessage::AnyType,
			                          QOpenGLDebugMessage::NotificationSeverity);
			glLogger->startLogging(QOpenGLDebugLogger::SynchronousLogging);
			//the internal log buffer may not be empty, so check it
			for (const auto& msg : glLogger->loggedMessages())
			{
				logGLMessage(msg);
			}
		}
		else
			qWarning()<<"Failed to initialize OpenGL debug logger";

		connect(QOpenGLContext::currentContext(), &QOpenGLContext::aboutToBeDestroyed, this, &StelMainView::contextDestroyed);
		//for easier debugging, print the address of the main GL context
		qDebug()<<"CurCtxPtr:"<<QOpenGLContext::currentContext();
	}
#endif

	qInfo() << "Initializing StelMainView";

	glInfo.mainContext = QOpenGLContext::currentContext();
	glInfo.surface = glInfo.mainContext->surface();
	glInfo.functions = glInfo.mainContext->functions();
	glInfo.vendor = QString(reinterpret_cast<const char*>(glInfo.functions->glGetString(GL_VENDOR)));
	glInfo.renderer = QString(reinterpret_cast<const char*>(glInfo.functions->glGetString(GL_RENDERER)));
	const auto format = glInfo.mainContext->format();
	glInfo.supportsLuminanceTextures = format.profile() == QSurfaceFormat::CompatibilityProfile ||
	                                   format.majorVersion() < 3;
	glInfo.isGLES = format.renderableType()==QSurfaceFormat::OpenGLES;
	glInfo.majorVersion = format.majorVersion();
	qInfo().nospace() << "Luminance textures are " << (glInfo.supportsLuminanceTextures ? "" : "not ") << "supported";
	glInfo.isCoreProfile = format.profile() == QSurfaceFormat::CoreProfile;
        #if defined Q_OS_HAIKU || defined Q_OS_SOLARIS
        // Haiku OS/Solaris hasn't hardware acceleration and we shouldn't use High Graphics Mode here
        glInfo.isHighGraphicsMode = false;
        #else
	// GLES will always provide high graphics functions due to our choice of QOpenGLExtraFunctions,
	// so we also need to check that we have at least GLES3 to enable high graphics mode.
	// For desktop OpenGL our target version is also at least 3, so it's compatible with this check.
	// And we do need to check that high-graphics functions are available, since GL3.0 is not sufficient.
	glInfo.isHighGraphicsMode = glInfo.majorVersion >= 3 && !!StelOpenGL::highGraphicsFunctions();
	if (qApp->property("onetime_force_low_graphics").toBool())
		glInfo.isHighGraphicsMode = false;
        #endif
	qInfo() << "Running in" << (glInfo.isHighGraphicsMode ? "High" : "Low") << "Graphics Mode";

	auto& gl = *QOpenGLContext::currentContext()->functions();
	if(format.majorVersion() * 1000 + format.minorVersion() >= 4006 ||
	   glInfo.mainContext->hasExtension("GL_EXT_texture_filter_anisotropic") ||
	   glInfo.mainContext->hasExtension("GL_ARB_texture_filter_anisotropic"))
	{
		StelOpenGL::clearGLErrors();
		gl.glGetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &glInfo.maxAnisotropy);
		const auto error = gl.glGetError();
		if(error != GL_NO_ERROR)
		{
			qWarning() << "Failed to get maximum texture anisotropy:" << StelOpenGL::getGLErrorText(error);
		}
		else if(glInfo.maxAnisotropy > 0)
		{
			qInfo() << "Maximum texture anisotropy:" << glInfo.maxAnisotropy;
		}
		else
		{
			qWarning() << "Maximum texture anisotropy is not positive:" << glInfo.maxAnisotropy;
			glInfo.maxAnisotropy = 0;
		}
	}
	else
	{
		qWarning() << "Anisotropic filtering is not supported!";
	}

	if(format.majorVersion() > 4 || glInfo.mainContext->hasExtension("GL_ARB_sample_shading"))
	{
		auto addr = glInfo.mainContext->getProcAddress("glMinSampleShading");
		if(!addr)
			addr = glInfo.mainContext->getProcAddress("glMinSampleShadingARB");
		glInfo.glMinSampleShading = reinterpret_cast<decltype(glInfo.glMinSampleShading)>(addr);
	}
	gl.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &glInfo.maxTextureSize);
	qInfo() << "Maximum 2D texture size:" << glInfo.maxTextureSize;

	gui = new StelGui();

	// Should be check of requirements disabled? -- NO! This is intentional here, and does no harm.
	if (configuration->value("main/check_requirements", true).toBool())
	{
		// Find out lots of debug info about supported version of OpenGL and vendor/renderer.
		processOpenGLdiagnosticsAndWarnings(configuration, glInfo.mainContext);
	}

	//setup StelOpenGLArray global state
	StelOpenGLArray::initGL();

	//create and initialize main app
	stelApp = new StelApp(this);
	stelApp->setGui(gui);
	stelApp->init(configuration);
	//this makes sure the app knows how large the window is
	connect(stelScene, &StelGraphicsScene::sceneRectChanged, stelApp, &StelApp::glWindowHasBeenResized);
#ifdef ENABLE_SPOUT
	QObject::connect(stelScene, &StelGraphicsScene::sceneRectChanged, [&](const QRectF& rect)
	{
        stelApp->glPhysicalWindowHasBeenResized(getPhysicalSize(rect));
	});
#endif

	//also immediately set the current values
	stelApp->glWindowHasBeenResized(stelScene->sceneRect());
#ifdef ENABLE_SPOUT
	stelApp->glPhysicalWindowHasBeenResized(getPhysicalSize(stelScene->sceneRect()));
#endif

	StelActionMgr *actionMgr = stelApp->getStelActionManager();
	actionMgr->addAction("actionSave_Screenshot_Global", N_("Miscellaneous"), N_("Save screenshot"), this, "saveScreenShot()", "Ctrl+S");
	actionMgr->addAction("actionReload_Shaders", N_("Miscellaneous"), N_("Reload shaders (for development)"), this, "reloadShaders()", "Ctrl+R, P");
	actionMgr->addAction("actionSet_Full_Screen_Global", N_("Display Options"), N_("Full-screen mode"), this, "fullScreen", "F11");
	
	StelPainter::initGLShaders();

	guiItem = new StelGuiItem(size(), rootItem);
	scene()->addItem(rootItem);
	//set the default focus to the sky
	focusSky();
	nightModeEffect = new NightModeGraphicsEffect(this);
	updateNightModeProperty(StelApp::getInstance().getVisionModeNight());
	//install the effect on the whole view
	rootItem->setGraphicsEffect(nightModeEffect);

	flagInvertScreenShotColors = configuration->value("main/invert_screenshots_colors", false).toBool();
	setScreenshotFormat(configuration->value("main/screenshot_format", "png").toString()); // includes check for supported formats.
	flagScreenshotDateFileName=configuration->value("main/screenshot_datetime_filename", false).toBool();
	screenShotFileMask = configuration->value("main/screenshot_datetime_filemask", "yyyyMMdd-hhmmssz").toString();
	flagUseCustomScreenshotSize=configuration->value("main/screenshot_custom_size", false).toBool();
	customScreenshotWidth=configuration->value("main/screenshot_custom_width", 1024).toInt();
	customScreenshotHeight=configuration->value("main/screenshot_custom_height", 768).toInt();
	screenshotDpi=configuration->value("main/screenshot_dpi", 72).toInt();
#ifdef HAVE_EXIV2
	try
	{
		Exiv2::XmpParser::initialize();
		Exiv2::XmpProperties::registerNs("http://www.communicatingastronomy.org/avm/1.0/", "avm");
		std::atexit(Exiv2::XmpParser::terminate);
	}
	catch (const Exiv2::Error& e)
	{
		qWarning() << "Could not initialize screenshot XMP metadata:" << e.what();
	}
	setFlagScreenshotWriteExif(configuration->value("main/screenshot_exif", true).toBool());
	setFlagScreenshotWriteHostID(configuration->value("main/screenshot_exif_hostID", false).toBool());
	// Comma-separated list of properties (with wildcard *) which are neither written into nor restored from screenshots, e.g. "*color, Oculars.*"
	StelApp::getInstance().getStelPropertyManager()->setJsonExcludePatterns(configuration->value("main/screenshot_exif_exclude_properties").toStringList());
	setScreenshotArtist(configuration->value("main/screenshot_artist", "").toString());
	setScreenshotCopyright(configuration->value("main/screenshot_copyright", "").toString());
	setScreenshotTerms(configuration->value("main/screenshot_terms", "").toString());
#endif
	setFlagCursorTimeout(configuration->value("gui/flag_mouse_cursor_timeout", false).toBool());
	setCursorTimeout(configuration->value("gui/mouse_cursor_timeout", 10.f).toDouble());
	setMaxFps(configuration->value("video/maximum_fps",10000.f).toFloat());
	setMinFps(configuration->value("video/minimum_fps",10000.f).toFloat());
        setMinTimeBetweenFrames(qMax(0, configuration->value("video/min_time_between_frames",5).toInt()));
	setSkyBackgroundColor(Vec3f(configuration->value("color/sky_background_color", "0,0,0").toString()));

	// XXX: This should be done in StelApp::init(), unfortunately for the moment we need to init the gui before the
	// plugins, because the gui creates the QActions needed by some plugins.
	stelApp->initPlugIns();

	// The script manager can only be fully initialized after the plugins have loaded.
	stelApp->initScriptMgr();

#ifndef NO_GUI
	// Set the global stylesheet, this is only useful for the tooltips.
	StelGui* sgui = dynamic_cast<StelGui*>(stelApp->getGui());
	if (sgui!=Q_NULLPTR)
		setStyleSheet(sgui->getStelStyle().qtStyleSheet);
	connect(stelApp, &StelApp::visionNightModeChanged, this, &StelMainView::updateNightModeProperty);
#endif

	// I doubt this will have any effect on framerate, but may cause problems elsewhere?
	QThread::currentThread()->setPriority(QThread::HighestPriority);

#ifndef NDEBUG
	// Get an overview of module callOrders
	if (mainview().isDebugEnabled())
	{
		StelApp::getInstance().dumpModuleActionPriorities(StelModule::ActionDraw);
		StelApp::getInstance().dumpModuleActionPriorities(StelModule::ActionUpdate);
		StelApp::getInstance().dumpModuleActionPriorities(StelModule::ActionHandleMouseClicks);
		StelApp::getInstance().dumpModuleActionPriorities(StelModule::ActionHandleMouseMoves);
		StelApp::getInstance().dumpModuleActionPriorities(StelModule::ActionHandleKeys);
	}
#endif

	// check conflicts for keyboard shortcuts...
	if (configuration->childGroups().contains("shortcuts"))
	{
		QStringList defaultShortcuts =  actionMgr->getShortcutsList();
		QStringList conflicts;
		configuration->beginGroup("shortcuts");
		QStringList cstActionNames = configuration->allKeys();
		QMultiMap<QString, QString> cstActionsMap; // It is possible we have a very messed-up setup with duplicates
		for (QStringList::const_iterator cstActionName = cstActionNames.constBegin(); cstActionName != cstActionNames.constEnd(); ++cstActionName)
		{
			#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
			QStringList singleCustomActionShortcuts = configuration->value((*cstActionName).toLocal8Bit().constData()).toString().split(" ", Qt::SkipEmptyParts);
			#else
			QStringList singleCustomActionShortcuts = configuration->value((*cstActionName).toLocal8Bit().constData()).toString().split(" ", QString::SkipEmptyParts);
			#endif
			singleCustomActionShortcuts.removeAll("\"\"");

			// Add 1-2 entries per action
			for (QStringList::const_iterator cstActionShortcut = singleCustomActionShortcuts.constBegin(); cstActionShortcut != singleCustomActionShortcuts.constEnd(); ++cstActionShortcut)
				if (strcmp( (*cstActionShortcut).toLocal8Bit().constData(), "") )
					cstActionsMap.insert((*cstActionShortcut), (*cstActionName));
		}
		// Now we have a QMultiMap with (customShortcut, actionName). It may contain multiple keys!
		QStringList allMapKeys=cstActionsMap.keys();
		QStringList uniqueMapKeys=cstActionsMap.uniqueKeys();
		for (auto &key : uniqueMapKeys)
			allMapKeys.removeOne(key);
		conflicts << allMapKeys; // Add the remaining (duplicate) keys

		// Check every shortcut from the Map that it is not assigned to its own correct action
		for (QMultiMap<QString, QString>::const_iterator it=cstActionsMap.constBegin(); it != cstActionsMap.constEnd(); ++it)
		{
			QString customKey(it.key());
			QString actionName=cstActionsMap.value(it.key());
			StelAction *action = actionMgr->findAction(actionName);
			if (action && defaultShortcuts.contains(customKey) && actionMgr->findActionFromShortcut(customKey)->getId()!=action->getId())
				conflicts << customKey;
		}
		configuration->endGroup();

		if (!conflicts.isEmpty())
		{
			QMessageBox::warning(&getInstance(), q_("Attention!"), QString("%1: %2").arg(q_("Shortcuts have conflicts! Please press F7 after program startup and check following multiple assignments"), conflicts.join("; ")), QMessageBox::Ok);
			qCritical() << "Conflicting keyboard shortcut assignments found. Please resolve:" << conflicts.join("; "); // Repeat in logfile for later retrieval.
		}
	}
	if (qApp->property("onetime_inhibit_screensaver").toBool())
		connect (this, &StelMainView::fullScreenChanged, this, &StelMainView::disableScreensaver);
}

void StelMainView::updateNightModeProperty(bool b)
{
	// So that the bottom bar tooltips get properly rendered in night mode.
	setProperty("nightMode", b);
	nightModeEffect->setEnabled(b);
}

void StelMainView::reloadShaders()
{
	//make sure GL context is bound
	glContextMakeCurrent();
	emit reloadShadersRequested();
}

// This is a series of various diagnostics based on "bugs" reported for 0.13.0 and 0.13.1.
// Almost all can be traced to insufficient driver level.
// No changes of OpenGL state is done here.
// If problems are detected, warn the user one time, but continue. Warning panel will be suppressed on next start.
// Work in progress, as long as we get reports about bad systems or until OpenGL startup is finalized and safe.
// Several tests do not apply to MacOS X.
void StelMainView::processOpenGLdiagnosticsAndWarnings(QSettings *conf, QOpenGLContext *context) const
{
#ifdef Q_OS_MACOS
	Q_UNUSED(conf);
#endif
	QSurfaceFormat format=context->format();

	// These tests are not required on MacOS X
#ifndef Q_OS_MACOS
	bool openGLerror=false;
	if (format.renderableType()==QSurfaceFormat::OpenGL || format.renderableType()==QSurfaceFormat::OpenGLES)
	{
		qInfo().noquote() << "Detected:" << (format.renderableType()==QSurfaceFormat::OpenGL  ? "OpenGL" : "OpenGL ES" ) << QString("%1.%2").arg(format.majorVersion()).arg(format.minorVersion());
	}
	else
	{
		openGLerror=true;
		qCritical() << "Neither OpenGL nor OpenGL ES detected: Unsupported Format!";
	}
#endif
	QOpenGLFunctions* gl = context->functions();

	QString glDriver(reinterpret_cast<const char*>(gl->glGetString(GL_VERSION)));
	qInfo().noquote() << "Driver version string:" << glDriver;
	qInfo().noquote() << "GL vendor:" << QString(reinterpret_cast<const char*>(gl->glGetString(GL_VENDOR)));
	QString glRenderer(reinterpret_cast<const char*>(gl->glGetString(GL_RENDERER)));
	qInfo().noquote() << "GL renderer:" << glRenderer;

	// Minimal required version of OpenGL for Qt5 is 2.1 and OpenGL Shading Language may be 1.20 (or OpenGL ES is 2.0 and GLSL ES is 1.0).
	// As of V0.13.0..1, we use GLSL 1.10/GLSL ES 1.00 (implicitly, by omitting a #version line), but in case of using ANGLE we need hardware
	// detected as providing ps_3_0.
	// This means, usually systems with OpenGL3 support reported in the driver will work, those with reported 2.1 only will almost certainly fail.
	// If platform does not even support minimal OpenGL version for Qt5, then tell the user about troubles and quit from application.
	// This test is apparently not applicable on MacOS X due to its behaving differently from all other known OSes.
	// The correct way to handle driver issues on MacOS X remains however unclear for now.
#ifndef Q_OS_MACOS
	bool isMesa=glDriver.contains("Mesa", Qt::CaseInsensitive);
	#if (defined Q_OS_WIN) && (QT_VERSION<QT_VERSION_CHECK(6,0,0))
	bool isANGLE=glRenderer.startsWith("ANGLE", Qt::CaseSensitive);
	#endif
	if ( openGLerror ||
	     ((format.renderableType()==QSurfaceFormat::OpenGL  ) && (format.version() < QPair<int, int>(2, 1)) && !isMesa) ||
	     ((format.renderableType()==QSurfaceFormat::OpenGL  ) && (format.version() < QPair<int, int>(2, 0)) &&  isMesa) || // Mesa defaults to 2.0 but works!
	     ((format.renderableType()==QSurfaceFormat::OpenGLES) && (format.version() < QPair<int, int>(2, 0)))  )
	{
	#if (defined Q_OS_WIN) && (QT_VERSION<QT_VERSION_CHECK(6,0,0))
		if ((!isANGLE) && (!isMesa))
			qCritical() << "Oops... Insufficient OpenGL version. Please update drivers, graphics hardware, or use --angle-mode (or even --mesa-mode) option.";
		else if (isANGLE)
			qCritical() << "Oops... Insufficient OpenGLES version in ANGLE. Please update drivers, graphics hardware, or use --mesa-mode option.";
	#elif (defined Q_OS_WIN)
		if (!isMesa)
			qCritical() << "Oops... Insufficient OpenGL version. Please update drivers, graphics hardware, or use --mesa-mode option.";
		else
                        qCritical() << "Oops... Insufficient OpenGL version. Mesa failed! Please send a bug report.";

		#if (QT_VERSION<QT_VERSION_CHECK(6,0,0))
		QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Insufficient OpenGL version. Please update drivers, graphics hardware, or use --angle-mode (or --mesa-mode) option."), QMessageBox::Abort, QMessageBox::Abort);
		#else
		QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Insufficient OpenGL version. Please update drivers, graphics hardware, or use --mesa-mode option."), QMessageBox::Abort, QMessageBox::Abort);
		#endif
	#else
		qCritical() << "Oops... Insufficient OpenGL version. Please update drivers, or graphics hardware.";
		QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Insufficient OpenGL version. Please update drivers, or graphics hardware."), QMessageBox::Abort, QMessageBox::Abort);
	#endif
		exit(1);
	}
#endif
	// This call requires OpenGL2+.
	QString glslString(reinterpret_cast<const char*>(gl->glGetString(GL_SHADING_LANGUAGE_VERSION)));
	qInfo().noquote() << "GL Shading Language version:" << glslString;

	// Only give extended info if called on command line, for diagnostic.
	if (qApp->property("dump_OpenGL_details").toBool())
		dumpOpenGLdiagnostics();

#if (defined Q_OS_WIN) && (QT_VERSION<QT_VERSION_CHECK(6,0,0))
	// If we have ANGLE, check esp. for insufficient ps_2 level.
	if (isANGLE)
	{
		static const QRegularExpression angleVsPsRegExp(" vs_(\\d)_(\\d) ps_(\\d)_(\\d)");
		int angleVSPSpos=glRenderer.indexOf(angleVsPsRegExp);

		if (angleVSPSpos >-1)
		{
			QRegularExpressionMatch match=angleVsPsRegExp.match(glRenderer);
			float vsVersion=match.captured(1).toFloat() + 0.1f*match.captured(2).toFloat();
			float psVersion=match.captured(3).toFloat() + 0.1f*match.captured(4).toFloat();
			qInfo() << "VS Version Number detected:" << vsVersion;
			qInfo() << "PS Version Number detected:" << psVersion;
			if ((vsVersion<2.0f) || (psVersion<3.0f))
			{
				openGLerror=true;
				qCritical() << "This is not enough: we need DirectX9 with vs_2_0 and ps_3_0 or later.";
				qCritical() << "You should update graphics drivers, graphics hardware, or use the --mesa-mode option.";
				qCritical() << "Else, please try to use an older version like 0.12.9, and try with --safe-mode";

				if (conf->value("main/ignore_opengl_warning", false).toBool())
				{
					qWarning() << "Config option main/ignore_opengl_warning found, continuing. Expect problems.";
				}
				else
				{
					qInfo() << "You can try to run in an unsupported degraded mode by ignoring the warning and continuing.";
					qInfo() << "But more than likely problems will persist.";
					QMessageBox::StandardButton answerButton=
					QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Your DirectX/OpenGL ES subsystem has problems. See log for details.\nIgnore and suppress this notice in the future and try to continue in degraded mode anyway?"),
					                      QMessageBox::Ignore|QMessageBox::Abort, QMessageBox::Abort);
					if (answerButton == QMessageBox::Abort)
					{
						qCritical() << "Aborting due to ANGLE OpenGL ES / DirectX vs or ps version problems.";
						exit(1);
					}
					else
					{
						qWarning() << "Ignoring all warnings, continuing without further question.";
						conf->setValue("main/ignore_opengl_warning", true);
					}
				}
			}
			else
				qInfo() << "vs/ps version is fine, we should not see a graphics problem.";
		}
		else
		{
			qCritical() << "Cannot parse ANGLE shader version string. This may indicate future problems.";
			qCritical() << "Please send a bug report that includes this log file and states if Stellarium runs or has problems.";
		}
	}
#endif
#ifndef Q_OS_MACOS
        // Do a similar test for Mesa: Ensure we have at least Mesa 10, Mesa 9 on FreeBSD (used for hardware-acceleration of AMD IGP) was reported to lose the stars.
	if (isMesa)
	{
                static const QRegularExpression mesaRegExp("Mesa (\\d+\\.\\d+)"); // we need only major version. Minor should always be here. Test?
		int mesaPos=glDriver.indexOf(mesaRegExp);

		if (mesaPos >-1)
		{
			float mesaVersion=mesaRegExp.match(glDriver).captured(1).toFloat();
                        qInfo() << "Mesa version number detected:" << mesaVersion;
			if ((mesaVersion<10.0f))
			{
				openGLerror=true;
                                qCritical() << "This is not enough: we need Mesa 10.0 or later.";
				qCritical() << "You should update graphics drivers or graphics hardware.";
				qCritical() << "Else, please try to use an older version like 0.12.9, and try there with --safe-mode";

				if (conf->value("main/ignore_opengl_warning", false).toBool())
				{
					qWarning() << "Config option main/ignore_opengl_warning found, continuing. Expect problems.";
				}
				else
				{
					qInfo() << "You can try to run in an unsupported degraded mode by ignoring the warning and continuing.";
					qInfo() << "But more than likely problems will persist.";
					QMessageBox::StandardButton answerButton=
                                        QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Your OpenGL/Mesa subsystem has problems. See log for details.\nIgnore and suppress this notice in the future and try to continue in degraded mode anyway?"),
					                      QMessageBox::Ignore|QMessageBox::Abort, QMessageBox::Abort);
					if (answerButton == QMessageBox::Abort)
					{
                                                qCritical() << "Aborting due to OpenGL/Mesa insufficient version problems.";
						exit(1);
					}
					else
					{
						qWarning() << "Ignoring all warnings, continuing without further question.";
						conf->setValue("main/ignore_opengl_warning", true);
					}
				}
			}
			else
                                qInfo() << "Mesa version is fine, we should not see a graphics problem.";
		}
		else
		{
                        qCritical() << "Cannot parse Mesa Driver version string. This may indicate future problems.";
			qCritical() << "Please send a bug report that includes this log file and states if Stellarium runs or has problems.";
		}
	}
#endif

	// Although our shaders are only GLSL1.10, there are frequent problems with systems just at this level of programmable shaders.
	// If GLSL version is less than 1.30 or GLSL ES 1.00, Stellarium usually does run properly on Windows or various Linux flavours.
	// Depending on whatever driver/implementation details, Stellarium may crash or show only minor graphical errors.
	// On these systems, we show a warning panel that can be suppressed by a config option which is automatically added on first run.
	// Again, based on a sample size of one, Macs have been reported already to always work in this case.
#ifndef Q_OS_MACOS
	static const QRegularExpression glslRegExp("^(\\d\\.\\d\\d)");
	int pos=glslString.indexOf(glslRegExp);
	// VC4 drivers on Raspberry Pi reports ES 1.0.16 or so, we must step down to one cipher after decimal.
	static const QRegularExpression glslesRegExp("ES (\\d\\.\\d)");
	int posES=glslString.indexOf(glslesRegExp);
	if (pos >-1)
	{
		float glslVersion=glslRegExp.match(glslString).captured(1).toFloat();
		qInfo() << "GLSL Version Number detected:" << glslVersion;
		if (glslVersion<1.3f)
		{
			openGLerror=true;
			qCritical() << "This is not enough: we need GLSL1.30 or later.";
			#ifdef Q_OS_WIN
			qCritical() << "You should update graphics drivers, graphics hardware, or use the --mesa-mode option.";
			#else
			qCritical() << "You should update graphics drivers or graphics hardware.";
			#endif
			qCritical() << "Else, please try to use an older version like 0.12.9, and try there with --safe-mode";

			if (conf->value("main/ignore_opengl_warning", false).toBool())
			{
				qWarning() << "Config option main/ignore_opengl_warning found, continuing. Expect problems.";
			}
			else
			{
				qInfo() << "You can try to run in an unsupported degraded mode by ignoring the warning and continuing.";
				qInfo() << "But more than likely problems will persist.";
				QMessageBox::StandardButton answerButton=
				QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Your OpenGL subsystem has problems. See log for details.\nIgnore and suppress this notice in the future and try to continue in degraded mode anyway?"),
				                      QMessageBox::Ignore|QMessageBox::Abort, QMessageBox::Abort);
				if (answerButton == QMessageBox::Abort)
				{
					qCritical() << "Aborting due to OpenGL/GLSL version problems.";
					exit(1);
				}
				else
				{
					qWarning() << "Ignoring all warnings, continuing without further question.";
					conf->setValue("main/ignore_opengl_warning", true);
				}
			}
		}
		else
			qInfo() << "GLSL version is fine, we should not see a graphics problem.";
	}
	else if (posES >-1)
	{
		float glslesVersion=glslesRegExp.match(glslString).captured(1).toFloat();
		qInfo() << "GLSL ES Version Number detected:" << glslesVersion;
		if (glslesVersion<1.0f) // TBD: is this possible at all?
		{
			openGLerror=true;
			qCritical() << "This is not enough: we need GLSL ES 1.00 or later.";
#ifdef Q_OS_WIN
			qCritical() << "You should update graphics drivers, graphics hardware, or use the --mesa-mode option.";
#else
			qCritical() << "You should update graphics drivers or graphics hardware.";
#endif
			qCritical() << "Else, please try to use an older version like 0.12.9, and try there with --safe-mode";

			if (conf->value("main/ignore_opengl_warning", false).toBool())
			{
				qWarning() << "Config option main/ignore_opengl_warning found, continuing. Expect problems.";
			}
			else
			{
				qInfo() << "You can try to run in an unsupported degraded mode by ignoring the warning and continuing.";
				qInfo() << "But more than likely problems will persist.";
				QMessageBox::StandardButton answerButton=
				QMessageBox::critical(Q_NULLPTR, "Stellarium", q_("Your OpenGL ES subsystem has problems. See log for details.\nIgnore and suppress this notice in the future and try to continue in degraded mode anyway?"),
				                      QMessageBox::Ignore|QMessageBox::Abort, QMessageBox::Abort);
				if (answerButton == QMessageBox::Abort)
				{
					qCritical() << "Aborting due to OpenGL ES/GLSL ES version problems.";
					exit(1);
				}
				else
				{
					qWarning() << "Ignoring all warnings, continuing without further question.";
					conf->setValue("main/ignore_opengl_warning", true);
				}
			}
		}
		else
		{
			if (openGLerror)
				qWarning() << "GLSL ES version is OK, but there were previous errors, expect problems.";
			else
				qInfo() << "GLSL ES version is fine, we should not see a graphics problem.";
		}
	}
	else
	{
		qCritical() << "Cannot parse GLSL (ES) version string. This may indicate future problems.";
		qCritical() << "Please send a bug report that includes this log file and states if Stellarium works or has problems.";
	}
#endif
}

// Get physical dimensions given the virtual dimensions for the screen where this window is located.
QRectF StelMainView::getPhysicalSize(const QRectF& virtualRect) const
{
	auto window = this->window();
	if(window)
	{
		auto pixelRatio = window->devicePixelRatio();
		QRectF newRect(virtualRect.x(), virtualRect.y(), virtualRect.width() * pixelRatio, virtualRect.height() * pixelRatio);
		return newRect;
	}

	// If the platform does not support getting the QWindow backing instance of this QWidget
	return virtualRect;
}

// Debug info about OpenGL capabilities.
void StelMainView::dumpOpenGLdiagnostics() const
{
	QOpenGLContext *context = QOpenGLContext::currentContext();
	if (context)
	{
		context->functions()->initializeOpenGLFunctions();
		qDebug() << "initializeOpenGLFunctions()...";
		QOpenGLFunctions::OpenGLFeatures oglFeatures=context->functions()->openGLFeatures();
		qInfo() << "OpenGL Features:";
		qInfo() << " - glActiveTexture() function" << ((oglFeatures&QOpenGLFunctions::Multitexture) ? "is" : "is NOT") << "available.";
		qInfo() << " - Shader functions" << ((oglFeatures&QOpenGLFunctions::Shaders) ? "are" : "are NOT ") << "available.";
		qInfo() << " - Vertex and index buffer functions" << ((oglFeatures&QOpenGLFunctions::Buffers) ? "are" : "are NOT") << "available.";
		qInfo() << " - Framebuffer object functions" << ((oglFeatures&QOpenGLFunctions::Framebuffers) ? "are" : "are NOT") << "available.";
		qInfo() << " - glBlendColor()" << ((oglFeatures&QOpenGLFunctions::BlendColor) ? "is" : "is NOT") << "available.";
		qInfo() << " - glBlendEquation()" << ((oglFeatures&QOpenGLFunctions::BlendEquation) ? "is" : "is NOT") << "available.";
		qInfo() << " - glBlendEquationSeparate()" << ((oglFeatures&QOpenGLFunctions::BlendEquationSeparate) ? "is" : "is NOT") << "available.";
		qInfo() << " - glBlendFuncSeparate()" << ((oglFeatures&QOpenGLFunctions::BlendFuncSeparate) ? "is" : "is NOT") << "available.";
		qInfo() << " - Blend subtract mode" << ((oglFeatures&QOpenGLFunctions::BlendSubtract) ? "is" : "is NOT") << "available.";
		qInfo() << " - Compressed texture functions" << ((oglFeatures&QOpenGLFunctions::CompressedTextures) ? "are" : "are NOT") << "available.";
		qInfo() << " - glSampleCoverage() function" << ((oglFeatures&QOpenGLFunctions::Multisample) ? "is" : "is NOT") << "available.";
		qInfo() << " - Separate stencil functions" << ((oglFeatures&QOpenGLFunctions::StencilSeparate) ? "are" : "are NOT") << "available.";
		qInfo() << " - Non power of two textures" << ((oglFeatures&QOpenGLFunctions::NPOTTextures) ? "are" : "are NOT") << "available.";
		qInfo() << " - Non power of two textures" << ((oglFeatures&QOpenGLFunctions::NPOTTextureRepeat) ? "can" : "CANNOT") << "use GL_REPEAT as wrap parameter.";
		qInfo() << " - The fixed function pipeline" << ((oglFeatures&QOpenGLFunctions::FixedFunctionPipeline) ? "is" : "is NOT") << "available.";
		GLfloat lineWidthRange[2];
		context->functions()->glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, lineWidthRange);
		qInfo() << "Line widths available from" << lineWidthRange[0] << "to" << lineWidthRange[1];

		qInfo() << "OpenGL shader capabilities and details:";
		qInfo() << " - Vertex Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Vertex, context) ? "YES" : "NO");
		qInfo() << " - Fragment Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Fragment, context) ? "YES" : "NO");
		qInfo() << " - Geometry Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Geometry, context) ? "YES" : "NO");
		qInfo() << " - TessellationControl Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::TessellationControl, context) ? "YES" : "NO");
		qInfo() << " - TessellationEvaluation Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::TessellationEvaluation, context) ? "YES" : "NO");
		qInfo() << " - Compute Shader:" << (QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Compute, context) ? "YES" : "NO");
		
		// List available extensions. Not sure if this is in any way useful?
		QSet<QByteArray> extensionSet=context->extensions();
		qInfo() << "We have" << extensionSet.count() << "OpenGL extensions:";
		QMap<QString, QString> extensionMap;
		QSetIterator<QByteArray> iter(extensionSet);
		while (iter.hasNext())
		{
			if (!iter.peekNext().isEmpty()) {// Don't insert empty lines
				extensionMap.insert(QString(iter.peekNext()), QString(iter.peekNext()));
			}
			iter.next();
		}
		QMapIterator<QString, QString> iter2(extensionMap);
		while (iter2.hasNext()) {
			qInfo().noquote() << " -" << iter2.next().key();
		}

		QFunctionPointer programParameterPtr =context->getProcAddress("glProgramParameteri");
		if (programParameterPtr == Q_NULLPTR) {
			qWarning() << "glProgramParameteri cannot be resolved here. BAD!";
		}
		programParameterPtr =context->getProcAddress("glProgramParameteriEXT");
		if (programParameterPtr == Q_NULLPTR) {
			qWarning() << "glProgramParameteriEXT cannot be resolved here. BAD!";
		}
	}
	else
	{
		qCritical() << "dumpOpenGLdiagnostics(): No OpenGL context";
	}
}

void StelMainView::deinit()
{
	glContextMakeCurrent();
	deinitGL();
	delete stelApp;
	stelApp = Q_NULLPTR;
}

// Update the translated title
void StelMainView::initTitleI18n()
{
	setWindowTitle(StelUtils::getApplicationName());
}

void StelMainView::setFullScreen(bool b)
{
	if (b)
		showFullScreen();
	else
	{
		showNormal();

		// Not enough. If we had started in fullscreen, the inner part of the window is at 0/0, with the frame extending to top/left off screen.
		// Therefore moving is not possible. We must move to the stored position or at least defaults.
		if ( (x()<0)  && (y()<0))
		{
			QSettings *conf = stelApp->getSettings();
			int screen = conf->value("video/screen_number", 0).toInt();
			if (screen < 0 || screen >= qApp->screens().count())
			{
				qWarning() << "Screen" << screen << "not found";
				screen = 0;
			}
			QRect screenGeom = qApp->screens().at(screen)->geometry();
			int x = conf->value("video/screen_x", 0).toInt();
			int y = conf->value("video/screen_y", 0).toInt();
			move(x + screenGeom.x(), y + screenGeom.y());
		}
	}
	StelApp::immediateSave("video/fullscreen", b);
	emit fullScreenChanged(b);
}

void StelMainView::drawEnded()
{
	updateQueued = false;

	const int requiredFpsInterval = qRound(1000.f / getDesiredFps());
#ifndef Q_OS_MACOS
	if(fpsTimer->interval() != requiredFpsInterval)
		fpsTimer->setInterval(requiredFpsInterval);
#else
	// FIXME: workaround for https://github.com/Stellarium/stellarium/issues/2778, in which touchpad-based
	// view manipulation can be very laggy on Macs in circumstances where frame rendering more time than
	// the trackpad move update rate from the OS. This is perhaps a bug in Qt; see the discussion around
	// https://github.com/Stellarium/stellarium/issues/2778#issuecomment-1722766935 and below for details.
	fpsTimer->setInterval(qMax(minTimeBetweenFrames, requiredFpsInterval));
#endif

	if(!fpsTimer->isActive())
		fpsTimer->start();

	emit frameFinished();
}

void StelMainView::setFlagCursorTimeout(bool b)
{
	if (b == flagCursorTimeout) return;

	flagCursorTimeout = b;
	if (b) 	// enable timer
	{
		cursorTimeoutTimer->start();
	}
	else	// disable timer
	{
		// Show the previous cursor if the current is "hidden" 
		if (QGuiApplication::overrideCursor() && (QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor) )
		{
			// pop the blank cursor
			QGuiApplication::restoreOverrideCursor();
		}
		// and stop the timer 
		cursorTimeoutTimer->stop();
	}
	
	StelApp::immediateSave("gui/flag_mouse_cursor_timeout", b);
	emit flagCursorTimeoutChanged(b);
}

void StelMainView::hideCursor()
{
	// timeout fired...
	// if the feature is not asked, do nothing
	if (!flagCursorTimeout) return;

	// "hide" the current cursor by pushing a Blank cursor
	QGuiApplication::setOverrideCursor(Qt::BlankCursor);
}

void StelMainView::fpsTimerUpdate()
{
	if(!updateQueued)
	{
		updateQueued = true;
		QTimer::singleShot(0, glWidget, qOverload<>(&StelGLWidget::update));
	}
}

#ifdef OPENGL_DEBUG_LOGGING
void StelMainView::logGLMessage(const QOpenGLDebugMessage &debugMessage)
{
	qDebug()<<debugMessage;
}

void StelMainView::contextDestroyed()
{
	qDebug()<<"Main OpenGL context destroyed";
}
#endif

void StelMainView::thereWasAnEvent()
{
	lastEventTimeSec = StelApp::getTotalRunTime();
}

bool StelMainView::needsMaxFPS() const
{
	const double now = StelApp::getTotalRunTime();

	// Determines when the next display will need to be triggered
	// The current policy is that after an event, the FPS is maximum for 2.5 seconds
	// after that, it switches back to the default minfps value to save power.
	// The fps is also kept to max if the timerate is higher than normal speed.
	const double timeRate = stelApp->getCore()->getTimeRate();
	return (now - lastEventTimeSec < 2.5) || fabs(timeRate) > StelCore::JD_SECOND;
}

void StelMainView::moveEvent(QMoveEvent * event)
{
	const QPoint &pos=frameGeometry().topLeft(); // including frame! (Original event->pos() returns top-left of drawing area)

	if (StelApp::isInitialized())
	{
		const qreal dpp = devicePixelRatio();
		stelApp->setDevicePixelsPerPixel(dpp);

		StelApp::immediateSave("video/screen_x", int(std::lround(pos.x()*dpp)));
		StelApp::immediateSave("video/screen_y", int(std::lround(pos.y()*dpp)));
	}
}

void StelMainView::closeEvent(QCloseEvent* event)
{
	Q_UNUSED(event)
	stelApp->quit();
}

//! Delete openGL textures (to call before the GLContext disappears)
void StelMainView::deinitGL()
{
	//fix for bug 1628072 caused by QTBUG-56798
#ifndef QT_NO_DEBUG
	StelOpenGL::clearGLErrors();
#endif

	stelApp->deinit();
	delete gui;
	gui = Q_NULLPTR;
}

void StelMainView::setScreenshotFormat(const QString filetype)
{
	const QString candidate=filetype.toLower();
	const QByteArray candBA=candidate.toUtf8();

	// Make sure format is supported by Qt, but restrict some useless formats.
	QList<QByteArray> formats = QImageWriter::supportedImageFormats();
	formats.removeOne("icns");
	formats.removeOne("wbmp");
	formats.removeOne("cur");
	if (formats.contains(candBA))
	{
		screenShotFormat=candidate;
		// apply setting immediately
		configuration->setValue("main/screenshot_format", candidate);
		emit screenshotFormatChanged(candidate);
	}
	else
	{
		qCritical() << "Invalid filetype for screenshot: " << filetype;
	}
}

void StelMainView::setFlagScreenshotDateFileName(bool b)
{
	flagScreenshotDateFileName=b;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_datetime_filename", b);
	emit flagScreenshotDateFileNameChanged(b);
}

void StelMainView::setScreenshotFileMask(const QString filemask)
{
	screenShotFileMask = filemask;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_datetime_filemask", filemask);
	emit screenshotFileMaskChanged(filemask);
}

void StelMainView::setScreenshotDpi(int dpi)
{
	screenshotDpi=dpi;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_dpi", dpi);
	emit screenshotDpiChanged(dpi);
}

void StelMainView::saveScreenShot(const QString& filePrefix, const QString& saveDir, const bool overwrite)
{
	screenShotPrefix = QFileInfo(filePrefix).fileName(); // Strip away any path elements (Security issue!)
	if (screenShotPrefix.isEmpty())
		screenShotPrefix = "stellarium-";
	screenShotDir = saveDir;
	flagOverwriteScreenshots=overwrite;
	emit screenshotRequested();
}

void StelMainView::doScreenshot(void)
{
	QFileInfo shotDir;
	// Make a screenshot which may be larger than the current window. This is harder than you would think:
	// fbObj the framebuffer governs size of the target image, that's the easy part, but it also has its limits.
	// However, the GUI parts need to be placed properly,
	// HiDPI screens interfere, and the viewing angle has to be maintained.
	// First, image size:
	glWidget->makeCurrent();
	const auto pixelRatio = StelApp::getInstance().getDevicePixelsPerPixel();
	int physImgWidth  = int(stelScene->width() * pixelRatio);
	int physImgHeight = int(stelScene->height() * pixelRatio);
	bool nightModeWasEnabled=nightModeEffect->isEnabled();
	nightModeEffect->setEnabled(false);
	if (flagUseCustomScreenshotSize)
	{
		// Borrowed from Scenery3d renderer: determine maximum framebuffer size as minimum of texture, viewport and renderbuffer size
		QOpenGLContext *context = QOpenGLContext::currentContext();
		if (context)
		{
			context->functions()->initializeOpenGLFunctions();
			//qDebug() << "initializeOpenGLFunctions()...";
			// TODO: Investigate this further when GL memory issues should appear.
			// Make sure we have enough free GPU memory!
#ifndef NDEBUG
#ifdef GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX
			GLint freeGLmemory;
			context->functions()->glGetIntegerv(GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX, &freeGLmemory);
			qCDebug(mainview)<<"Free GPU memory:" << freeGLmemory << "kB -- we ask for " << customScreenshotWidth*customScreenshotHeight*8 / 1024 <<"kB";
#endif
#ifdef GL_RENDERBUFFER_FREE_MEMORY_ATI
			GLint freeGLmemoryAMD[4];
			context->functions()->glGetIntegerv(GL_RENDERBUFFER_FREE_MEMORY_ATI, freeGLmemoryAMD);
			qCDebug(mainview)<<"Free GPU memory (AMD version):" << static_cast<uint>(freeGLmemoryAMD[1])/1024 << "+"
			                 << static_cast<uint>(freeGLmemoryAMD[3])/1024 << " of "
			                 << static_cast<uint>(freeGLmemoryAMD[0])/1024 << "+"
			                 << static_cast<uint>(freeGLmemoryAMD[2])/1024 << "kB -- we ask for "
			                 << customScreenshotWidth*customScreenshotHeight*8 / 1024 <<"kB";
#endif
#endif
			GLint texSize,viewportSize[2],rbSize;
			context->functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texSize);
			context->functions()->glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewportSize);
			context->functions()->glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &rbSize);
			qCDebug(mainview)<<"Maximum texture size:"<<texSize;
			qCDebug(mainview)<<"Maximum viewport dims:"<<viewportSize[0]<<viewportSize[1];
			qCDebug(mainview)<<"Maximum renderbuffer size:"<<rbSize;
			int maximumFramebufferSize = qMin(texSize,qMin(rbSize,qMin(viewportSize[0],viewportSize[1])));
			qCDebug(mainview)<<"Maximum framebuffer size:"<<maximumFramebufferSize;

			physImgWidth =qMin(maximumFramebufferSize, customScreenshotWidth);
			physImgHeight=qMin(maximumFramebufferSize, customScreenshotHeight);
		}
		else
		{
			qCWarning(mainview) << "No GL context for screenshot! Aborting.";
			return;
		}
	}
	// The texture format depends on used GL version. RGB is fine on OpenGL. on GLES, we must use RGBA and circumvent problems with a few more steps.
	bool isGLES=(QOpenGLContext::currentContext()->format().renderableType() == QSurfaceFormat::OpenGLES);

	QOpenGLFramebufferObjectFormat fbFormat;
	fbFormat.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
	fbFormat.setInternalTextureFormat(isGLES ? GL_RGBA : GL_RGB); // try to avoid transparent background!
	QOpenGLFramebufferObject * fbObj = new QOpenGLFramebufferObject(physImgWidth, physImgHeight, fbFormat);
	fbObj->bind();
	// Now the painter has to be convinced to paint to the potentially larger image frame.
	QOpenGLPaintDevice fbObjPaintDev(physImgWidth, physImgHeight);

	// It seems the projector has its own knowledge about image size. We must adjust fov and image size, but reset afterwards.
	StelCore *core=StelApp::getInstance().getCore();
	StelProjector::StelProjectorParams pParams=core->getCurrentStelProjectorParams();
	StelProjector::StelProjectorParams sParams=pParams;
	//qCDebug(mainview) << "Screenshot Viewport: x" << pParams.viewportXywh[0] << "/y" << pParams.viewportXywh[1] << "/w" << pParams.viewportXywh[2] << "/h" << pParams.viewportXywh[3];
	const auto virtImgWidth  = std::ceil(physImgWidth  / pixelRatio);
	const auto virtImgHeight = std::ceil(physImgHeight / pixelRatio);
	sParams.viewportXywh[2] = virtImgWidth;
	sParams.viewportXywh[3] = virtImgHeight;

	sParams.viewportCenter.set(0.0+(0.5+pParams.viewportCenterOffset.v[0])*virtImgWidth,
	                           0.0+(0.5+pParams.viewportCenterOffset.v[1])*virtImgHeight);
	sParams.viewportFovDiameter = qMin(virtImgWidth,virtImgHeight);
	core->setCurrentStelProjectorParams(sParams);

	QPainter painter;
	painter.begin(&fbObjPaintDev);
	// next line was above begin(), but caused a complaint. Maybe use after begin()?
	painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
	stelScene->setSceneRect(0, 0, virtImgWidth, virtImgHeight);

#ifndef NO_GUI
	// push the button bars back to the sides where they belong, and fix root item clipping its children.
	dynamic_cast<StelGui*>(gui)->getSkyGui()->setGeometry(0, 0, virtImgWidth, virtImgHeight);
	rootItem->setSize(QSize(virtImgWidth, virtImgHeight));
	dynamic_cast<StelGui*>(gui)->forceRefreshGui(); // refresh bar position.
#endif

	stelScene->render(&painter, QRectF(), QRectF(0,0,virtImgWidth,virtImgHeight) , Qt::KeepAspectRatio);
	painter.end();

	QImage im;
	if (isGLES)
	{
		// We have RGBA texture with possibly empty spots when atmosphere was off.
		// See toImage() help entry why to create wrapper here.
		QImage fboImage(fbObj->toImage());
		//qDebug() << "FBOimage format:" << fboImage.format(); // returns Format_RGBA8888_Premultiplied
		QImage im2(fboImage.constBits(), fboImage.width(), fboImage.height(), QImage::Format_RGBX8888);
		im=im2.copy();
	}
	else
		im=fbObj->toImage();
	fbObj->release();
	delete fbObj;
#ifdef HAVE_EXIV2
	const bool writeMetadata = flagScreenShotWriteExif &&
	                           QStringList({"jpg", "jpeg", "png", "tif", "tiff"}).contains(screenShotFormat);
	// Save the J2000 projector with the screenshot viewport before restoring the live viewport.
	const StelProjectorP screenshotProjector = writeMetadata ? core->getProjection(StelCore::FrameJ2000) : StelProjectorP{};
#endif
	// reset viewport and GUI
	core->setCurrentStelProjectorParams(pParams);
	nightModeEffect->setEnabled(nightModeWasEnabled);
	stelScene->setSceneRect(0, 0, pParams.viewportXywh[2], pParams.viewportXywh[3]);
	rootItem->setSize(QSize(pParams.viewportXywh[2], pParams.viewportXywh[3]));
#ifndef NO_GUI
	StelGui* stelGui = dynamic_cast<StelGui*>(gui);
	if (stelGui)
	{
		stelGui->getSkyGui()->setGeometry(0, 0, pParams.viewportXywh[2], pParams.viewportXywh[3]);
		stelGui->forceRefreshGui();
	}
#endif
	if (nightModeWasEnabled)
	{
		for (int row=0; row<im.height(); ++row)
			for (int col=0; col<im.width(); ++col)
			{
				QRgb rgb=im.pixel(col, row);
				int gray=qGray(rgb);
				im.setPixel(col, row, qRgb(gray, 0, 0));
			}
	}
	if (flagInvertScreenShotColors)
		im.invertPixels();

	if (StelFileMgr::getScreenshotDir().isEmpty())
	{
		qWarning() << "Oops, the directory for screenshots is not set! Let's try create and set it...";
		// Create a directory for screenshots if main/screenshot_dir option is unset and user do screenshot at the moment!
		QString screenshotDirSuffix = "/Stellarium";
		QString screenshotDir;
		if (!QStandardPaths::standardLocations(QStandardPaths::PicturesLocation).isEmpty())
		{
			screenshotDir = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation).constFirst();
			screenshotDir.append(screenshotDirSuffix);
		}
		else
			screenshotDir = StelFileMgr::getUserDir().append(screenshotDirSuffix);

		try
		{
			StelFileMgr::setScreenshotDir(screenshotDir);
			StelApp::getInstance().getSettings()->setValue("main/screenshot_dir", screenshotDir);
		}
		catch (std::runtime_error &e)
		{
			qCritical() << "Error: cannot create screenshot directory:" << e.what();
		}
	}

	if (screenShotDir == "")
		shotDir = QFileInfo(StelFileMgr::getScreenshotDir());
	else
		shotDir = QFileInfo(screenShotDir);

	if (!shotDir.isDir())
	{
		qCritical() << "Requested screenshot directory is not a directory: " << QDir::toNativeSeparators(shotDir.filePath());
		return;
	}
	else if (!shotDir.isWritable())
	{
		qCritical() << "Requested screenshot directory is not writable: " << QDir::toNativeSeparators(shotDir.filePath());
		return;
	}

	QFileInfo shotPath;
	if (flagOverwriteScreenshots)
	{
		shotPath = QFileInfo(shotDir.filePath() + "/" + screenShotPrefix + "." + screenShotFormat);
	}
	else
	{
		QString shotPathString;
		if (flagScreenshotDateFileName)
		{
			// name screenshot files with current time
			QString currentTime = QDateTime::currentDateTime().toString(screenShotFileMask);
			shotPathString = QString("%1/%2%3.%4").arg(shotDir.filePath(), screenShotPrefix, currentTime, screenShotFormat);
			shotPath = QFileInfo(shotPathString);
		}
		else
		{
			// build filter for file list, so we only select Stellarium screenshot files (prefix*.format)
			QString shotFilePattern = QString("%1*.%2").arg(screenShotPrefix, screenShotFormat);
			QStringList fileNameFilters(shotFilePattern);
			// get highest-numbered file in screenshot directory
			QDir dir(shotDir.filePath());
			QStringList existingFiles = dir.entryList(fileNameFilters);

			// screenshot number - default to 1 for empty directory
			int shotNum = 1;
			if (!existingFiles.empty())
			{
				// already have screenshots, find largest number
				QString lastFileName = existingFiles[existingFiles.size() - 1];

				// extract number from highest-numbered file name
				QString lastShotNumString = lastFileName.replace(screenShotPrefix, "").replace("." + screenShotFormat, "");
				// new screenshot number = start at highest number
				shotNum = lastShotNumString.toInt() + 1;
			}

			// build new screenshot path: "path/prefix-num.format"
			// num is at least 3 characters
			QString shotNumString = QString::number(shotNum).rightJustified(3, '0');
			shotPathString = QString("%1/%2%3.%4").arg(shotDir.filePath(), screenShotPrefix, shotNumString, screenShotFormat);
			shotPath = QFileInfo(shotPathString);
			// validate if new screenshot number is valid (non-existent)
			while (shotPath.exists()) {
				shotNum++;
				shotNumString = QString::number(shotNum).rightJustified(3, '0');
				shotPathString = QString("%1/%2%3.%4").arg(shotDir.filePath(), screenShotPrefix, shotNumString, screenShotFormat);
				shotPath = QFileInfo(shotPathString);
			}
		}
	}
	/*
	// OPTIONAL: Determine free space and reject storing. This should avoid filling user space.
	QStorageInfo storageInfo(shotPath.filePath());
	if (storageInfo.bytesAvailable() < 50*1024*1024)
	{
		qWarning() << "Less than 50MB free. Not storing screenshot to" << shotPath.filePath();
		qWarning() << "You must clean up your system to free disk space!";
		return;
	}
	*/

	// Set preferred image resolution (for some printing workflows)
	im.setDotsPerMeterX(qRound(screenshotDpi*100./2.54));
	im.setDotsPerMeterY(qRound(screenshotDpi*100./2.54));
	const QString path = shotPath.filePath();
	qInfo() << "Saving screenshot to file: " << QDir::toNativeSeparators(path);
	QFile file(path);
	QIODevice* imageDevice = &file;
#ifdef HAVE_EXIV2
	QBuffer encodedImage;
	if (writeMetadata)
		imageDevice = &encodedImage;
#endif
	{
		QImageWriter imageWriter(imageDevice, screenShotFormat.toUtf8());
		if (screenShotFormat=="tif")
			imageWriter.setCompression(1); // use LZW
		if (screenShotFormat=="jpg")
		{
			imageWriter.setQuality(75); // This is actually default
		}
		if (screenShotFormat=="jpeg")
		{
			imageWriter.setQuality(100);
		}
		if (!imageWriter.write(im))
		{
			qCritical() << "Failed to write screenshot:" << path << qUtf8Printable(imageWriter.errorString());
			return;
		}
	}
	imageDevice->close();

#ifdef HAVE_EXIV2
	if (writeMetadata)
	{
		QSaveFile output(path);
		if (!output.open(QIODevice::WriteOnly) ||
		    !writeExif(core, encodedImage.data(), output, im.width(), im.height(), screenshotProjector) ||
		    !output.commit())
		{
			qCritical() << "Failed to save screenshot:" << path << qUtf8Printable(output.errorString());
		}
	}
#endif
}

#ifdef HAVE_EXIV2
void StelMainView::setFlagScreenshotWriteExif(const bool writeExif)
{
	flagScreenShotWriteExif = writeExif;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_exif", flagScreenShotWriteExif);
	emit flagScreenshotWriteExifChanged(flagScreenShotWriteExif);
}

void StelMainView::setFlagScreenshotWriteHostID(const bool writeHostID)
{
	flagScreenShotWriteHostID = writeHostID;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_exif_hostID", flagScreenShotWriteHostID);
	emit flagScreenshotWriteHostIDChanged(flagScreenShotWriteHostID);
}

void StelMainView::setScreenshotArtist(const QString artistName)
{
	screenShotArtist = artistName;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_artist", artistName);
	emit screenshotArtistChanged(artistName);
}

void StelMainView::setScreenshotCopyright(const QString copyrightName)
{
	screenShotCopyright = copyrightName;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_copyright", copyrightName);
	emit screenshotCopyrightChanged(copyrightName);
}

void StelMainView::setScreenshotTerms(const QString terms)
{
	screenShotTerms = terms;
	StelApp::getInstance().getSettings()->setValue("main/screenshot_terms", terms);
	emit screenshotTermsChanged(screenShotTerms);
}

// Helper to convert decimal degrees to EXIF GPS rational components (Degrees, Minutes, Seconds)
std::string convertToExifDms(double decimalDegrees)
{
	double absolute = std::abs(decimalDegrees);
	int degrees = static_cast<int>(absolute);

	double minutesRaw = (absolute - degrees) * 60.0;
	int minutes = static_cast<int>(minutesRaw);

	double seconds = (minutesRaw - minutes) * 60.0;

	// EXIF rational structures accept strings formatted as "deg/1 min/1 sec/1000"
	// We scale seconds by 1000 to preserve precision up to 3 decimal places
	std::ostringstream oss;
	oss << degrees << "/1 " << minutes << "/1 "
	    << static_cast<int>(std::round(seconds * 1000.0)) << "/1000";
	return oss.str();
}
// Auxiliary function by Claude.ai.
// Add an XMP ordered array (rdf:Seq) of values
static void setSeq(Exiv2::XmpData& xmp, const std::string& key,
		   const std::vector<std::string>& items)
{
	auto v = Exiv2::Value::create(Exiv2::xmpSeq);
	for (const auto& s : items) v->read(s);   // each read() appends one item
	xmp.add(Exiv2::XmpKey(key), v.get());
}

struct AvmSpatialData
{
	double raDeg;
	double decDeg;
	double scaleXDegPerPx;
	double scaleYDegPerPx;
	double rotationDeg;
	double refPixelX;
	double refPixelY;
};

AvmSpatialData computeAvmSpatial(StelCore* core, const StelProjectorP& proj)
{
	// The projector reports the center relative to its viewport origin in device pixels.
	const auto viewportCenter = proj->getViewportCenter();
	const double cx = viewportCenter[0] + proj->getViewportPosX();
	const double cy = viewportCenter[1] + proj->getViewportPosY();

	// 1. Unproject the true projection center to J2000 coordinates
	Vec3d centerJ2000;
	proj->unProject(cx, cy, centerJ2000);

	double raRad = 0.0, decRad = 0.0;
	StelUtils::rectToSphe(&raRad, &decRad, centerJ2000);

	// 2. Step slightly toward J2000 North (+Dec) to measure local orientation & pixel scale
	constexpr double deltaRad = 10.0 * M_PI / (180.0 * 3600.0); // 10 arcseconds
	double northDecRad = decRad + deltaRad;
	double northRaRad  = raRad;
	if (northDecRad > M_PI_2)
	{
		northDecRad = M_PI - northDecRad;
		northRaRad += M_PI;
	}

	Vec3d northJ2000;
	StelUtils::spheToRect(northRaRad, northDecRad, northJ2000);

	Vec3d winCenter, winNorth;
	proj->project(centerJ2000, winCenter);
	proj->project(northJ2000, winNorth);

	// 3. Rotation angle (OpenGL +Y is already "up" toward top of screenshot)
	const double dx = winNorth[0] - winCenter[0];
	const double dy = winNorth[1] - winCenter[1];

	// AVM 1.2, 6.2.2: the sign of Scale[1] marks a mirrored image, Scale[2] is always positive.
	const bool mirrored = (core->getFlipHorz() != core->getFlipVert());
	// AVM 1.2, 6.2.1: positive rotation turns north counter-clockwise from "up" (clockwise in a mirrored image).
	double rotDeg = std::atan2(mirrored ? dx : -dx, dy) * (180.0 / M_PI);
	if (rotDeg < 0.0)
		rotDeg += 360.0;

	// 4. Pixel scale at the projection center in degrees per device pixel
	const double scaleDegPerImagePx = (deltaRad * 180.0 / M_PI) / std::hypot(dx, dy);

	const double scaleX = mirrored ? scaleDegPerImagePx : -scaleDegPerImagePx;
	const double scaleY = scaleDegPerImagePx;

	// 5. The lower-left pixel center is (0.5, 0.5) in OpenGL window coordinates.
	// Add 0.5 to each coordinate to map that center to FITS (1, 1) for AVM.
	const double refPixelX = cx + 0.5;
	const double refPixelY = cy + 0.5;

	double raDeg = raRad * (180.0 / M_PI);
	if (raDeg < 0.0)
		raDeg += 360.0;

	return {
		raDeg,
		decRad * (180.0 / M_PI),
		scaleX,
		scaleY,
		rotDeg,
		refPixelX,
		refPixelY
	};
}

bool StelMainView::writeExif(StelCore *core, const QByteArray& imageBytes, QIODevice& output,
			     const int imWidth, const int imHeight, const StelProjectorP& screenshotProjector)
{
	if (imageBytes.isEmpty())
		return false;

#if EXIV2_TEST_VERSION(0, 28, 0)
	using ImageSize = size_t;
#else
	using ImageSize = long;
#endif
	constexpr auto maxImageSize = static_cast<quint64>(std::numeric_limits<ImageSize>::max());
	if (static_cast<quint64>(imageBytes.size()) > maxImageSize)
	{
		qWarning() << "Screenshot is too large for Exiv2 metadata:" << imageBytes.size();
		return output.write(imageBytes) == imageBytes.size();
	}

	auto fmtDouble = [](double val, int precision = 8)
	{
		std::ostringstream oss;
		oss << std::fixed << std::setprecision(precision) << val;
		return oss.str();
	};
	try
	{
		StelMovementMgr *movMgr=GETSTELMODULE(StelMovementMgr);
		StelLocation loc=core->getCurrentLocation();
		LandscapeMgr *landscapeMgr=dynamic_cast<LandscapeMgr*>(GETSTELMODULE(LandscapeMgr));
		StelPropertyMgr *propMgr=StelApp::getInstance().getStelPropertyManager();
		StelSkyDrawer *drawer=core->getSkyDrawer();

		const auto* data = reinterpret_cast<const Exiv2::byte*>(imageBytes.constData());
		auto image = Exiv2::ImageFactory::open(data, static_cast<ImageSize>(imageBytes.size()));
		Exiv2::ExifData &exifData = image->exifData();
		Exiv2::XmpData  &xmpData  = image->xmpData();

		QVariantMap infoMap; // Container to store image and scene information
		StelObjectMgr *objMgr=&StelApp::getInstance().getStelObjectMgr();
		const auto sel=objMgr->getSelectedObject();
		if (sel.length()>0)
		{
			infoMap = sel[0]->getInfoMap(core);
		}

		// See https://exiv2.org/examples.html#example2, but we can use more modern syntax that reads/assigns respective data type automatically.

		// TECHNICALITIES

		exifData["Exif.Image.Software"]       = "Stellarium " + StelUtils::getApplicationVersion().toStdString();
		exifData["Exif.Image.ImageWidth"]     = std::to_string(imWidth);
		exifData["Exif.Image.ImageLength"]    = std::to_string(imHeight);
		exifData["Exif.Image.XResolution"]    = QString("%1/1").arg(screenshotDpi).toStdString();
		exifData["Exif.Image.YResolution"]    = QString("%1/1").arg(screenshotDpi).toStdString();
		exifData["Exif.Image.ResolutionUnit"] = "2"; // 2=inches
		exifData["Exif.Image.Artist"]         = screenShotArtist.toStdString();
		if (flagScreenShotWriteHostID)
			exifData["Exif.Image.HostComputer"]   = QString("%1 (%2)").arg(QSysInfo::machineHostName(), StelUtils::getOperatingSystemInfo()).toStdString();
		if (screenShotCopyright.length()>0)
			exifData["Exif.Image.Copyright"] = QString("%1, %2. %3").
								arg(QString::number(QDate::currentDate().year()),
								    screenShotCopyright,
								    screenShotTerms).toStdString();
		// SIMULATION TIME
		const QDateTime now  = QDateTime::currentDateTime();
		const QString nowStr = StelUtils::julianDayToExifString(now.date().toJulianDay() + StelUtils::qTimeToJDFraction(now.time()));

		// No problems before 1970/1900! IrfanView even accepts negative and 5-digit years.
		// Add Zone-based simulation time as date of exposure
		const double tzOffset = core->getUTCOffset(core->getJD());
		QString dateTimeStr=StelUtils::julianDayToExifString(core->getJD()+tzOffset/24.);
		// Timezone format could be "Z", but we use only the long variants "+HH:MM" or "-HH:MM".
		QTime tz = QTime(0, 0, 0).addSecs(static_cast<int>(3600*qAbs(tzOffset)));
		QString timeZone = QString(tzOffset<0.0 ? "-%1" : "+%1").arg(tz.toString("hh:mm"));
		// DateTimeOriginal is officially specified with 4-digit years only. At least one viewer can work with 6-digit and/or negative years.
		// I propose we start with being generous. If a user reports a problem, we can return to 4-digit positive-only later.
		exifData["Exif.Photo.DateTimeOriginal"]    = dateTimeStr.toStdString(); // simulation time.
		infoMap["date_time"]                       = StelUtils::julianDayToISO8601String(core->getJD()+tzOffset/24.);
		exifData["Exif.Photo.DateTimeDigitized"]   = nowStr.toStdString();      // image creation time
		exifData["Exif.Photo.OffsetTimeOriginal"]  = timeZone.toStdString();
		//exifData["Exif.Image.TimeZoneOffset"]    = timeZone.toStdString();// Ill-defined. Better don't use!
		xmpData["Xmp.exif.TimeZoneName"]           = loc.ianaTimeZone.toStdString(); // Use a customized XMP tag. Name is free!

		// GPS Timestamp is always UTC.
		int year, month, day, hour, minute, second;
		StelUtils::getDateTimeFromJulianDay(core->getJD(), &year, &month, &day, &hour, &minute, &second);
		// Caveat: Not sure if this works with negative years. See StelUtils::julianDayToISO8601String()
		exifData["Exif.GPSInfo.GPSDateStamp"] = QString("%1:%2:%3")                    // String,  "YYYY:MM:DD"
							.arg(year,4,10,QLatin1Char('0'))
							.arg(month,2,10,QLatin1Char('0'))
							.arg(day,2,10,QLatin1Char('0')).toStdString();
		exifData["Exif.GPSInfo.GPSTimeStamp"] = QString("%1/1 %2/1 %3/1")            // 3 rational numbers, hh/1, mm/1, ss/1.
							.arg(hour,2,10,QLatin1Char('0'))
							.arg(minute,2,10,QLatin1Char('0'))
							.arg(second,2,10,QLatin1Char('0')).toStdString();

		// LOCATION
		exifData["Exif.GPSInfo.GPSVersionID"]        = "2 2 0 0"; // mandatory.
		if (loc.planetName=="Earth")
			exifData["Exif.GPSInfo.GPSMapDatum"] = "WGS-84"; // fixed for Earth, omit for other places.
		exifData["Exif.GPSInfo.GPSLatitudeRef"]      = (loc.getLatitude()>0.f ? "N" : "S");
		exifData["Exif.GPSInfo.GPSLatitude"]         = convertToExifDms(loc.getLatitude()); // 3 rational numbers dd/1,mm/1,ss/1
		exifData["Exif.GPSInfo.GPSLongitudeRef"]     = (loc.getLongitude()>0.f ? "E" : "W");
		exifData["Exif.GPSInfo.GPSLongitude"]        = convertToExifDms(loc.getLongitude()); // 3 rational numbers dd/1,mm/1,ss/1
		exifData["Exif.GPSInfo.GPSAltitudeRef"]      = loc.altitude >= 0 ? "0" : "1"; // 0 indicates positive MASL, 1 negative.
		exifData["Exif.GPSInfo.GPSAltitude"]         = QString("%1/1").arg(abs(loc.altitude)).toStdString(); // 1 rational number, meters
		if (landscapeMgr->getFlagAtmosphere())
		{
			exifData["Exif.Photo.Temperature"] = QString("%1/100").arg(int(100.*drawer->getAtmosphereTemperature())).toStdString(); // [Celsius]
			exifData["Exif.Photo.Pressure"]    = QString("%1/100").arg(int(100.*drawer->getAtmospherePressure())).toStdString();    // [hPa]
		}

		// TARGET and view orientation?
		double azimuth=0;
		double altitude=0;
		Vec3d currentAim=core->j2000ToAltAz(movMgr->getViewDirectionJ2000(), StelCore::RefractionOff);
		StelUtils::rectToSphe(&azimuth, &altitude, currentAim);
		azimuth= StelUtils::fmodpos(180.-azimuth*M_180_PI, 360.);
		altitude *= M_180_PI;

		exifData["Exif.GPSInfo.GPSImgDirection"]     = QString("%1/1000").arg(QString::number(int(round(azimuth*1000.0)))).toStdString(); // True azimuth, degrees [0..359.99]
		exifData["Exif.Photo.CameraElevationAngle"]  = QString("%1/1000").arg(QString::number(int(round(altitude*1000.0)))).toStdString(); // center orientation, degrees
		exifData["Exif.GPSInfo.GPSImgDirectionRef"]  = "T"; // azimuth value is True (not magnetic) azimuth

		// Not sure whether we should (ab)use those?
		//exifData["Exif.GPSInfo.GPSDestLatitudeRef"]  = "N"); // "N"/"S" -- declination of target
		//exifData["Exif.GPSInfo.GPSDestLatitude"]     = lat); // 3 rational numbers dd/1,mm/1,ss/1 -- declination of target
		//exifData["Exif.GPSInfo.GPSDestLongitudeRef"] = "E"); // "E"/"W" -- RA of target
		//exifData["Exif.GPSInfo.GPSDestLongitude"]    = lng); // 3 rational numbers dd/1,mm/1,ss/1 -- RA of target

		// We may want to use Xmp.avm (Astronomy Visualization Metadata) to extend descriptions with astronomical coordinates.
		// A full table is at https://noirlab.edu/public/media/archives/techdocs/pdf/techdoc115.pdf
		AvmSpatialData avm=computeAvmSpatial(core, screenshotProjector);
		xmpData["Xmp.avm.MetadataVersion"]         = "1.2";
		xmpData["Xmp.avm.Type"]                    = "Simulation";
		setSeq(xmpData, "Xmp.avm.Instrument", {"Stellarium " + StelUtils::getApplicationVersion().toStdString()}); // an ordered list in AVM
		xmpData["Xmp.avm.Spatial.CoordinateFrame"] = "ICRS";
		xmpData["Xmp.avm.Spatial.Equinox"]         = "J2000";
		xmpData["Xmp.avm.Spatial.Quality"]         = "Full";
		xmpData["Xmp.avm.MetadataDate"]            = StelUtils::julianDayToISO8601String(now.date().toJulianDay() + StelUtils::qTimeToJDFraction(now.time())).toStdString();
		xmpData["Xmp.avm.Spatial.Rotation"]        = fmtDouble(avm.rotationDeg, 6);
		setSeq(xmpData, "Xmp.avm.Spatial.ReferencePixel",     {fmtDouble(avm.refPixelX, 2), fmtDouble(avm.refPixelY, 2)});
		setSeq(xmpData, "Xmp.avm.Spatial.ReferenceValue",     {fmtDouble(avm.raDeg, 8), fmtDouble(avm.decDeg, 8)});
		setSeq(xmpData, "Xmp.avm.Spatial.Scale",              {fmtDouble(avm.scaleXDegPerPx, 10), fmtDouble(avm.scaleYDegPerPx, 10)});
		setSeq(xmpData, "Xmp.avm.Spatial.ReferenceDimension", {std::to_string(imWidth), std::to_string(imHeight)});
		if (sel.length()>0)
			xmpData["Xmp.dc.subject"] = sel[0]->getNameI18n().toStdString(); // AVM Subject.Name is stored as dc:subject

		// BIG TOPIC: Projections. A few non-perspective projections are defined as panorama formats by Google. But for some, we can only specify projection name and our VFoV.
		const double fov=core->getMovementMgr()->getCurrentFov();

		const StelCore::ProjectionType projType=core->getCurrentProjectionType();
		switch (projType)
		{
			case StelCore::ProjectionPerspective:
			{
				const double focalLengthEquiv=24.0/(2*tan(fov*M_PI_180*0.5));
				// Set the human-readable string descriptive name
				exifData["Exif.Photo.LensModel"] = QString("%1-mm (35mm equivalent) Perspective Lens with FOV %2 degrees")
						.arg(QString::number(focalLengthEquiv, 'f', 1), QString::number(fov, 'f', 1)).toStdString();
				exifData["Exif.Photo.FocalLengthIn35mmFilm"] = QString::number(int(focalLengthEquiv)).toStdString();
				//exifData["Exif.Image.FocalLength"]          =  focalLengthEquiv; // Maybe explicitly add this, or some f as diagonal relative to 35mm? (vFoV=24mm)

				// Tentative first tags, suggested by Claude.
				xmpData["Xmp.avm.Spatial.CoordsystemProjection"] = "TAN";

				break;
			}
			case StelCore::ProjectionCylinderFill:
			{
				// Set the human-readable string descriptive name
				exifData["Exif.Photo.LensModel"] = "360x180-degree Equirectangular Lens";

				// AVM
				xmpData["Xmp.avm.Spatial.CoordsystemProjection"] = "CAR"; // Plate Carrée
				// The values from AVM are only correct if W==2H. For 'general' screenshots this is not guaranteed, we must recompute.
				setSeq(xmpData, "Xmp.avm.Spatial.Scale", {std::to_string((avm.scaleXDegPerPx>0 ? 360. : -360.)/imWidth),
									  std::to_string(180./imHeight)});

				// GPano tags. These describe a full-size equirectangular.
				xmpData["Xmp.GPano.ProjectionType"] = "equirectangular";
				xmpData["Xmp.GPano.UsePanoramaViewer"] = "True";
				xmpData["Xmp.GPano.FullPanoWidthPixels"]  = std::to_string(imWidth);
				xmpData["Xmp.GPano.FullPanoHeightPixels"] = std::to_string(imHeight);
				// Unfortunately, if not 2:1 sized, GPano viewers will still not show it. So this requires custom screenshot sizes.
				if (imWidth != 2*imHeight)
				{
					qInfo() << "EXIF Info: Image dimension skewed. This will not load as panorama in GPano aware viewers. Use custom size if needed.";
					exifData["Exif.Photo.LensModel"] = "360x180-degree Rectangular Lens";
				}
				// TBD: We can offset viewport centre also here, but it may not be meaningful in XMP terms.
				break;
			}
			case StelCore::ProjectionCylinder:
			{
				// Set the human-readable string descriptive name
				exifData["Exif.Photo.LensModel"] = QString("%1-degree VFoV Equidistant Cylinder Lens").arg(QString::number(fov, 'f', 1)).toStdString();

				// GPano tags
				xmpData["Xmp.GPano.ProjectionType"] = "equirectangular";
				xmpData["Xmp.GPano.UsePanoramaViewer"]    = "True";
				xmpData["Xmp.GPano.CroppedAreaImageWidthPixels"]  = std::to_string(imWidth);
				xmpData["Xmp.GPano.CroppedAreaImageHeightPixels"] = std::to_string(imHeight);

				// Define the full field of view dimensions in pixels
				const int hFull=imHeight*(180./fov);
				xmpData["Xmp.GPano.FullPanoHeightPixels"] = std::to_string(hFull);
				xmpData["Xmp.GPano.FullPanoWidthPixels"]  = std::to_string(2*hFull);

				// Deal with Stellarium's projection offset variables
				const double centerOffset_x =  core->getViewportHorizontalOffset()*imWidth/100.;
				const double centerOffset_y = -core->getViewportVerticalOffset()*imHeight/100.; // VERIFY DIRECTION

				// Define the portion of the view our crop actually occupies
				// We actually are zooming into the center of a much larger pano.
				// TBD: check viewport offset handling!
				xmpData["Xmp.GPano.CroppedAreaLeftPixels"]   = std::to_string(int((2*hFull-imWidth)/2  + centerOffset_x));
				xmpData["Xmp.GPano.CroppedAreaTopPixels"]    = std::to_string(int((  hFull-imHeight)/2 + centerOffset_y));

				// Spatial Orientation (Pan/Tilt/Roll)
				double gpanoHeading, gpanoPitch;
				// Convert Stellarium's active viewport center coordinates to match the GPano definitions:
				if (movMgr->getMountMode()==StelMovementMgr::MountAltAzimuthal)
				{
					gpanoHeading = azimuth; // Ensure 0 = North, 90 = East
					gpanoPitch   = altitude; // Horizon = 0, Zenith = 90, Nadir = -90
				}
				else
				{
					double ra=0;
					double dec=0;
					Vec3d currentAim=core->j2000ToEquinoxEqu(movMgr->getViewDirectionJ2000(), StelCore::RefractionOff);
					StelUtils::rectToSphe(&ra, &dec, currentAim);
					ra   = StelUtils::fmodpos(ra*M_180_PI, 360.); // We use ra in degrees here.
					dec *= M_180_PI;

					gpanoHeading = 360.-ra; // we must obey azimuthal sense of rotation.
					gpanoPitch   = dec; // Equator = 0, N.Pole = 90, S.Pole = -90
				}
				xmpData["Xmp.GPano.PoseHeadingDegrees"] = std::to_string(gpanoHeading);
				xmpData["Xmp.GPano.PosePitchDegrees"]   = std::to_string(gpanoPitch);
				xmpData["Xmp.GPano.PoseRollDegrees"]    = "0";

				// AVM
				xmpData["Xmp.avm.Spatial.CoordsystemProjection"] = "CAR"; // Plate Carrée

				break;
			}
			case StelCore::ProjectionMercator:
			{
				// Set the human-readable string descriptive name
				exifData["Exif.Photo.LensModel"] = QString("%1-degree VFoV Mercator Lens").arg(QString::number(fov, 'f', 1)).toStdString();

				xmpData["Xmp.GPano.ProjectionType"] = "cylindrical";
				xmpData["Xmp.GPano.CroppedAreaImageWidthPixels"]  = std::to_string(imWidth);
				xmpData["Xmp.GPano.CroppedAreaImageHeightPixels"] = std::to_string(imHeight);

				// All the remaining are rather hypothetical: I have no software to test the results.
				// Define the full field of view dimensions in pixels
				// The cylindrical projects the poles to infinity. We cut off somewhere near 80° unless viewport is also shifted.
				// Esp., we must know width of a full 360° pano. The height remains unspecified, because it is always a crop.
				// 2*pi*pxPerRad should be 360° width! So simple?

				const double centerPixelPerRad = screenshotProjector->getPixelPerRadAtCenter();
				xmpData["Xmp.GPano.FullPanoWidthPixels"]  = std::to_string(int(2*M_PI*centerPixelPerRad));
				xmpData["Xmp.GPano.CroppedAreaTopPixels"] = std::to_string(int((-imHeight)/2)); // TBD: Adjust for viewport shift.

				// 4. Define the portion of the view your crop actually occupies
				// We actually are zooming into the center of a much larger pano.
				// The left edge depends on view size and view azimuth.
				if (imWidth>=int(2*M_PI*centerPixelPerRad)) // fully zoomed out?
					xmpData["Xmp.GPano.CroppedAreaLeftPixels"]   = std::to_string(0);
				else
					xmpData["Xmp.GPano.CroppedAreaLeftPixels"]   = std::to_string(int(M_PI*centerPixelPerRad-imWidth/2));

				// Spatial Orientation (Pan/Tilt/Roll)
				double gpanoHeading, gpanoPitch;
				// Convert Stellarium's active viewport center coordinates to match the GPano definitions:
				if (movMgr->getMountMode()==StelMovementMgr::MountAltAzimuthal)
				{
					gpanoHeading = azimuth; // Ensure 0 = North, 90 = East
					gpanoPitch   = altitude; // Horizon = 0, Zenith = 90, Nadir = -90
				}
				else
				{
					double ra=0;
					double dec=0;
					Vec3d currentAim=core->j2000ToEquinoxEqu(movMgr->getViewDirectionJ2000(), StelCore::RefractionOff);
					StelUtils::rectToSphe(&ra, &dec, currentAim);
					ra   = StelUtils::fmodpos(ra*M_180_PI, 360.); // We use ra in degrees here.
					dec *= M_180_PI;

					gpanoHeading = 360.-ra; // we must obey azimuthal sense of rotation.
					gpanoPitch   = dec; // Equator = 0, N.Pole = 90, S.Pole = -90
				}

				xmpData["Xmp.GPano.PoseHeadingDegrees"] = std::to_string(gpanoHeading);
				xmpData["Xmp.GPano.PosePitchDegrees"]   = std::to_string(gpanoPitch);
				xmpData["Xmp.GPano.PoseRollDegrees"]    = "0";

				xmpData["Xmp.avm.Spatial.CoordsystemProjection"] = "MER"; // Mercator

				break;
			}
			default:
			{
				const QMap<StelCore::ProjectionType, QPair<QString, QString>>pMap = {
					{StelCore::ProjectionStereographic, {"STG", "Stereographic"}},
					{StelCore::ProjectionFisheye,       {"ARC", "Fisheye"}},
					{StelCore::ProjectionEqualArea,     {"ZEA", "Equal-Area"}},
					{StelCore::ProjectionHammer,        {"AIT", "Hammer-Aitoff"}},
					{StelCore::ProjectionMollweide,     {"",    "Mollweide"}},
					{StelCore::ProjectionOrthographic,  {"SIN", "Orthographic"}},
					{StelCore::ProjectionSinusoidal,    {"",    "Sinusoidal"}},
					{StelCore::ProjectionMiller,        {"",    "Miller Cylindrical"}}};
				// Set the human-readable string descriptive name
				QPair<QString, QString>pCode=pMap.value(projType, {"", "unknown-type"});
				exifData["Exif.Photo.LensModel"] = QString("%1-degree VFoV %2 Lens").arg(QString::number(fov, 'f', 1), pCode.second).toStdString();
				if (!pCode.first.isEmpty())
					xmpData["Xmp.avm.Spatial.CoordsystemProjection"] = pCode.first.toStdString();
			}
		}

		// NOW, ADD SOME IMAGE DESCRIPTION
		// We can throw in some more image information into Exif.Photo.UserComment. This can be a packed JSON string as well!

		const QMap<StelMovementMgr::MountMode, QString>mountModeMap = {
			{ StelMovementMgr::MountAltAzimuthal      , "azimuthal"},
			{ StelMovementMgr::MountEquinoxEquatorial , "equatorial"},
			{ StelMovementMgr::MountGalactic          , "galactic"},
			{ StelMovementMgr::MountSupergalactic     , "supergalactic"}
		};
		infoMap["mount_mode"] = mountModeMap.value(movMgr->getMountMode(), "unspecified");

		infoMap["location_name"]   = loc.name;
		infoMap["location_region"] = loc.region;
		infoMap["location_timezone_name"] = loc.ianaTimeZone;

		// If landscape is displayed sets location, prefer use of landscape name.
		Landscape *landscape=landscapeMgr->getCurrentLandscape();
		if (landscapeMgr->getFlagLandscapeSetsLocation() && landscape->hasLocation() && landscapeMgr->getFlagLandscape())
		{
			if (landscape->getLocation().name.length()>0)
				infoMap["location_name"]=landscape->getLocation().name;
			else
				infoMap["location_name"]=landscape->getName();
			if (landscape->getLocation().region.length()>0)
				infoMap["location_region"]=landscape->getLocation().region;
		}
		infoMap["atmosphere"]       = landscapeMgr->getFlagAtmosphere() ? landscapeMgr->getAtmosphereModel() : "off";

		infoMap["topocentric_view"] = core->getUseTopocentricCoordinates();
		infoMap["nutation"]         = core->getUseNutation() ? "1" : "0";
		infoMap["parallax"]         = core->getUseParallax() ?  QString::number(core->getParallaxFactor(), 'f', 1) : "0";
		infoMap["aberration"]       = core->getUseAberration() ?  QString::number(core->getAberrationFactor(), 'f', 1) : "0";
		infoMap["DeltaT"]           = core->getDeltaT();
		infoMap["DeltaT_model"]     = core->getCurrentDeltaTAlgorithmKey();

		// Gridlines. For now, only the full grids
		infoMap["grid_azimuthal"] = propMgr->getStelPropertyValue("GridLinesMgr.azimuthalGridDisplayed").toBool();
		infoMap["grid_eqJNow"]    = propMgr->getStelPropertyValue("GridLinesMgr.equatorGridDisplayed").toBool();
		infoMap["grid_eqJ2000"]   = propMgr->getStelPropertyValue("GridLinesMgr.equatorJ2000GridDisplayed").toBool();
		infoMap["grid_eqFixed"]   = propMgr->getStelPropertyValue("GridLinesMgr.fixedEquatorGridDisplayed").toBool();
		infoMap["grid_eclJ2000"]  = propMgr->getStelPropertyValue("GridLinesMgr.eclipticJ2000GridDisplayed").toBool();
		infoMap["grid_eclJNow"]   = propMgr->getStelPropertyValue("GridLinesMgr.eclipticGridDisplayed").toBool();
		infoMap["grid_gal"]       = propMgr->getStelPropertyValue("GridLinesMgr.galacticGridDisplayed").toBool();
		infoMap["grid_supergal"]  = propMgr->getStelPropertyValue("GridLinesMgr.supergalacticGridDisplayed").toBool();
		// TBD: More Skyculture details?
		infoMap["SC_id"]          = propMgr->getStelPropertyValue("StelSkyCultureMgr.currentSkyCultureID").toString();

		// TBD: Ocular/Telescope details? This should first be prepared in the Oculars plugin.
		//#ifdef USE_STATIC_PLUGIN_OCULARS
		//if (propMgr->getStelPropertyValue("Oculars.enableOcular").toBool()){...}
		//exifData["Exif.Image.FNumber"]              = F_number;            // not meaningful, or maybe with Oculars.Telescope combo?
		//#endif
		// TBD: Other settings?

		// The full set of restorable StelProperties. A screenshot with these can be dropped onto the main window to restore the settings.
		infoMap["all_settings"] = propMgr->getPropertiesAsJson().toVariantMap();
		// What is not available as StelProperty: time, location, view, selection. The standard EXIF tags above have the same
		// for other programs, but rounded, and without e.g. planet or view orientation.
		infoMap["scene"] = getSceneAsJson(core).toVariantMap();

		// Convert the QVariantMap to a JSON String
		// Using QJsonDocument::Compact removes all whitespace/newlines to save EXIF space
		QByteArray jsonString = QJsonDocument(QJsonObject::fromVariantMap(infoMap)).toJson(QJsonDocument::Compact);
		// A single EXIF tag cannot exceed 64kB (and in a JPEG, all EXIF data must fit into one 64kB APP1 segment).
		// Exiv2 silently drops a larger UserComment, so better keep at least the short description.
		qDebug() << "JSON string size to store properties to EXIF:" << jsonString.size();
		constexpr int maxCommentSize = 56000;
		if (jsonString.size() > maxCommentSize)
		{
			qWarning() << "Settings are too large for EXIF (" << jsonString.size() << "bytes). Screenshot will not include all_settings.";
			infoMap.remove("all_settings");
			//infoMap.remove("scene");
			jsonString = QJsonDocument(QJsonObject::fromVariantMap(infoMap)).toJson(QJsonDocument::Compact);
		}
		exifData["Exif.Photo.UserComment"] = jsonString.toStdString();

		exifData["Exif.Image.ImageDescription"] = QString("%1 (%2: %3°)").arg(sel.length()>0 ?  sel[0]->getNameI18n() : qc_("Stellarium View", "Screenshot default title"),
										      qc_("FOV", "abbreviation"),
										      QString::number(fov, 'g', 3)).toStdString();

		// *************************************************************************
		// Add the metadata to the encoded image in memory.
		image->setExifData(exifData);
		image->setXmpData(xmpData);
		image->writeMetadata();

		auto& imageIo = image->io();
		const auto updatedSize = static_cast<qint64>(imageIo.size());
		const auto* updatedBytes = reinterpret_cast<const char*>(imageIo.mmap());
		if (updatedSize > 0 && updatedBytes)
			return output.write(updatedBytes, updatedSize) == updatedSize;
		qWarning() << "Cannot get updated screenshot data from Exiv2";
	}
	catch (const Exiv2::Error& e)
	{
		qWarning() << "Cannot add screenshot metadata:" << e.what();
	}
	return output.write(imageBytes) == imageBytes.size();
}

bool StelMainView::loadSettingsFromImage(const QString& filePath)
{
	// Read via QFile so that non-ASCII paths work on all platforms.
	QFile file(filePath);
	if (!file.open(QIODevice::ReadOnly))
	{
		qWarning() << "Cannot open" << filePath << "to read settings:" << file.errorString();
		return false;
	}
	const QByteArray imageBytes = file.readAll();
	file.close();
	if (imageBytes.isEmpty())
		return false;

	QByteArray comment;
	try
	{
		const auto* data = reinterpret_cast<const Exiv2::byte*>(imageBytes.constData());
#if EXIV2_TEST_VERSION(0, 28, 0)
		auto image = Exiv2::ImageFactory::open(data, static_cast<size_t>(imageBytes.size()));
#else
		auto image = Exiv2::ImageFactory::open(data, static_cast<long>(imageBytes.size()));
#endif
		image->readMetadata();
		const Exiv2::ExifData &exifData = image->exifData();
		const auto it = exifData.findKey(Exiv2::ExifKey("Exif.Photo.UserComment"));
		if (it == exifData.end())
		{
			qInfo() << "No settings found in" << filePath;
			return false;
		}
		// CommentValue::comment() strips the character set marker.
		const auto *commentValue = dynamic_cast<const Exiv2::CommentValue*>(&it->value());
		comment = QByteArray::fromStdString(commentValue ? commentValue->comment() : it->toString());
	}
	catch (const Exiv2::Error& e)
	{
		qWarning() << "Cannot read metadata from" << filePath << ":" << e.what();
		return false;
	}

	QJsonParseError parseError;
	const QJsonDocument doc = QJsonDocument::fromJson(comment, &parseError);
	if (parseError.error != QJsonParseError::NoError || !doc.isObject())
	{
		qInfo() << "No settings found in" << filePath << "(EXIF UserComment is not JSON)";
		return false;
	}
	const QJsonValue allSettings = doc.object().value("all_settings");
	if (!allSettings.isObject())
	{
		qInfo() << filePath << "does not contain a full set of settings. Nothing restored.";
		return false;
	}
	qInfo() << "Restoring settings from" << filePath;
	const int failed = StelApp::getInstance().getStelPropertyManager()->setPropertiesFromJson(allSettings.toObject());
	if (failed > 0)
		qWarning() << failed << "settings from" << filePath << "could not be restored. See messages above.";
	const QJsonValue scene = doc.object().value("scene");
	if (scene.isObject())
		restoreScene(scene.toObject());
	else
		qWarning() << filePath << "has settings, but no scene description. Time, location and view are left unchanged.";
	return true;
}

static QJsonArray vec3dToJson(const Vec3d& v)
{
	return QJsonArray({v[0], v[1], v[2]});
}

// Returns false if json is not an array of 3 numbers.
static bool vec3dFromJson(const QJsonValue& json, Vec3d& v)
{
	const QJsonArray arr = json.toArray();
	if (arr.size() != 3 || !arr.at(0).isDouble() || !arr.at(1).isDouble() || !arr.at(2).isDouble())
		return false;
	v.set(arr.at(0).toDouble(), arr.at(1).toDouble(), arr.at(2).toDouble());
	return true;
}

QJsonObject StelMainView::getSceneAsJson(StelCore *core)
{
	const StelMovementMgr *movMgr = core->getMovementMgr();
	QJsonObject scene;
	scene["jd"] = core->getJD();

	const StelLocation loc = core->getCurrentLocation();
	QJsonObject location;
	location["name"]      = loc.name;
	location["region"]    = loc.region;
	location["state"]     = loc.state;
	location["planet"]    = loc.planetName;
	location["latitude"]  = static_cast<double>(loc.getLatitude(true));
	location["longitude"] = static_cast<double>(loc.getLongitude(true));
	location["altitude"]  = loc.altitude;
	location["timezone"]  = loc.ianaTimeZone;
	location["role"]      = QString(loc.role);
	if (loc.lightPollutionLuminance.isValid())
		location["light_pollution_luminance"] = loc.lightPollutionLuminance.toDouble();
	scene["location"] = location;

	scene["projection"]      = core->getCurrentProjectionTypeKey();
	scene["viewport_offset"] = QJsonArray({core->getViewportHorizontalOffset(), core->getViewportVerticalOffset()});
	scene["mount_mode"]      = static_cast<int>(movMgr->getMountMode());
	scene["view_j2000"]      = vec3dToJson(movMgr->getViewDirectionJ2000());
	scene["up_j2000"]        = vec3dToJson(movMgr->getViewUpVectorJ2000());
	scene["fov"]             = movMgr->getCurrentFov();
	scene["tracking"]        = movMgr->getFlagTracking();

	const auto sel = StelApp::getInstance().getStelObjectMgr().getSelectedObject();
	if (!sel.isEmpty())
	{
		QJsonObject selected;
		selected["type"]  = sel[0]->getType();
		selected["id"]    = sel[0]->getID();
		selected["name"]  = sel[0]->getEnglishName();
		selected["j2000"] = vec3dToJson(sel[0]->getJ2000EquatorialPos(core)); // direction for a marker if the object is not available on restore
		scene["selected"] = selected;
	}
	return scene;
}

void StelMainView::restoreScene(const QJsonObject& scene)
{
	StelCore *core = StelApp::getInstance().getCore();
	StelMovementMgr *movMgr = core->getMovementMgr();
	StelObjectMgr *objMgr = &StelApp::getInstance().getStelObjectMgr();

	// 1. Location. Without transition, and keeping the landscape which has just been restored by the properties.
	const QJsonObject location = scene.value("location").toObject();
	if (location.value("latitude").isDouble() && location.value("longitude").isDouble() && location.value("planet").isString())
	{
		StelLocation loc = core->getCurrentLocation(); // keeps fields we do not store
		loc.name       = location.value("name").toString();
		loc.region     = location.value("region").toString();
		loc.state      = location.value("state").toString();
		loc.planetName = location.value("planet").toString();
		loc.setLatitude(static_cast<float>(location.value("latitude").toDouble()));
		loc.setLongitude(static_cast<float>(location.value("longitude").toDouble()));
		loc.altitude   = location.value("altitude").toInt();
		loc.ianaTimeZone = location.value("timezone").toString(loc.ianaTimeZone);
		const QString role = location.value("role").toString();
		loc.role       = role.isEmpty() ? QChar('X') : role.at(0);
		if (location.value("light_pollution_luminance").isDouble())
			loc.lightPollutionLuminance = location.value("light_pollution_luminance").toDouble();
		const LandscapeMgr *landscapeMgr = GETSTELMODULE(LandscapeMgr);
		core->moveObserverTo(loc, 0., 0., landscapeMgr ? landscapeMgr->getCurrentLandscapeID() : QString());
	}
	else
		qWarning() << "Scene has no valid location. Location left unchanged.";

	// 2. Time. Positions and transformation matrices must be current before we can set the view.
	if (scene.value("jd").isDouble())
		core->setJD(scene.value("jd").toDouble());
	else
		qWarning() << "Scene has no valid date. Time left unchanged.";
	core->update(0.);

	// 3. Projection and view
	if (scene.value("projection").isString())
		core->setCurrentProjectionTypeKey(scene.value("projection").toString());
	const QJsonArray offset = scene.value("viewport_offset").toArray();
	if (offset.size() == 2 && offset.at(0).isDouble() && offset.at(1).isDouble())
		core->setViewportOffset(offset.at(0).toDouble(), offset.at(1).toDouble());
	const int mountMode = scene.value("mount_mode").toInt(-1);
	if (mountMode >= StelMovementMgr::MountAltAzimuthal && mountMode <= StelMovementMgr::MountSupergalactic)
		movMgr->setMountMode(static_cast<StelMovementMgr::MountMode>(mountMode));
	movMgr->setFlagTracking(false); // else tracking of the old selection would override the view direction
	Vec3d view, up;
	if (vec3dFromJson(scene.value("view_j2000"), view))
	{
		if (vec3dFromJson(scene.value("up_j2000"), up))
			movMgr->setViewUpVectorJ2000(up);
		movMgr->setViewDirectionJ2000(view);
	}
	else
		qWarning() << "Scene has no valid view direction. View left unchanged.";
	if (scene.value("fov").isDouble())
		movMgr->zoomTo(scene.value("fov").toDouble(), 0.f);

	// 4. Selection
	const QJsonObject selected = scene.value("selected").toObject();
	if (selected.isEmpty())
	{
		objMgr->unSelect();
		return;
	}
	const QString type = selected.value("type").toString();
	const QString id   = selected.value("id").toString();
	const QString name = selected.value("name").toString();
	StelObjectP obj = objMgr->searchByID(type, id); // logs a warning if the module for this type is not loaded.
	bool found = obj && objMgr->setSelectedObject(obj);
	if (!found && !name.isEmpty())
		found = objMgr->findAndSelect(name, type) || objMgr->findAndSelect(name); // the latter also finds a marker from an earlier restore
	Vec3d pos;
	if (!found && vec3dFromJson(selected.value("j2000"), pos))
	{
		const QString markerName = name.isEmpty() ? id : name;
		qWarning() << "Selected object" << markerName << "of type" << type << "is not available. Placing a marker at its position.";
		CustomObjectMgr *customObjectMgr = GETSTELMODULE(CustomObjectMgr);
		if (customObjectMgr && !markerName.isEmpty())
		{
			customObjectMgr->addCustomObject(markerName, pos, true);
			found = objMgr->findAndSelect(markerName);
		}
	}
	if (found && scene.value("tracking").toBool())
		movMgr->setFlagTracking(true);
}

// QGraphicsView forwards drag&drop to the scene, where no item accepts drops. Handle it here without calling the base class.
static QString droppedImageFile(const QMimeData *mimeData)
{
	static const QStringList suffixes = {"png", "jpg", "jpeg", "tif", "tiff"};
	if (mimeData->hasUrls())
	{
		const auto urls = mimeData->urls();
		for (const QUrl &url : urls)
		{
			if (url.isLocalFile() && suffixes.contains(QFileInfo(url.toLocalFile()).suffix().toLower()))
				return url.toLocalFile();
		}
	}
	return QString();
}

void StelMainView::dragEnterEvent(QDragEnterEvent *event)
{
	if (!droppedImageFile(event->mimeData()).isEmpty())
		event->acceptProposedAction();
	else
		event->ignore();
}

void StelMainView::dragMoveEvent(QDragMoveEvent *event)
{
	if (!droppedImageFile(event->mimeData()).isEmpty())
		event->acceptProposedAction();
	else
		event->ignore();
}

void StelMainView::dropEvent(QDropEvent *event)
{
	const QString filePath = droppedImageFile(event->mimeData());
	if (filePath.isEmpty())
	{
		event->ignore();
		return;
	}
	event->acceptProposedAction();
	loadSettingsFromImage(filePath);
}
#endif

QPoint StelMainView::getMousePos() const
{
	return glWidget->mapFromGlobal(QCursor::pos());
}

QOpenGLContext* StelMainView::glContext() const
{
	return glWidget->context();
}

void StelMainView::glContextMakeCurrent()
{
	glWidget->makeCurrent();
}

void StelMainView::glContextDoneCurrent()
{
	glWidget->doneCurrent();
}

// Set the sky background color. Everything else than black creates a work of art!
void StelMainView::setSkyBackgroundColor(Vec3f color)
{
	rootItem->setSkyBackgroundColor(color);
	StelApp::getInstance().getSettings()->setValue("color/sky_background_color", color.toStr());
	emit skyBackgroundColorChanged(color);
}

// Get the sky background color. Everything else than black creates a work of art!
Vec3f StelMainView::getSkyBackgroundColor() const
{
	return rootItem->getSkyBackgroundColor();
}

QRectF StelMainView::setWindowSize(int width, int height)
{
	// Make sure to leave fullscreen if necessary.
	if (isFullScreen())
		setFullScreen(false);
	QRect geo=geometry();
	geo.setWidth(width);
	geo.setHeight(height);
	setGeometry(geo);

	return stelScene->sceneRect(); // retrieve what was finally available.
}

void StelMainView::bumpScreensaver()
{
#ifdef Q_OS_WIN
	EXECUTION_STATE state = SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
	if (state==NULL)
		qWarning() << "Cannot trigger screensaver inhibition";
#else
	qInfo() << "Screensaver deactivation not implemented on this operating system.";
#endif
}

// take action to inhibit screensaver when display is running in fullscreen mode
// private slot. Connect to fullScreenChanged(b)
void StelMainView::disableScreensaver(bool fullscreen)
{
	if (fullscreen)
	{
		//qInfo() << "Disabling screensaver while in fullscreen";
		screensaverInhibitorTimer = new QTimer(this);
		screensaverInhibitorTimer->setTimerType(Qt::VeryCoarseTimer);
		connect(screensaverInhibitorTimer, &QTimer::timeout, this, &StelMainView::bumpScreensaver);
		screensaverInhibitorTimer->start(30000); // Bump system every 30 seconds
	}
	else
	{
		//qInfo() << "Re-enabling screensaver while leaving fullscreen";
		if (screensaverInhibitorTimer)
		{
			screensaverInhibitorTimer->stop();
			delete screensaverInhibitorTimer;
			screensaverInhibitorTimer=nullptr;
#ifdef Q_OS_WIN
			EXECUTION_STATE state = SetThreadExecutionState(ES_CONTINUOUS);
			if (state==NULL)
				qWarning() << "Cannot disable screensaver inhibition";
#else
			qInfo() << "Screensaver reactivation not yet implemented on this platform.";
#endif
		}
	}
}

