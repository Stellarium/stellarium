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

#include "StelTexture.hpp"
#include "StelTextureMgr.hpp"
#include "StelApp.hpp"
#include "StelUtils.hpp"
#include "StelMainView.hpp"
#include "StelOpenGL.hpp"


#include <QImageReader>
#include <QSize>
#include <QDebug>
#include <QUrl>
#include <QImage>
#include <QNetworkReply>
#include <QtEndian>
#include <QFuture>
#include <QBuffer>
#include <QSettings>

#ifndef GL_TEXTURE_MAX_ANISOTROPY
# define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#endif
#ifndef GL_UNSIGNED_SHORT_5_6_5
# define GL_UNSIGNED_SHORT_5_6_5 0x8363
#endif
#ifndef GL_UNSIGNED_SHORT_4_4_4_4
# define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#endif
#ifndef GL_RGB5
# define GL_RGB5 0x8050
#endif
#ifndef GL_RGBA4
# define GL_RGBA4 0x8056
#endif

#if QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
# define Http2AllowedAttribute HTTP2AllowedAttribute
#endif

Q_LOGGING_CATEGORY(Tex,"stel.Texture", QtInfoMsg)

// Let's try to keep 120 FPS even if textures are loaded every frame
// (60 FPS if all the other computations take the same time per frame).
constexpr double MAX_LOAD_NANOSEC_PER_FRAME = 1e9 / 120;

QPointer<StelTextureMgr> StelTexture::textureMgr;
StelTexture::ReducedDepth StelTexture::reducedDepth = StelTexture::ReducedDepth::Off;

namespace
{
// 4x4 Bayer matrix for ordered dithering when reducing to 4-6 bits per channel
constexpr int bayer4[4][4] = {
	{ 0,  8,  2, 10},
	{12,  4, 14,  6},
	{ 3, 11,  1,  9},
	{15,  7, 13,  5}};

// Reduce an 8-bit value v to 0..maxOut. d (8..248) is the dither offset in 1/256 of an output step.
inline int quantize(int v, int maxOut, int d)
{
	return (v * maxOut + d) / 255;
}
}

StelTexture::ReducedDepth StelTexture::reducedDepthForThis() const
{
	if (!loadParams.allowReducedDepth)
		return ReducedDepth::Off;
	// In High Graphics Mode most textures use sRGB internal formats, which have no 16-bit variants,
	// and the linear ones are mostly data (normal maps, HiPS with linear colors) where 16 bits would hurt.
	if (StelMainView::getInstance().getGLInformation().isHighGraphicsMode)
		return ReducedDepth::Off;
	return reducedDepth;
}

StelTexture::StelTexture()
{
	// Note: we don't set gl to OpenGL functions here, because this
	// constructor may be called from another thread, which doesn't
	// have a GL context associated with it.
}

StelTexture::~StelTexture()
{
	// Don't try to access texture manager or OpenGL context if texture
	// manager has been deleted, because at this point we are shutting
	// down, and the OpenGL context may have also been deleted.
	if (!textureMgr) return;

	if (id != 0)
	{
		/// FS: make sure the correct GL context is bound!
		/// Causes #595 flicker in Night Mode with DSS/HiPS. Tentatively remove this.
		//StelApp::getInstance().ensureGLContextCurrent();

		if (gl->glIsTexture(id)==GL_FALSE)
		{
			GLenum err = gl->glGetError();
			qCWarning(Tex) << "StelTexture::~StelTexture() tried to delete invalid texture with ID="
				       << id << "Current GL ERROR status is" << err << "(" << StelOpenGL::getGLErrorText(err) << ")";
		}
		else
		{
			gl->glDeleteTextures(1, &id);
			textureMgr->glMemoryUsage -= glSize;
			textureMgr->idMap.remove(id);
			glSize = 0;
		}
#ifndef NDEBUG
		qCDebug(Tex) << "Deleted StelTexture" << id << ", total memory usage "
			     << textureMgr->glMemoryUsage / (1024.0 * 1024.0)<<"MB";
#endif
		id = 0;
	}
	else if (id)
	{
		qCWarning(Tex)<<"Cannot delete texture"<<id<<", no GL context";
	}
	if (networkReply)
	{
		networkReply->abort();
		//networkReply->deleteLater();
		delete networkReply;
		networkReply = Q_NULLPTR;
	}
	if (loader != Q_NULLPTR) {
		delete loader;
		loader = Q_NULLPTR;
	}
}

void StelTexture::wrapGLTexture(GLuint texId)
{
	gl = QOpenGLContext::currentContext()->functions();
	bool valid = gl->glIsTexture(texId);
	if(valid)
	{
		id = texId;
		//Note: there is no way to retrieve texture width/height on OpenGL ES
		//so the members will be wrong
		//also we can't estimate memory usage because of this
	}
	else
	{
		errorMessage="No valid OpenGL texture name";
		errorOccured=true;
	}
}

/*************************************************************************
 This method should be called if the texture loading failed for any reasons
 *************************************************************************/
void StelTexture::reportError(const QString& aerrorMessage)
{
	errorOccured = true;
	errorMessage = aerrorMessage;
	// Report failure of texture loading
	emit loadingProcessFinished(true);
}

StelTexture::GLData StelTexture::imageToGLData(const QImage &image, const int decimateBy, const ReducedDepth depth)
{
	GLData ret = GLData();
	if (image.isNull())
		return ret;
	ret.data = convertToGLFormat(image, ret.format, ret.type, decimateBy, ret.width, ret.height, depth);
	return ret;
}

/*************************************************************************
 Run in a loader thread (see StelTextureMgr::dispatchDecodes())
 *************************************************************************/
StelTexture::GLData StelTexture::loadFromPath(const QString &path, const int decimateBy, const ReducedDepth depth)
{
	try
	{
		QImageReader imgReader(path);
		QImage img = imgReader.read();
		if (img.isNull())
		{
			QImageReader::ImageReaderError error=imgReader.error();
			qCritical().noquote().nospace() << "Failed to read texture image "
			                                << path << ": " << imgReader.errorString();

			if (error==QImageReader::InvalidDataError)
				qCritical() << "This may also indicate an out-of-memory error.";
		}
		return imageToGLData(img, decimateBy, depth);
	}
	catch(std::bad_alloc& ex) //this catches out-of-memory errors from file conversion
	{
		qCritical()<<"Failed loading texture from"<<path<<"error:"<<ex.what();
		qCritical() << "Try higher value for config.ini:[astro]/nebula_texture_decimation";
		GLData ret;
		ret.loaderError = ex.what();
		return ret;
	}
	catch(std::exception& ex) //this catches other errors from file conversion
	{
		qCritical()<<"Failed loading texture from"<<path<<"error:"<<ex.what();
		GLData ret;
		ret.loaderError = ex.what();
		return ret;
	}
}

StelTexture::GLData StelTexture::loadFromData(const QByteArray& data, const QString& path, const int decimateBy, const ReducedDepth depth)
{
	try
	{
		auto data_ = data;
		QBuffer buf(&data_);
		QImageReader reader(&buf);
		const auto img = reader.read();
		if (img.isNull())
		{
			qCritical().noquote().nospace() << "Failed to read texture image "
			                                << path << ": " << reader.errorString();
		}
		return imageToGLData(img, decimateBy, depth);
	}
	catch(std::exception& ex)  //this catches out-of-memory errors from file conversion
	{
		qCritical()<<"Failed loading texture"<<ex.what();
		GLData ret;
		ret.loaderError = ex.what();
		return ret;
	}
}

/*************************************************************************
 Bind the texture so that it can be used for openGL drawing (calls glBindTexture)
 *************************************************************************/

bool StelTexture::bind(uint slot)
{
	if (id != 0)
	{
		// The texture is already fully loaded, just bind and return true;
		gl->glActiveTexture(GL_TEXTURE0 + slot);
		gl->glBindTexture(GL_TEXTURE_2D, id);
		return true;
	}
	if (errorOccured)
		return false;

	if(load())
	{
		// Take advantage of time given by the desired frame rate (which may be lower than maximum),
		// but don't give up too much if it's very high.
		const double maxTimeNS = std::max(1e9 / (2 * StelMainView::getInstance().getDesiredFps()),
		                                  MAX_LOAD_NANOSEC_PER_FRAME);
		// Within the time budget, textures that have been asked for more often go first,
		// whatever order they are drawn in.
		const bool budgetExceeded = textureMgr->getTotalLoadTimeTaken() > maxTimeNS;
		if(budgetExceeded || !textureMgr->uploadScheduler.isUploadTurn(*this))
		{
			textureMgr->uploadScheduler.defer(sharedFromThis(), budgetExceeded);
			countBindRequest();
			return false;
		}
		gl = QOpenGLContext::currentContext()->functions();
		// Finally load the data in the main thread.
		gl->glActiveTexture(GL_TEXTURE0 + slot);
		textureMgr->reportTextureLoadStart();
		glLoad(loader->result());
		delete loader;
		loader = Q_NULLPTR;
		textureMgr->reportTextureLoadEnd();
		textureMgr->uploadScheduler.uploadDone(this);
		if (id != 0)
		{
			// The texture is already fully loaded, just bind and return true;
			gl->glBindTexture(GL_TEXTURE_2D, id);
			return true;
		}
		if (errorOccured)
			return false;
	}
	countBindRequest();
	return false;
}

void StelTexture::countBindRequest()
{
	++bindRequestCount;
	if (textureMgr)
		lastBindRequestFrame.store(textureMgr->frameNumber, std::memory_order_relaxed);
}

void StelTexture::waitForLoaded()
{
	if(networkReply)
	{
		qCWarning(Tex) << "StelTexture::waitForLoaded called for a network-loaded texture"<<fullPath;
		Q_ASSERT(0);
	}
	if (textureMgr)
	{
		// Give the free loader threads to the queued jobs first: callers often wait for many textures in a row.
		textureMgr->dispatchDecodes();
		// If the decoding has not been started yet, do it right here.
		const auto job = textureMgr->takeDecodeJob(this);
		if (job)
		{
			glLoad(job());
			return;
		}
	}
	if(loader)
	{
		loader->waitForFinished();

		glLoad(loader->result());
		delete loader;
		loader = nullptr;
		// It may have been deferred by bind() before
		if (textureMgr)
			textureMgr->uploadScheduler.uploadDone(this);
	}
}

template <typename T, typename...FuncParams, typename...Args>
void StelTexture::startAsyncLoader(T (*functionPointer)(FuncParams...), Args&&...args)
{
	Q_ASSERT(loader==Q_NULLPTR);
	if (!textureMgr) return;
	// The manager starts the job when a loader thread is free, giving precedence
	// to the textures that are requested most often (see getBindRequestCount()).
	textureMgr->queueDecode(sharedFromThis(), std::bind(functionPointer, std::forward<Args>(args)...));
}

bool StelTexture::load()
{
	// The decoding is waiting for a free loader thread.
	if (decodeQueued)
		return false;
	// If the file is remote, start a network connection.
	if (loader == Q_NULLPTR && networkReply == Q_NULLPTR &&
			(fullPath.startsWith("http", Qt::CaseInsensitive) ||
			 fullPath.startsWith("file://", Qt::CaseInsensitive)))
	{
		QNetworkRequest req = QNetworkRequest(QUrl(fullPath));
		// Define that preference should be given to cached files (no etag checks)
		req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
		req.setAttribute(QNetworkRequest::Http2AllowedAttribute, loadParams.allowHttp2);
		req.setRawHeader("User-Agent", StelUtils::getUserAgentString().toLatin1());
		networkReply = StelApp::getInstance().getNetworkAccessManager()->get(req);
		connect(networkReply, &QNetworkReply::finished, this, &StelTexture::onNetworkReply);
		return false;
	}
	// The network connection is still running.
	if (networkReply != Q_NULLPTR)
		return false;
	// Not a remote file, start a loader from local file.
	if (loader == Q_NULLPTR)
	{
		startAsyncLoader(static_cast<GLData(*)(const QString&, const int, const ReducedDepth)>(loadFromPath),
		                 fullPath, loadParams.decimation, reducedDepthForThis());
		return false;
	}
	// Wait until the loader finish.
	return loader->isFinished();
}

void StelTexture::onNetworkReply()
{
	Q_ASSERT(loader == Q_NULLPTR);
	if (networkReply->error() == QNetworkReply::NoError && networkReply->bytesAvailable()>0)
	{
		QByteArray data = networkReply->readAll();
		if(data.isEmpty()) //prevent starting the loader when there is nothing to load
			reportError(QString("Empty result received for URL: %1").arg(networkReply->url().toString()));
		else
			startAsyncLoader(&StelTexture::loadFromData, data, fullPath, loadParams.decimation, reducedDepthForThis());
	}
	else
		reportError(networkReply->errorString());

	networkReply->deleteLater();
	networkReply = Q_NULLPTR;
}

/*************************************************************************
 Return the width and height of the texture in pixels
*************************************************************************/
bool StelTexture::getDimensions(int &awidth, int &aheight)
{
	if (width<0 || height<0)
	{
		// Try to get the size from the file without loading data
		QImageReader im(fullPath);
		if (!im.canRead())
		{
			return false;
		}
		QSize size = im.size();
		width = size.width();
		height = size.height();
	}
	awidth = width;
	aheight = height;
	return true;
}

QByteArray StelTexture::convertToGLFormat(QImage image, GLint& format, GLint& type, int decimate, int& width, int& height, ReducedDepth depth)
{
	QByteArray ret;
	const auto glInfo = StelMainView::getInstance().getGLInformation();
	width = std::min(image.width()/decimate, glInfo.maxTextureSize);
	height = std::min(image.height()/decimate, glInfo.maxTextureSize);

#ifndef NDEBUG
	if (decimate>1)
		qCDebug(Tex) << "decimated texture width: " << image.width() << "/" << decimate << "->" << width;
#endif
	if(width != image.width() || height != image.height())
	{
		if (decimate == 1 || width > glInfo.maxTextureSize || height > glInfo.maxTextureSize)
			qCWarning(Tex).nospace() << "Got a texture with too large dimensions: "
						 << image.width() << "x" << image.height()
						 << ", while maximum size is " << glInfo.maxTextureSize
						 << ". Shrinking to fit in the limit.";
		image = image.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	}

	if (glInfo.supportsLuminanceTextures && image.isGrayscale())
	{
		format = image.hasAlphaChannel() ? GL_LUMINANCE_ALPHA : GL_LUMINANCE;
	}
	else if (image.hasAlphaChannel())
	{
		format = GL_RGBA;
	}
	else
		format = GL_RGB;
	type = GL_UNSIGNED_BYTE;

	QImage tmp = image.convertToFormat(QImage::Format_ARGB32);

	// 16 bits per pixel: RGB565 for opaque images, optionally RGBA4444 for images with alpha
	const bool pack16 = (format == GL_RGB  && depth != ReducedDepth::Off) ||
	                    (format == GL_RGBA && depth == ReducedDepth::All);
	if (pack16)
	{
		type = format == GL_RGB ? GL_UNSIGNED_SHORT_5_6_5 : GL_UNSIGNED_SHORT_4_4_4_4;
		ret.resize(static_cast<qsizetype>(width) * height * 2);
		// GL reads these as unsigned shorts in native byte order
		quint16* out = reinterpret_cast<quint16*>(ret.data());
		for (int row = 0; row < height; ++row)
		{
			// the image should be flipped over y: the first row for GL is the last image row
			const QRgb* p = reinterpret_cast<const QRgb*>(tmp.constScanLine(height - 1 - row));
			const int* bayerRow = bayer4[row & 3];
			for (int x = 0; x < width; ++x)
			{
				const int d = bayerRow[x & 3] * 16 + 8;
				const QRgb c = p[x];
				if (format == GL_RGB)
					*out++ = static_cast<quint16>((quantize(qRed(c),   31, d) << 11) |
					                              (quantize(qGreen(c), 63, d) <<  5) |
					                               quantize(qBlue(c),  31, d));
				else // alpha is rounded, not dithered, to keep edges clean
					*out++ = static_cast<quint16>((quantize(qRed(c),   15, d) << 12) |
					                              (quantize(qGreen(c), 15, d) <<  8) |
					                              (quantize(qBlue(c),  15, d) <<  4) |
					                              ((qAlpha(c) * 15 + 127) / 255));
			}
		}
		return ret;
	}

	int bpp = format == GL_LUMINANCE_ALPHA ? 2 :
	          format == GL_LUMINANCE ? 1 :
	          format == GL_RGBA ? 4 :
	                          3;

	ret.reserve(static_cast<long>(width) * height * bpp);

	// convert data
	// we always use a tightly packed format, with 1-4 bpp
	// the image should be flipped over y, so read it backwards from the end
	for (int i = height - 1; i >= 0; --i)
	{
		uint *p = reinterpret_cast<uint *>( tmp.scanLine(i));
		for (int x = 0; x < width; ++x)
		{
			uint c = qToBigEndian(p[x]);
			const char* ptr = reinterpret_cast<const char*>(&c);
			switch (format)
			{
				case GL_RGBA:
					ret.append(ptr + 1, 3);
					ret.append(ptr, 1);
					break;
				case GL_RGB:
					ret.append(ptr + 1, 3);
					break;
				case GL_LUMINANCE:
					ret.append(ptr + 1, 1);
					break;
				case GL_LUMINANCE_ALPHA:
					ret.append(ptr + 1, 1);
					ret.append(ptr, 1);
					break;
				default:
					Q_ASSERT(false);
			}
		}
	}
	return ret;
}

bool StelTexture::glLoad(const GLData& data)
{
	// Don't try to access texture manager or OpenGL context if texture
	// manager has been deleted, because at this point we are shutting
	// down, and the OpenGL context may have also been deleted.
	if (!textureMgr) return false;

	if (data.data.isEmpty())
	{
		reportError(data.loaderError.isEmpty() ? "Unknown error" : data.loaderError);
		return false;
	}

	width = data.width;
	height = data.height;

	/// FS: make sure the correct GL context is bound!
	/// Causes #595 flicker in Night Mode with DSS/HiPS. Tentatively remove this.
	//StelApp::getInstance().ensureGLContextCurrent();
	gl = QOpenGLContext::currentContext()->functions();

	//check minimum texture size
	GLint maxSize;
	gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
	if(maxSize < width || maxSize < height)
	{
		reportError(QString("Texture size (%1/%2) is larger than GL_MAX_TEXTURE_SIZE (%3)!")
		                .arg(width).arg(height).arg(maxSize));
		return false;
	}

	gl->glGenTextures(1, &id);
	gl->glBindTexture(GL_TEXTURE_2D, id);
	gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, loadParams.filtering);
	gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, loadParams.filtering);

	//the conversion from QImage may result in tightly packed scanlines that are no longer 4-byte aligned!
	//--> we have to set the GL_UNPACK_ALIGNMENT accordingly

	//remember current alignment
	GLint oldalignment;
	gl->glGetIntegerv(GL_UNPACK_ALIGNMENT,&oldalignment);

	switch(data.format)
	{
		case GL_RGBA:
			//RGBA pixels are always in 4 byte aligned rows
			gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			alphaChannel = true;
			break;
		case GL_LUMINANCE_ALPHA:
			//these ones are at least always in 2 byte aligned rows, but may also be 4 aligned
			gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
			alphaChannel = true;
			break;
		default:
			//for the other cases, they may be on any alignment (depending on image width)
			gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
			alphaChannel = false;
	}

	// 16-bit packed pixels (see convertToGLFormat()) are in 2 byte aligned rows
	const bool packed16 = data.type == GL_UNSIGNED_SHORT_5_6_5 || data.type == GL_UNSIGNED_SHORT_4_4_4_4;
	if (packed16)
		gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

	//do pixel transfer

	GLenum format = data.format;
	GLenum internalFormat = data.format;
	if(StelMainView::getInstance().getGLInformation().isHighGraphicsMode &&
	   loadParams.colorSpace == ColorSpace::sRGB)
	{
		if(data.format == GL_RGB)
		{
			format = GL_RGB;
			internalFormat = GL_SRGB8;
		}
		else if(data.format == GL_RGBA)
		{
			format = GL_RGBA;
			internalFormat = GL_SRGB8_ALPHA8;
		}
		else
		{
			qCritical() << "Bad data format for sRGB color space:" << format;
			assert(!"sRGB data format must be either RGB or RGBA");
		}
		Q_ASSERT(!packed16); // reducedDepthForThis() never asks for 16 bits in High Graphics Mode
	}
	// GLES (2 and 3) derives the 16-bit storage from the unsized format and the type.
	// Desktop GL needs a sized internal format; the driver may still choose more bits.
	if (packed16 && !StelMainView::getInstance().getGLInformation().isGLES)
		internalFormat = data.format == GL_RGB ? GL_RGB5 : GL_RGBA4;
	StelOpenGL::checkGLErrors(__FILE__, __LINE__);
	gl->glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format,
	                 static_cast<GLenum>(data.type), data.data.constData());
	StelOpenGL::checkGLErrors(__FILE__, __LINE__);

	//for now, assume full sized 8 bit GL formats used internally
	glSize = static_cast<uint>(data.data.size());

	gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, loadParams.wrapMode);
	gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, loadParams.wrapMode);
	if (loadParams.generateMipmaps)
	{
		gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
		                    loadParams.filterMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST);

		const auto conf = StelApp::getInstance().getSettings();
		const GLint desiredAnisotropyLevel = conf->value("video/anisotropic_filtering", 16).toUInt();
		const auto maxAnisotropy = StelMainView::getInstance().getGLInformation().maxAnisotropy;
		if(maxAnisotropy > 0 && desiredAnisotropyLevel > 0)
		{
			const int anisotropy = std::min(maxAnisotropy, desiredAnisotropyLevel);
			gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, anisotropy);

			// Assuming maximum possible anisotropy, all mipmaps will require
			// 4× the size of base mip level. Generally anisotropy may be
			// lower, but we prefer to overestimate VRAM consumption than to
			// underestimate it.
			glSize *= 4;
		}
		else
		{
			glSize = glSize + glSize/3; //mipmaps require 1/3 more mem
		}

		StelOpenGL::checkGLErrors(__FILE__, __LINE__);
		if(internalFormat == GL_SRGB8 && StelMainView::getInstance().getGLInformation().isGLES)
		{
			// This format isn't color renderable in GLES, so we have to generate mipmaps manually.
			// For simplicity we ignore the fact that QImage::scaled does a gamma-incorrect resampling.
			QImage mip(reinterpret_cast<const uchar*>(data.data.constData()),
			           width, height, width * 3, QImage::Format_RGB888);
			auto mipWidth = mip.width(), mipHeight = mip.height();
			gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			for(int mipLevel = 1; mipWidth > 1 || mipHeight > 1; ++mipLevel)
			{
				mipWidth  = std::max(1, mipWidth / 2);
				mipHeight = std::max(1, mipHeight / 2);
				mip = mip.scaled(mipWidth, mipHeight, Qt::IgnoreAspectRatio,
				                 Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
				if(mip.isNull())
				{
					qCritical() << "Failed to resize image to generate mip level" << mipLevel
					            << "with dimensions" << mipWidth << "x" << mipHeight
					            << " - the texture will sample as black";
					break;
				}
				gl->glTexImage2D(GL_TEXTURE_2D, mipLevel, internalFormat, mipWidth, mipHeight, 0, format,
				                 static_cast<GLenum>(data.type), mip.constBits());
				StelOpenGL::checkGLErrors(__FILE__, __LINE__);
			}
		}
		else
		{
			gl->glGenerateMipmap(GL_TEXTURE_2D);
			StelOpenGL::checkGLErrors(__FILE__, __LINE__);
		}
	}

	//restore old value
	gl->glPixelStorei(GL_UNPACK_ALIGNMENT, oldalignment);

	//register ID with textureMgr and increment size
	textureMgr->glMemoryUsage += glSize;
	textureMgr->idMap.insert(id,sharedFromThis());

#ifndef NDEBUG
	qCDebug(Tex) << "StelTexture" << id << "of size" << width << u8"×" << height
		     << "uploaded, total memory usage "
		     << textureMgr->glMemoryUsage / (1024.0 * 1024.0) << "MB";
#endif

	// Report success of texture loading
	emit loadingProcessFinished(false);
	return true;
}

// Actually load the texture to openGL memory
bool StelTexture::glLoad(const QImage& image)
{
	return glLoad(imageToGLData(image, loadParams.decimation, reducedDepthForThis()));
}
