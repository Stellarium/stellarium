/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "StelCore.hpp"

#include <QOffscreenSurface>
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QtTest>

class TestStelAberrationShader : public QObject
{
	Q_OBJECT
private slots:
	void inverseMatchesForward();
};

void TestStelAberrationShader::inverseMatchesForward()
{
	QOpenGLContext context;
	if (!context.create())
		QSKIP("OpenGL context unavailable");
	QOffscreenSurface surface;
	surface.setFormat(context.format());
	surface.create();
	if (!surface.isValid() || !context.makeCurrent(&surface))
		QSKIP("Offscreen OpenGL surface unavailable");

	QOpenGLShaderProgram program;
	QVERIFY2(program.addShaderFromSourceCode(QOpenGLShader::Vertex,
		"attribute vec2 vertex; void main() { gl_Position = vec4(vertex, 0., 1.); }"),
		qPrintable(program.log()));
	const QByteArray fragment = StelCore::getAberrationShader() + R"(
uniform vec3 testView;
void main()
{
	vec3 source;
	if (applyAberrationToViewDir(normalize(testView), source))
		gl_FragColor = vec4(source * 0.5 + 0.5, 1.);
	else
		gl_FragColor = vec4(0.);
}
)";
	QVERIFY2(program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragment), qPrintable(program.log()));
	program.bindAttributeLocation("vertex", 0);
	QVERIFY2(program.link(), qPrintable(program.log()));
	QVERIFY(program.bind());

	QOpenGLFramebufferObject framebuffer(1, 1);
	QVERIFY(framebuffer.isValid());
	QVERIFY(framebuffer.bind());
	QOpenGLFunctions* gl = context.functions();
	gl->glViewport(0, 0, 1, 1);
	const GLfloat vertices[] = {-1.f, -1.f, 3.f, -1.f, -1.f, 3.f};
	QOpenGLBuffer buffer;
	QVERIFY(buffer.create());
	QVERIFY(buffer.bind());
	buffer.allocate(vertices, sizeof(vertices));
	program.enableAttributeArray(0);
	program.setAttributeBuffer(0, GL_FLOAT, 0, 2);

	const QVector<QVector3D> sources{QVector3D(0.f, 1.f, 0.f),
	                                QVector3D(-0.8f, 0.6f, 0.f)};
	for (const QVector3D& source : sources)
	{
		for (const float speed : {0.f, 0.0001f, 0.5f, 0.95f, 0.999f})
		{
			const QVector3D velocity(speed, 0.f, 0.f);
			const QVector3D apparent = (source + velocity).normalized();
			program.setUniformValue("STELCORE_currentPlanetBarycentricEclipticVelocity", velocity);
			program.setUniformValue("testView", apparent);
			gl->glDrawArrays(GL_TRIANGLES, 0, 3);
			unsigned char pixel[4];
			gl->glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
			QVERIFY(pixel[3] > 250);
			for (int i=0; i<3; ++i)
				QVERIFY(qAbs(int(pixel[i])-qRound((source[i]*0.5f+0.5f)*255.f)) <= 2);
		}
	}

	program.setUniformValue("STELCORE_currentPlanetBarycentricEclipticVelocity", QVector3D(1.2f, 0.f, 0.f));
	program.setUniformValue("testView", QVector3D(1.2f, 1.f, 0.f).normalized());
	gl->glDrawArrays(GL_TRIANGLES, 0, 3);
	unsigned char pixel[4];
	gl->glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
	QVERIFY(pixel[3] > 250);
	QVERIFY(qAbs(int(pixel[0])-128) <= 2);
	QVERIFY(pixel[1] > 253);
	for (const QVector3D& view : {QVector3D(0.f, 1.f, 0.f), QVector3D(-1.f, 0.f, 0.f)})
	{
		program.setUniformValue("testView", view);
		gl->glDrawArrays(GL_TRIANGLES, 0, 3);
		gl->glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
		QCOMPARE(pixel[3], static_cast<unsigned char>(0));
	}
}

int main(int argc, char** argv)
{
#if defined(Q_OS_LINUX)
	if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY")
	    && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
		qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
	QGuiApplication app(argc, argv);
	TestStelAberrationShader test;
	return QTest::qExec(&test, argc, argv);
}
#include "testStelAberrationShader.moc"
