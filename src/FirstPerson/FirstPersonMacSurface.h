/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

// SDL uses legacy OpenGL and the raycaster needs a core profile. macOS
// cannot share GL objects across those profiles. Each context gets its
// own texture name backed by the same private, GPU-accessible storage.
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION
#endif
#include "FirstPersonGpuGl.h"
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <OpenGL/CGLIOSurface.h>
#include <IOSurface/IOSurface.h>

namespace OpenXcom
{
class MacFrameSurface
{
	IOSurfaceRef _surface = nullptr;
	CGLContextObj _window = nullptr;
	GLuint _texture = 0, _target = 0;
	void *_read = nullptr;

	bool attach(int width, int height, GLuint &texture)
	{
		const GLenum target = GL_TEXTURE_RECTANGLE_ARB;
		GLint previous = 0;
		glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE_ARB, &previous);
		glGenTextures(1, &texture);
		glBindTexture(target, texture);
		const auto error = CGLTexImageIOSurface2D(CGLGetCurrentContext(), target, GL_RGBA8,
			width, height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, _surface, 0);
		glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glBindTexture(target, previous);
		return error == kCGLNoError && texture && glGetError() == GL_NO_ERROR;
	}

public:
	MacFrameSurface() = default;
	MacFrameSurface(const MacFrameSurface &) = delete;
	MacFrameSurface &operator=(const MacFrameSurface &) = delete;
	~MacFrameSurface()
	{
		// The renderer's context owns the FBO and its attachment. SDL's
		// context can outlive a battle, so release its name separately.
		if (_window && CGLGetCurrentContext() == _window)
		{
			if (_read) Gl::DeleteSync(_read);
			if (_texture) glDeleteTextures(1, &_texture);
		}
		if (_surface) CFRelease(_surface);
	}

	GLuint texture() const { return _texture; }

	// Window fences stay with the legacy context. A cached frame can
	// be displayed repeatedly, so only its latest reader matters.
	void shown(void *fence)
	{
		if (_read) Gl::DeleteSync(_read);
		_read = fence;
		if (!_read) glFinish();
	}

	// Window thread. Wait only when about to reuse the same storage.
	bool prepare(int width, int height)
	{
		if (_surface)
		{
			if (CGLGetCurrentContext() != _window) return false;
			if (_read)
			{
				const GLenum status = Gl::ClientWaitSync ? Gl::ClientWaitSync(_read, Gl::SYNC_FLUSH_COMMANDS_BIT, 100000000) : 0;
				Gl::DeleteSync(_read);
				_read = nullptr;
				if (status != Gl::ALREADY_SIGNALED && status != Gl::CONDITION_SATISFIED) glFinish();
			}
			return true;
		}
		_window = CGLGetCurrentContext();
		if (!_window || width <= 0 || height <= 0) return false;
		auto props = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		if (!props) return false;
		auto put = [&](CFStringRef key, int value) {
			auto number = CFNumberCreate(nullptr, kCFNumberIntType, &value);
			if (!number) return;
			CFDictionarySetValue(props, key, number);
			CFRelease(number);
		};
		put(kIOSurfaceWidth, width);
		put(kIOSurfaceHeight, height);
		put(kIOSurfaceBytesPerElement, 4);
		put(kIOSurfacePixelFormat, 0x42475241); // BGRA
		_surface = IOSurfaceCreate(props);
		CFRelease(props);
		return _surface && attach(width, height, _texture);
	}

	// Render thread. Reuse the complete target for this view size.
	bool bind(int width, int height)
	{
		if (_target)
		{
			Gl::BindFramebuffer(GL_FRAMEBUFFER_EXT, _target);
			return true;
		}
		GLuint color = 0;
		if (!_surface || !attach(width, height, color)) return false;
		Gl::GenFramebuffers(1, &_target);
		Gl::BindFramebuffer(GL_FRAMEBUFFER_EXT, _target);
		Gl::FramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_RECTANGLE_ARB, color, 0);
		return _target && Gl::CheckFramebufferStatus(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
	}
};
}
