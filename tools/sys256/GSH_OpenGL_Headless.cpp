// SPDX-License-Identifier: GPL-3.0-or-later
// Zen1 code; links Play! (BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip Desjardins).
#include "GSH_OpenGL_Headless.h"
#include <cstdio>
#include <stdexcept>
#include <vector>

CGSH_OpenGL_Headless::CGSH_OpenGL_Headless(int width, int height, std::string dumpPrefix, int dumpEvery)
    : m_width(width), m_height(height), m_prefix(std::move(dumpPrefix)), m_every(dumpEvery)
{
}

CGSHandler::FactoryFunction CGSH_OpenGL_Headless::GetFactoryFunction(int width, int height, std::string dumpPrefix, int dumpEvery)
{
	return [=]() { return new CGSH_OpenGL_Headless(width, height, dumpPrefix, dumpEvery); };
}

void CGSH_OpenGL_Headless::InitializeImpl()
{
	m_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	EGLint major = 0, minor = 0;
	if(!eglInitialize(m_display, &major, &minor)) throw std::runtime_error("eglInitialize failed");
	const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
	                                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
	                                EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
	EGLConfig config;
	EGLint count = 0;
	if(!eglChooseConfig(m_display, configAttribs, &config, 1, &count) || count == 0) throw std::runtime_error("eglChooseConfig failed");
	const EGLint pbufferAttribs[] = {EGL_WIDTH, m_width, EGL_HEIGHT, m_height, EGL_NONE};
	m_surface = eglCreatePbufferSurface(m_display, config, pbufferAttribs);
	eglBindAPI(EGL_OPENGL_ES_API);
	const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
	m_context = eglCreateContext(m_display, config, EGL_NO_CONTEXT, contextAttribs);
	if(m_context == EGL_NO_CONTEXT) throw std::runtime_error("eglCreateContext failed");
	if(!eglMakeCurrent(m_display, m_surface, m_surface, m_context)) throw std::runtime_error("eglMakeCurrent failed");
	std::printf("EGL %d.%d, GL_RENDERER=%s, GL_VERSION=%s\n", major, minor, glGetString(GL_RENDERER), glGetString(GL_VERSION));
	PRESENTATION_PARAMS p;
	p.windowWidth = m_width;
	p.windowHeight = m_height;
	p.mode = PRESENTATION_MODE_FIT;
	SetPresentationParams(p);
	CGSH_OpenGL::InitializeImpl();
}

void CGSH_OpenGL_Headless::ReleaseImpl()
{
	CGSH_OpenGL::ReleaseImpl();
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	if(m_context != EGL_NO_CONTEXT) eglDestroyContext(m_display, m_context);
	if(m_surface != EGL_NO_SURFACE) eglDestroySurface(m_display, m_surface);
	eglTerminate(m_display);
}

void CGSH_OpenGL_Headless::PresentBackbuffer()
{
	const int n = ++presented;
	std::vector<unsigned char> px(static_cast<size_t>(m_width) * m_height * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glReadPixels(0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
	long lit = 0;
	for(size_t i = 0; i < px.size(); i += 4) lit += (px[i] | px[i + 1] | px[i + 2]) > 16;
	lastLit = lit;
	if(m_every > 0 && n % m_every == 0)
	{
		char name[512];
		std::snprintf(name, sizeof(name), "%s%06d.ppm", m_prefix.c_str(), n);
		if(FILE* f = std::fopen(name, "wb"))
		{
			std::fprintf(f, "P6 %d %d 255\n", m_width, m_height);
			for(int y = m_height - 1; y >= 0; --y)
				for(int x = 0; x < m_width; ++x)
					std::fwrite(&px[(static_cast<size_t>(y) * m_width + x) * 4], 1, 3, f);
			std::fclose(f);
		}
	}
	eglSwapBuffers(m_display, m_surface);
}
