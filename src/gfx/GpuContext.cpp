// Deep Zoom - an OpenGL context, in a visible window or a hidden one.
// Copyright (c) 2026 Tiny Moosh Games Inc. All rights reserved.
#include "gfx/GpuContext.h"

#include "gfx/Gl.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace dz {

namespace {
std::string glString(GLenum name) {
    const auto* s = reinterpret_cast<const char*>(glGetString(name));
    return s ? s : "";
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string g_glfwError;
void onGlfwError(int code, const char* message) {
    g_glfwError = "GLFW error " + std::to_string(code) + ": " + (message ? message : "");
}
}  // namespace

bool GpuInfo::looksIntegrated() const {
    const std::string r = lower(renderer + " " + vendor);
    if (r.find("nvidia") != std::string::npos || r.find("geforce") != std::string::npos ||
        r.find("radeon rx") != std::string::npos || r.find("arc(tm) a") != std::string::npos)
        return false;
    return r.find("intel") != std::string::npos || r.find("uhd") != std::string::npos ||
           r.find("iris") != std::string::npos || r.find("vega") != std::string::npos ||
           r.find("radeon(tm) graphics") != std::string::npos || r.find("llvmpipe") != std::string::npos ||
           r.find("apple") != std::string::npos;  // Apple Silicon: one chip, shared memory
}

std::string GpuInfo::summary() const {
    return renderer + " (" + vendor + "), OpenGL " + version + (looksIntegrated() ? " [integrated]" : " [discrete]");
}

std::unique_ptr<GpuContext> GpuContext::create(const ContextOptions& options, std::string& error) {
    glfwSetErrorCallback(onGlfwError);
    if (!glfwInit()) {
        error = "could not initialise GLFW. " + g_glfwError;
        return nullptr;
    }
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, options.visible ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, options.visible ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);

    std::unique_ptr<GpuContext> ctx(new GpuContext());
    ctx->window_ = glfwCreateWindow(options.width, options.height, options.title.c_str(), nullptr, nullptr);
    if (!ctx->window_) {
        error = "could not create an OpenGL 3.3 context. " + g_glfwError;
        return nullptr;
    }
    glfwMakeContextCurrent(ctx->window_);
    if (gl::load() == 0) {
        error = "could not load OpenGL functions";
        return nullptr;
    }
    glfwSwapInterval(options.visible ? 1 : 0);

    GpuInfo& info = ctx->info_;
    info.vendor = glString(GL_VENDOR);
    info.renderer = glString(GL_RENDERER);
    info.version = glString(GL_VERSION);
    info.glslVersion = glString(GL_SHADING_LANGUAGE_VERSION);
    // 64-bit shader floats are core in GL 4.0, or an extension before that.
    GLint major = 0, numExtensions = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_NUM_EXTENSIONS, &numExtensions);
    info.hasFp64 = major >= 4;
    for (GLint i = 0; i < numExtensions && !info.hasFp64; ++i) {
        const auto* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (ext && std::strcmp(ext, "GL_ARB_gpu_shader_fp64") == 0) info.hasFp64 = true;
    }
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &info.maxTextureBufferSize);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &info.maxTextureSize);
    return ctx;
}

GpuContext::~GpuContext() {
    if (window_) glfwDestroyWindow(window_);
    glfwTerminate();
}

}  // namespace dz
