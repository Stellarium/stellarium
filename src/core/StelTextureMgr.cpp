/*
 * Stellarium
 * Copyright (C) 2006 Fabien Chereau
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

#include "Dithering.hpp"
#include "StelMainView.hpp"
#include "StelOpenGL.hpp"
#include "StelTextureMgr.hpp"

#include <QFileInfo>
#include <QThread>
#include <cstdlib>
#include <utility>
#include <QOpenGLContext>
#include <QThreadPool>
#include <QCoreApplication>
#include <QGlobalStatic>
#include <QtConcurrent>

namespace
{
// Stellarium has a single texture manager. Workers can outlive its last frame.
struct DeletionQueue
{
	QMutex mutex;
	QVector<GLuint> ids;
	unsigned int bytes = 0;
};
Q_GLOBAL_STATIC(DeletionQueue, deletionQueue)
}

StelTextureMgr::StelTextureMgr(QObject *parent)
	: QObject(parent), glMemoryUsage(0), loaderThreadPool(new QThreadPool(this))
	, decodesInFlight(std::make_shared<std::atomic<int>>(0))
{
#ifdef Q_PROCESSOR_X86_64
	loaderThreadPool->setMaxThreadCount(QThread::idealThreadCount());
#else
	//on other archs, for now ensure that just 1 texture is at once in background
	//otherwise, for large textures loaded in parallel (some scenery3d scenes), the risk of an out-of-memory error is greater on 32bit systems
	loaderThreadPool->setMaxThreadCount(1);
#endif

	QOpenGLContext* ctx = QOpenGLContext::currentContext();
	ctx->functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
	if (maxTexSize<8192)
		qCDebug(Tex) << "Max texture size:" << maxTexSize;
	StelTexture::textureMgr = this;

	connect(&StelMainView::getInstance(), &StelMainView::frameFinished, this, &StelTextureMgr::onFrameFinished);
}

StelTextureMgr::~StelTextureMgr()
{
	// There will be no more frames. Events processed during shutdown may have changed the current context.
	StelMainView::getInstance().glContextMakeCurrent();
	deletePendingTextures();
}

StelTextureSP StelTextureMgr::createTexture(const QString& afilename, const StelTexture::Params& params)
{
	QFileInfo file(afilename);
	QString canPath;

	if(!file.exists())
	{
		canPath="<fuchsia>"; // code name for "utterly broken texture"
		qCWarning(Tex)<<"Texture"<<afilename<<"does not exist. Replacing by Fuchsia color.";
	}
	else
		canPath = file.canonicalFilePath();
	//lock it for thread safety
	QMutexLocker locker(&mutex);

	//try to find out if the tex is already loaded
	StelTextureSP cache = lookupCache(canPath);
	if(!cache.isNull()) return cache;

	StelTextureSP tex = StelTextureSP(new StelTexture);
	tex->fullPath = canPath;

	QImage image(tex->fullPath);
	if (image.isNull())
	{
		static const char * const fuchsia_xpm[] = {
		"4 4 1 1",      // <width/columns> <height/rows> <colors> <chars per pixel>
		"a c #ff00ff", 	// <Colors: just 1 color, Fuchsia Magenta
		"aaaa",         // <4 rows of 4 Pixels>
		"aaaa",
		"aaaa",
		"aaaa"
		};

		image=QImage(fuchsia_xpm);
		if (image.isNull())
			qCWarning(Tex) << "Loading Fuchsia replacement failed.";
	}

	if ((image.width()<16) && (image.height()<16))
	{
		qCWarning(Tex) << "Undersize texture image" << tex->fullPath << "needs rescaling to 16x16 ...";
		image=image.scaled(qMax(image.width(), 16), qMax(image.height(), 16), Qt::IgnoreAspectRatio, Qt::FastTransformation);
	}

	// Try to use a texture image even if of excessive size.
	if ((image.width()>maxTexSize) || (image.height()>maxTexSize))
	{
		qCWarning(Tex) << "Oversize texture image" << tex->fullPath << "needs rescaling to" << qMin(image.width(), maxTexSize) << "x" << qMin(image.height(), maxTexSize) << "...";
		image=image.scaled(qMin(image.width(), maxTexSize), qMin(image.height(), maxTexSize), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	}

	tex->loadParams = params;
	if (tex->glLoad(image))
	{
		textureCache.insert(canPath,tex);
		return tex;
	}
	else
	{
		// glLoad failed. Maybe out of memory? Try a tiny replacement file:
		static const char * const chess_xpm[] = {
		"8 8 2 1",      // <width/columns> <height/rows> <colors> <chars per pixel>
		"* c #ffffff", 	// <2 Colors>
		". c #000000",
		"*.*.*.*.",     // <8 rows of 8 Pixels>
		".*.*.*.*",
		"*.*.*.*.",
		".*.*.*.*",
		"*.*.*.*.",
		".*.*.*.*",
		"*.*.*.*.",
		".*.*.*.*"
		};
		image=QImage(chess_xpm);
		qCWarning(Tex) << "Unclear error: " << tex->getErrorMessage();

		if (tex->glLoad(image))
		{
			qCWarning(Tex) << "Now using checkerboard texture instead of " << tex->fullPath;
			textureCache.insert(canPath,tex);
			return tex;
		}
		else
		{
			qCWarning(Tex) << "Cannot load any texture for" << tex->fullPath << ":" << tex->getErrorMessage();
			return StelTextureSP();
		}
	}
}


StelTextureSP StelTextureMgr::createTextureThread(const QString& url, const StelTexture::Params& params, bool lazyLoading)
{
	if (url.isEmpty())
		return StelTextureSP();

	QString canPath = url;
	if(!url.startsWith("http", Qt::CaseInsensitive) && !url.startsWith("file://", Qt::CaseInsensitive))
	{
		QFileInfo info(url);
		canPath = info.canonicalFilePath();
	}

	if(canPath.isEmpty()) //file does not exist
	{
		qCWarning(Tex)<<"Texture"<<url<<"does not exist";
		return StelTextureSP();
	}

	//lock it for thread safety
	QMutexLocker locker(&mutex);

	//try to find out if the tex is already loaded
	StelTextureSP cache = lookupCache(canPath);
	if(!cache.isNull()) return cache;

	StelTextureSP tex = StelTextureSP(new StelTexture);
	tex->loadParams = params;
	tex->fullPath = canPath;
	if (!lazyLoading)
	{
		//use load() instead of bind() to prevent potential - if very unlikely - OpenGL errors
		//because GL must be called in the main thread
		tex->load();
	}
	textureCache.insert(canPath,tex);
	return tex;
}

void StelTextureMgr::registerTexture(const StelTextureSP& texture)
{
	glMemoryUsage += texture->glSize;
	idMap.insert(texture->id, texture);
}

void StelTextureMgr::deleteTexture(GLuint id, unsigned int bytes)
{
	// Static texture owners can outlive Qt's thread-local context storage.
	auto* queue = deletionQueue();
	if (!queue) return;

	// Synchronous loads can release many large textures before the next frame, so try to delete the texture immediately.
	// This is only possible if we have the correct current OpenGL context (which also implies that we're on the GUI thread).
	auto* context = QOpenGLContext::currentContext();
	if (context && context == StelOpenGL::mainContext)
	{
		if (auto* mgr = StelTexture::textureMgr.data())
			mgr->deleteTexturesNow(context->functions(), 1, &id, bytes);
		return;
	}

	QMutexLocker locker(&queue->mutex);
	queue->ids.append(id);
	queue->bytes += bytes;
}

void StelTextureMgr::deleteTexturesNow(QOpenGLFunctions* gl, GLsizei count, const GLuint* ids, unsigned int bytes)
{
	glMemoryUsage -= bytes;
	for (GLsizei i = 0; i < count; ++i)
		idMap.remove(ids[i]);
	gl->glDeleteTextures(count, ids);
}

QVector<GLuint> StelTextureMgr::takePendingTextures(unsigned int& bytes)
{
	QMutexLocker locker(&deletionQueue->mutex);
	QVector<GLuint> ids;
	ids.swap(deletionQueue->ids);
	bytes = std::exchange(deletionQueue->bytes, 0u);
	return ids;
}

void StelTextureMgr::deletePendingTextures()
{
	auto* context = QOpenGLContext::currentContext();
	const bool mainContextCurrent = context && context == StelOpenGL::mainContext;
	Q_ASSERT(mainContextCurrent);
	if (!mainContextCurrent)
		return;

	unsigned int bytes;
	const auto ids = takePendingTextures(bytes);
	if (!ids.isEmpty())
		deleteTexturesNow(context->functions(), static_cast<GLsizei>(ids.size()), ids.constData(), bytes);
}

void StelTextureMgr::onFrameFinished()
{
	deletePendingTextures();
	totalLoadTimeTaken = 0;
	uploadScheduler.frameFinished();
	++frameNumber;
}

void StelTextureMgr::queueDecode(const StelTextureSP& tex, std::function<StelTexture::GLData()>&& job)
{
	{
		QMutexLocker locker(&decodeMutex);
		tex->decodeJob = std::move(job);
		tex->decodeQueued = true;
		decodeQueue.push(tex);
	}
	dispatchDecodes();
}

void StelTextureMgr::dispatchDecodes()
{
	if (QThread::currentThread() != thread())
	{
		QMetaObject::invokeMethod(this, &StelTextureMgr::dispatchDecodes, Qt::QueuedConnection);
		return;
	}

	QMutexLocker locker(&decodeMutex);
	while (*decodesInFlight < loaderThreadPool->maxThreadCount())
	{
		const StelTextureSP tex = decodeQueue.takeNext();
		if (!tex)
			break;
		if (!tex->decodeJob)
			continue; // already done by StelTexture::waitForLoaded()

		auto job = std::move(tex->decodeJob);
		tex->decodeJob = nullptr;
		++*decodesInFlight;
		const auto inFlight = decodesInFlight;
		tex->loader = new QFuture<StelTexture::GLData>(QtConcurrent::run(loaderThreadPool, [job, inFlight]()
		{
			StelTexture::GLData data = job();
			--*inFlight;
			// Start the next queued job without waiting for the next frame
			QMetaObject::invokeMethod(QCoreApplication::instance(), []()
			{
				if (StelTexture::textureMgr)
					StelTexture::textureMgr->dispatchDecodes();
			}, Qt::QueuedConnection);
			return data;
		}));
		tex->decodeQueued = false;
	}
}

std::function<StelTexture::GLData()> StelTextureMgr::takeDecodeJob(StelTexture* tex)
{
	QMutexLocker locker(&decodeMutex);
	auto job = std::move(tex->decodeJob);
	tex->decodeJob = nullptr;
	if (tex->decodeQueued)
	{
		tex->decodeQueued = false;
		decodeQueue.remove(tex);
	}
	return job;
}

void StelTextureMgr::reportTextureLoadStart()
{
	textureLoadTimer.start();
}

void StelTextureMgr::reportTextureLoadEnd()
{
	totalLoadTimeTaken += textureLoadTimer.nsecsElapsed();
}

//! Create a texture from a QImage.
StelTextureSP StelTextureMgr::createTexture(const QImage &image, const StelTexture::Params& params)
{
	StelTextureSP tex = StelTextureSP(new StelTexture);
	tex->loadParams = params;
	bool r = tex->glLoad(image);
	Q_ASSERT(r);
	return tex;
}

StelTextureSP StelTextureMgr::wrapperForGLTexture(GLuint texId)
{
	// An expired entry means the name is awaiting deletion. Do not wrap it again.
	const auto it = idMap.constFind(texId);
	if (it != idMap.constEnd())
		return it->toStrongRef();

	//no existing tex with this ID found, create a new wrapper
	StelTextureSP newTex(new StelTexture);
	newTex->wrapGLTexture(texId);
	if(!newTex->errorOccured)
	{
		registerTexture(newTex);
		return newTex;
	}
	else
	{
		//error while wrapping
		qCWarning(Tex)<<newTex->getErrorMessage();
		return StelTextureSP();
	}
}

StelTextureSP StelTextureMgr::getDitheringTexture(const int samplerToBindTo)
{
	if(ditheringTexture)
	{
		ditheringTexture->bind(samplerToBindTo);
		return ditheringTexture;
	}

	QOpenGLFunctions& gl = *QOpenGLContext::currentContext()->functions();
	gl.glActiveTexture(GL_TEXTURE0 + samplerToBindTo);

	const auto texId = ForTextureMgr::makeDitherPatternTexture(gl);

	ditheringTexture = wrapperForGLTexture(texId);
	return ditheringTexture;
}

StelTextureSP StelTextureMgr::lookupCache(const QString &file)
{
	auto it = textureCache.find(file);
	if(it!=textureCache.end())
	{
		//find out if it is valid
		StelTextureSP ref = it->toStrongRef();
		if(ref)
		{
			return ref; //valid texture!
		}
		else
		{
			//remove the cache entry
			it=textureCache.erase(it);
		}
	}
	return StelTextureSP();
}
