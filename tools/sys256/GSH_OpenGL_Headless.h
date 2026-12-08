// SPDX-License-Identifier: GPL-3.0-or-later
// Zen1 code; links Play! (BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip Desjardins).
#pragma once
#include "gs/GSH_OpenGL/GSH_OpenGL.h"
#include <EGL/egl.h>
#include <atomic>
#include <string>

// Play!'s OpenGL GS renderer on an offscreen EGL pbuffer (no window). Every
// presented frame is read back; frames listed in `dumpEvery` are saved.
class CGSH_OpenGL_Headless : public CGSH_OpenGL
{
public:
	CGSH_OpenGL_Headless(int width, int height, std::string dumpPrefix, int dumpEvery);
	static FactoryFunction GetFactoryFunction(int width, int height, std::string dumpPrefix, int dumpEvery);
	void InitializeImpl() override;
	void ReleaseImpl() override;
	void PresentBackbuffer() override;
	std::atomic<int> presented{0};
	std::atomic<long> lastLit{0};

private:
	int m_width, m_height;
	std::string m_prefix;
	int m_every;
	EGLDisplay m_display = EGL_NO_DISPLAY;
	EGLContext m_context = EGL_NO_CONTEXT;
	EGLSurface m_surface = EGL_NO_SURFACE;
};
