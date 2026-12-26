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

#ifndef STELTEXTURE_HPP
#define STELTEXTURE_HPP

#include <QOpenGLFunctions>
#include <QSharedPointer>
#include <QPointer>
#include <QObject>
#include <QImage>
#include <QLoggingCategory>

#include <atomic>
#include <functional>

class QFile;
class StelTextureMgr;
class QNetworkReply;
template <class T> class QFuture;

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

Q_DECLARE_LOGGING_CATEGORY(Tex)

//! @class StelTexture
//! Base texture class. For creating an instance, use StelTextureMgr::createTexture() and StelTextureMgr::createTextureThread()
//! @sa StelTextureSP
class StelTexture: public QObject, public QEnableSharedFromThis<StelTexture>
{
	Q_OBJECT

public:
	enum class ColorSpace
	{
		sRGB,
		LinearSRGB,
	};
	//! Contains the parameters defining how a texture is created.
	struct Params
	{
		constexpr Params() {} // disable aggregate initialization

		constexpr Params& enableMipmapGen() { generateMipmaps = true; return *this; }
		constexpr Params& enableMipmapFilter() { filterMipmaps = true; return *this; }
		constexpr Params& setFiltering(GLint newFiltering) { filtering = newFiltering; return *this; }
		constexpr Params& setWrapMode(GLint newWrapMode) { wrapMode = newWrapMode; return *this; }
		constexpr Params& setDecimation(int newDecim) { decimation = newDecim; return *this; }
		constexpr Params& disallowHttp2() { allowHttp2 = false; return *this; }
		constexpr Params& useLinearSRGB() { colorSpace = ColorSpace::LinearSRGB; return *this; }
		constexpr Params& keepFullColorDepth() { allowReducedDepth = false; return *this; }

		//! Define if mipmaps must be created.
		bool generateMipmaps = false;
		//! If true, mipmapped textures are filtered with GL_LINEAR_MIPMAP_LINEAR instead
		//! of GL_LINEAR_MIPMAP_NEAREST (i.e. enabling "trilinear" filtering)
		bool filterMipmaps = false;
		//! Define the scaling filter to use. Must be one of GL_NEAREST or GL_LINEAR
		GLint filtering = GL_LINEAR;
		//! Define the wrapping mode to use. Must be one of GL_CLAMP_TO_EDGE, or GL_REPEAT.
		GLint wrapMode = GL_CLAMP_TO_EDGE;
		//! Allow a reduction of the size of the texture image (useful for very limited hardware)
		//! The image size will be divided by this factor (e.g. 2, 3, 4, ...)
		int decimation = 1;
		//! If set to ColorSpace::sRGB, the texture samples will automatically convert
		//! the values sampled to linear color. This is intended only for high graphics mode,
		//! it must be set to LinearSRGB in legacy mode.
		ColorSpace colorSpace = ColorSpace::sRGB;
		//! Allow the use of HTTP/2 when loading this texture. If set to \p false, HTTP/1.1 will
		//! be used by Qt, limiting maximum concurrency of downloads to 6 and avoiding HTTP 420
		//! error when we abort many downloads at once. The error is due to CVE-2023-44487, but
		//! our use case is when a HiPS is downloading many tiles that then go out of the
		//! viewport before the download is completed.
		bool allowHttp2 = true;
		//! If false, this texture keeps 8 bits per channel even when config.ini [video]/reduced_color_depth
		//! asks for 16-bit textures. Use this for data textures (normal maps, lookup tables) and for
		//! images with smooth gradients where banding would show.
		bool allowReducedDepth = true;
	};

	//! Destructor
	virtual ~StelTexture();

	//! Bind the texture so that it can be used for openGL drawing (calls glBindTexture).
	//! If the texture is lazyly loaded, this starts the loading and return false immediately.
	//! @return true if the binding successfully occurred, false if the texture is not yet loaded.
	bool bind(uint slot=0);

	//! Releases the currently bound texture without testing if it is currently bound,
	//! i.e. it simply calls glBindTexture(GL_TEXTURE_2D, 0)
	inline void release() const { gl->glBindTexture(GL_TEXTURE_2D, 0 ); }

	//! Waits until the texture data is ready for usage (i.e. bind will return true after this).
	//! Do not use this for potentially network loaded textures.
	void waitForLoaded();

	//! Return whether the texture can be binded, i.e. it is fully loaded
	bool canBind() const {return id!=0;}

	//! Return the width and height of the texture in pixels
	bool getDimensions(int &width, int &height);

	//! Returns whether the texture has an alpha channel (GL_RGBA or GL_LUMINANCE_ALPHA format)
	//! This only returns valid information after the texture is fully loaded.
	bool hasAlphaChannel() const { return alphaChannel ; }

	//! Get the error message which caused the texture loading to fail
	//! @return the human friendly error message or empty string if no errors occurred
	const QString& getErrorMessage() const {return errorMessage;}

	//! Returns true if a loading error occurred
	bool hasError() const { return errorOccured; }

	//! Return the full path to the image file.
	//! If the texture was downloaded from a remote location, this function return the full URL.
	const QString& getFullPath() const {return fullPath;}

	//! Return whether the image is currently being loaded, including while it waits for a free loader thread
	bool isLoading() const {return (loader || networkReply || decodeQueued) && !canBind();}

	//! Return texture memory size
	unsigned int getGlSize() const {return glSize;}

	//! Return how many times bind() has returned false because the texture was not loaded yet.
	//! Textures that are in view are bound every frame, so this grows fastest for them.
	//! StelTextureMgr decodes and uploads textures with the highest count first.
	unsigned getBindRequestCount() const { return bindRequestCount.load(std::memory_order_relaxed); }

	//! Return the number of the frame (counted by StelTextureMgr) of the last call to bind() counted by
	//! getBindRequestCount(), or 0 if there was none. StelTextureMgr gives precedence to the textures asked
	//! for lately: those that were asked for often but have left the view do not delay the others.
	quint64 getLastBindRequestFrame() const { return lastBindRequestFrame.load(std::memory_order_relaxed); }

signals:
	//! Emitted when the texture is ready to be bind(), i.e. when downloaded, imageLoading and	glLoading is over
	//! or when an error occurred and the texture will never be available
	//! In case of error, you can query what the problem was by calling getErrorMessage()
	//! @param error is equal to true if an error occurred while loading the texture
	void loadingProcessFinished(bool error);

private slots:
	void onNetworkReply();

private:
	friend class StelTextureMgr;
	friend class TestStelTextureLoadQueue;
	friend class TestStelSkyImageTile;

	//! Which textures are stored with 16 bits per pixel to save memory.
	//! Off: none. Opaque: RGB textures as RGB565. All: also RGBA textures as RGBA4444.
	//! Luminance textures are never changed.
	enum class ReducedDepth { Off = 0, Opaque = 1, All = 2 };
	//! Global setting, set once by StelTextureMgr from config.ini [video]/reduced_color_depth
	//! before any texture is loaded. Only read afterwards, also by the loader threads.
	static ReducedDepth reducedDepth;
	//! The setting to use for this texture: Off in High Graphics Mode (there are no 16-bit sRGB formats)
	//! and when the texture parameters forbid it, otherwise the global setting.
	ReducedDepth reducedDepthForThis() const;

	//! structure returned by the loader threads, containing all the
	//! data and information to create the OpenGL texture.
	struct GLData
	{
		QString loaderError; //! can contain an error message if data is null
		QByteArray data;
		int width = 0;
		int height = 0;
		GLint format = 0;
		GLint type = 0;
	};
	//! Those static methods can be called by QtConcurrent::run
	//! @param decimateBy: On limited platforms we must be able to reduce texture sizes. Divide
	//! texture size in both dimensions by this number.
	//! @param depth: store RGB(A) data with 16 bits per pixel (see ReducedDepth)
	static GLData imageToGLData(const QImage    &image, const int decimateBy, const ReducedDepth depth = ReducedDepth::Off);
	static GLData loadFromPath( const QString    &path, const int decimateBy, const ReducedDepth depth = ReducedDepth::Off);
	static GLData loadFromData( const QByteArray &data, const QString& path, const int decimateBy, const ReducedDepth depth = ReducedDepth::Off);

	//! Private constructor
	StelTexture();

	//! Wrap an existing GL texture with this object
	void wrapGLTexture(GLuint texId);

	//! Convert a QImage into OpenGL compatible format.
	//! The texture will be at most as large as GL_MAX_TEXTURE_SIZE
	//! @param decimate divide image size by this factor: reduce texture sizes to conserve
	//! texture memory (required on e.g. Raspberry Pi 3).
	//! @param depth if not Off, RGB data is packed as GL_UNSIGNED_SHORT_5_6_5 and (with All) RGBA data as
	//! GL_UNSIGNED_SHORT_4_4_4_4, with ordered dithering. @p type tells which packing was used.
	static QByteArray convertToGLFormat(QImage image, GLint& format, GLint& type, int decimate, int& width, int& height,
	                                    ReducedDepth depth = ReducedDepth::Off);

	//! This method should be called if the texture loading failed for any reasons
	//! @param errorMessage the human friendly error message
	void reportError(const QString& errorMessage);

	//! Load the texture already in the RAM to the openGL memory
	//! This function uses openGL routines and must be called in the main thread
	//! @return false if an error occurred
	bool glLoad(const QImage& image);
	//! Same as glLoad(QImage), but with an image already in OpenGl format
	bool glLoad(const GLData& data);

	//! Starts the loading process if it has not already started.
	//! Returns true if the data was loaded, false if not yet ready.
	bool load();

	template <typename T, typename...FuncParams, typename...Args>
	void startAsyncLoader(T (*functionPointer)(FuncParams...), Args&&...args);

	//! The parent texture manager
	static QPointer<StelTextureMgr> textureMgr;

	QOpenGLFunctions* gl = nullptr;
	Params loadParams;

	//! Used to handle the connection for remote textures.
	QNetworkReply *networkReply = nullptr;

	//! The loader object
	QFuture<GLData>* loader = nullptr;

	//! The URL where to download the file
	QString fullPath;

	//! True when something when wrong in the loading process
	bool errorOccured = false;

	//! True if this texture contains an alpha channel
	bool alphaChannel = false;

	//! Human friendly error message if loading failed
	QString errorMessage;

	//! OpenGL id
	GLuint id = 0;

	GLsizei width = -1;	//! Texture image width
	GLsizei height = -1;	//! Texture image height

	//! Size in GL memory
	unsigned int glSize = 0;

	//! Number of calls to bind() that returned false while the texture was still loading.
	std::atomic<unsigned> bindRequestCount{0};
	//! Frame of the last of these calls (see getLastBindRequestFrame())
	std::atomic<quint64> lastBindRequestFrame{0};
	//! Count a call to bind() that returns false while the texture is still loading.
	void countBindRequest();

	//! Decoding job waiting in the StelTextureMgr queue for a free loader thread.
	//! Only accessed with StelTextureMgr::decodeMutex locked.
	std::function<GLData()> decodeJob;
	//! True while decodeJob is waiting in the queue.
	std::atomic<bool> decodeQueued{false};
};


#endif // STELTEXTURE_HPP
