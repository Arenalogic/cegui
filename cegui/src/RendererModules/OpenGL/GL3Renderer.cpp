/***********************************************************************
    created:    Wed, 8th Feb 2012
    author:     Lukas E Meindl (based on code by Paul D Turner)
*************************************************************************/
/***************************************************************************
 *   Copyright (C) 2004 - 2012 Paul D Turner & The CEGUI Development Team
 *
 *   Permission is hereby granted, free of charge, to any person obtaining
 *   a copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to
 *   the following conditions:
 *
 *   The above copyright notice and this permission notice shall be
 *   included in all copies or substantial portions of the Software.
 *
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 *   EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 *   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 *   IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 *   OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 *   ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 *   OTHER DEALINGS IN THE SOFTWARE.
 ***************************************************************************/
#include "CEGUI/RendererModules/OpenGL/GL.h"
#include "glm/glm.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "CEGUI/RendererModules/OpenGL/ShaderManager.h"
#include "CEGUI/RendererModules/OpenGL/GL3Renderer.h"
#include "CEGUI/RendererModules/OpenGL/Texture.h"
#include "CEGUI/RendererModules/OpenGL/Shader.h"
#include "CEGUI/Exceptions.h"
#include "CEGUI/ImageCodec.h"
#include "CEGUI/DynamicModule.h"
#include "CEGUI/RendererModules/OpenGL/ViewportTarget.h"
#include "CEGUI/RendererModules/OpenGL/GL3GeometryBuffer.h"
#include "CEGUI/GUIContext.h"
#include "CEGUI/RendererModules/OpenGL/GL3FBOTextureTarget.h"
#include "CEGUI/System.h"
#include "CEGUI/DefaultResourceProvider.h"
#include "CEGUI/Logger.h"
#include "CEGUI/RendererModules/OpenGL/StateChangeWrapper.h"
#include "CEGUI/RendererModules/OpenGL/GlmPimpl.h"

#include <algorithm>
#include <cstring>

#define SHARED_BUFFER_OFFSET(i) ((char *)NULL + (i))

// Start of CEGUI namespace section
namespace CEGUI
{
//----------------------------------------------------------------------------//
// The following are some GL extension / version dependant related items.
// This is all done totally internally here; no need for external interface
// to show any of this.
//----------------------------------------------------------------------------//
// we only really need this with MSVC / Windows(?) and by now it should already
// be defined on that platform, so we just define it as empty macro so the
// compile does not break on other systems.
#ifndef APIENTRY
#   define APIENTRY
#endif

//----------------------------------------------------------------------------//
// template specialised class that does the real work for us
template<typename T>
class OGLTemplateTargetFactory : public OGLTextureTargetFactory
{
    TextureTarget* create(OpenGLRendererBase& r) const
        { return CEGUI_NEW_AO T(static_cast<OpenGL3Renderer&>(r)); }
};

//----------------------------------------------------------------------------//
OpenGL3Renderer& OpenGL3Renderer::bootstrapSystem(const int abi)
{
    System::performVersionTest(CEGUI_VERSION_ABI, abi, CEGUI_FUNCTION_NAME);

    if (System::getSingletonPtr())
        CEGUI_THROW(InvalidRequestException(
            "CEGUI::System object is already initialised."));

    OpenGL3Renderer& renderer(create());
    DefaultResourceProvider* rp = CEGUI_NEW_AO CEGUI::DefaultResourceProvider();
    System::create(renderer, rp);

    return renderer;
}

//----------------------------------------------------------------------------//
OpenGL3Renderer& OpenGL3Renderer::bootstrapSystem(const Sizef& display_size,
                                                  const int abi)
{
    System::performVersionTest(CEGUI_VERSION_ABI, abi, CEGUI_FUNCTION_NAME);

    if (System::getSingletonPtr())
        CEGUI_THROW(InvalidRequestException(
            "CEGUI::System object is already initialised."));

    OpenGL3Renderer& renderer(create(display_size));
    DefaultResourceProvider* rp = CEGUI_NEW_AO CEGUI::DefaultResourceProvider();
    System::create(renderer, rp);

    return renderer;
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::destroySystem()
{
    System* sys;
    if (!(sys = System::getSingletonPtr()))
        CEGUI_THROW(InvalidRequestException(
            "CEGUI::System object is not created or was already destroyed."));

    OpenGL3Renderer* renderer = static_cast<OpenGL3Renderer*>(sys->getRenderer());
    DefaultResourceProvider* rp =
        static_cast<DefaultResourceProvider*>(sys->getResourceProvider());

    System::destroy();
    CEGUI_DELETE_AO rp;
    destroy(*renderer);
}

//----------------------------------------------------------------------------//
OpenGL3Renderer& OpenGL3Renderer::create(const int abi)
{
    System::performVersionTest(CEGUI_VERSION_ABI, abi, CEGUI_FUNCTION_NAME);

    return *CEGUI_NEW_AO OpenGL3Renderer();
}

//----------------------------------------------------------------------------//
OpenGL3Renderer& OpenGL3Renderer::create(const Sizef& display_size,
                                         const int abi)
{
    System::performVersionTest(CEGUI_VERSION_ABI, abi, CEGUI_FUNCTION_NAME);

    return *CEGUI_NEW_AO OpenGL3Renderer(display_size);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::destroy(OpenGL3Renderer& renderer)
{
    CEGUI_DELETE_AO &renderer;
}

//----------------------------------------------------------------------------//
OpenGL3Renderer::OpenGL3Renderer() :
    OpenGLRendererBase(true),
    d_shaderStandard(0),
    d_openGLStateChanger(0),
    d_shaderManager(0),
    d_sharedVAO(0),
    d_sharedVBO(0),
    d_sharedVBOCapacityBytes(0),
    d_inRendering(false),
    d_uploadedMatrixValid(false)
{
    init();
    CEGUI_UNUSED(d_s3tcSupported);
    // d_s3tcSupported is unused, but must be preserved to avoid breaking ABI
}

//----------------------------------------------------------------------------//
OpenGL3Renderer::OpenGL3Renderer(const Sizef& display_size) :
    OpenGLRendererBase(display_size, true),
    d_shaderStandard(0),
    d_openGLStateChanger(0),
    d_shaderManager(0),
    d_sharedVAO(0),
    d_sharedVBO(0),
    d_sharedVBOCapacityBytes(0),
    d_inRendering(false),
    d_uploadedMatrixValid(false)
{
    init();
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::init()
{
    if (      OpenGLInfo::getSingleton().isUsingOpenglEs()
          &&  OpenGLInfo::getSingleton().verMajor() < 2)
        CEGUI_THROW(RendererException("Only version 2 and up of OpenGL ES is "
                                      "supported by this type of renderer."));
    initialiseRendererIDString();
    initialiseTextureTargetFactory();
    initialiseOpenGLShaders();
    d_openGLStateChanger = CEGUI_NEW_AO OpenGL3StateChangeWrapper();
    initialiseSharedBuffers();
}

//----------------------------------------------------------------------------//
OpenGL3Renderer::~OpenGL3Renderer()
{
    d_pendingBatches.clear();
    d_pendingVertices.clear();
    deinitialiseSharedBuffers();
    CEGUI_DELETE_AO d_textureTargetFactory;
    CEGUI_DELETE_AO d_openGLStateChanger;
    CEGUI_DELETE_AO d_shaderManager;
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::initialiseRendererIDString()
{
    d_rendererID = OpenGLInfo::getSingleton().isUsingDesktopOpengl()
        ?  "CEGUI::OpenGL3Renderer - Official OpenGL 3.2 core based "
           "renderer module."
        :  "CEGUI::OpenGL3Renderer - OpenGL ES 2 renderer module.";
}
//----------------------------------------------------------------------------//
OpenGLGeometryBufferBase* OpenGL3Renderer::createGeometryBuffer_impl()
{
    return CEGUI_NEW_AO OpenGL3GeometryBuffer(*this);
}

//----------------------------------------------------------------------------//
TextureTarget* OpenGL3Renderer::createTextureTarget_impl()
{
    return d_textureTargetFactory->create(*this);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::beginRendering()
{
    // Deprecated OpenGL 2 client states may mess up rendering. They are not added here
    // since they are deprecated and thus do not fit in a OpenGL Core renderer. However
    // this information may be relevant for people combining deprecated and modern
    // functions. In that case disable client states like this: glDisableClientState(GL_VERTEX_ARRAY);

    d_pendingBatches.clear();
    d_pendingVertices.clear();
    d_inRendering = true;
    d_uploadedMatrixValid = false;

    d_openGLStateChanger->reset();

    // if enabled, restores a subset of the GL state back to default values.
    if (d_initExtraStates)
        setupExtraStates();

    d_openGLStateChanger->setScissorTestEnabled(true);
    glEnable(GL_BLEND);

    // force set blending ops to get to a known state.
    setupRenderingBlendMode(BM_NORMAL, true);

    d_openGLStateChanger->useProgram(d_shaderStandard->getProgram());
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::endRendering()
{
    flushBatches();
    d_inRendering = false;
    d_uploadedMatrixValid = false;

    d_openGLStateChanger->useProgram(0);

    if (d_initExtraStates)
        setupExtraStates();

    glDisable(GL_BLEND);
    d_openGLStateChanger->setScissorTestEnabled(false);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::initialiseSharedBuffers()
{
    if (OpenGLInfo::getSingleton().isVaoSupported())
    {
        glGenVertexArrays(1, &d_sharedVAO);
        glBindVertexArray(d_sharedVAO);
    }

    glGenBuffers(1, &d_sharedVBO);
    configureSharedVertexArray();

    d_sharedVBOCapacityBytes = 64 * 1024;
    glBufferData(GL_ARRAY_BUFFER, d_sharedVBOCapacityBytes, 0, GL_STREAM_DRAW);

    if (OpenGLInfo::getSingleton().isVaoSupported())
        glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::configureSharedVertexArray() const
{
    glBindBuffer(GL_ARRAY_BUFFER, d_sharedVBO);
    const GLsizei stride = 9 * sizeof(GLfloat);

    glVertexAttribPointer(d_shaderStandardTexCoordLoc, 2, GL_FLOAT, GL_FALSE, stride, 0);
    glEnableVertexAttribArray(d_shaderStandardTexCoordLoc);

    glVertexAttribPointer(d_shaderStandardColourLoc, 4, GL_FLOAT, GL_FALSE, stride,
                          SHARED_BUFFER_OFFSET(2 * sizeof(GLfloat)));
    glEnableVertexAttribArray(d_shaderStandardColourLoc);

    glVertexAttribPointer(d_shaderStandardPosLoc, 3, GL_FLOAT, GL_FALSE, stride,
                          SHARED_BUFFER_OFFSET(6 * sizeof(GLfloat)));
    glEnableVertexAttribArray(d_shaderStandardPosLoc);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::deinitialiseSharedBuffers()
{
    if (d_sharedVAO != 0)
    {
        glDeleteVertexArrays(1, &d_sharedVAO);
        d_sharedVAO = 0;
    }
    if (d_sharedVBO != 0)
    {
        glDeleteBuffers(1, &d_sharedVBO);
        d_sharedVBO = 0;
    }
    d_sharedVBOCapacityBytes = 0;
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::onTextureDestroyed(GLuint texture)
{
    flushBatches();
    if (d_openGLStateChanger && texture != 0)
        d_openGLStateChanger->invalidateTexture2D(texture);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::invalidateCachedRenderState()
{
    d_uploadedMatrixValid = false;
    d_activeBlendMode = BM_INVALID;
    if (d_openGLStateChanger)
    {
        d_openGLStateChanger->reset();
        if (d_inRendering && d_shaderStandard)
            d_openGLStateChanger->useProgram(d_shaderStandard->getProgram());
    }
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::submitGeometryBuffer(const OpenGL3GeometryBuffer& buffer)
{
    if (buffer.d_batches.empty() || buffer.d_vertices.empty())
        return;

    const Rectf& viewPort = getActiveViewPort();
    const GLint sx = static_cast<GLint>(buffer.d_clipRect.left());
    const GLint sy = static_cast<GLint>(viewPort.getHeight() - buffer.d_clipRect.bottom());
    const GLint sw = static_cast<GLint>(buffer.d_clipRect.getWidth());
    const GLint sh = static_cast<GLint>(buffer.d_clipRect.getHeight());

    const bool hasRotation = (buffer.d_rotation != Quaternion::IDENTITY);
    const bool hasTranslation = (buffer.d_translation.d_x != 0.0f ||
                                 buffer.d_translation.d_y != 0.0f ||
                                 buffer.d_translation.d_z != 0.0f);

    const glm::mat4* modelMat = 0;
    if (hasRotation)
    {
        if (!buffer.d_matrixValid)
            buffer.updateMatrix();
        modelMat = &buffer.d_matrix->d_matrix;
    }

    const float tx = buffer.d_translation.d_x;
    const float ty = buffer.d_translation.d_y;
    const float tz = buffer.d_translation.d_z;
    const BlendMode blendMode = buffer.d_blendMode;

    d_pendingVertices.reserve(d_pendingVertices.size() + buffer.d_vertices.size());

    size_t pos = 0;
    for (OpenGLGeometryBufferBase::BatchList::const_iterator i = buffer.d_batches.begin();
         i != buffer.d_batches.end(); ++i)
    {
        const OpenGLGeometryBufferBase::BatchInfo& currentBatch = *i;
        const unsigned int numVertices = currentBatch.vertexCount;
        if (numVertices == 0)
            continue;

        if (currentBatch.clip && (sw <= 0 || sh <= 0))
        {
            pos += numVertices;
            continue;
        }

        const bool canCoalesce = !d_pendingBatches.empty()
            && (d_pendingBatches.back().vertexCount % 3) == 0
            && d_pendingBatches.back().texture == currentBatch.texture
            && d_pendingBatches.back().blendMode == blendMode
            && d_pendingBatches.back().clip == currentBatch.clip
            && (!currentBatch.clip || (
                   d_pendingBatches.back().scissorX == sx &&
                   d_pendingBatches.back().scissorY == sy &&
                   d_pendingBatches.back().scissorW == sw &&
                   d_pendingBatches.back().scissorH == sh));

        const GLint firstVertex = static_cast<GLint>(d_pendingVertices.size());
        const size_t oldSize = d_pendingVertices.size();
        d_pendingVertices.resize(oldSize + numVertices);

        const OpenGLGeometryBufferBase::GLVertex* src = &buffer.d_vertices[pos];
        SharedVertex* dst = &d_pendingVertices[oldSize];

        if (!hasRotation && !hasTranslation)
        {
            std::memcpy(dst, src, numVertices * sizeof(SharedVertex));
        }
        else if (!hasRotation)
        {
            for (unsigned int v = 0; v < numVertices; ++v)
            {
                dst[v].tex[0]      = src[v].tex[0];
                dst[v].tex[1]      = src[v].tex[1];
                dst[v].colour[0]   = src[v].colour[0];
                dst[v].colour[1]   = src[v].colour[1];
                dst[v].colour[2]   = src[v].colour[2];
                dst[v].colour[3]   = src[v].colour[3];
                dst[v].position[0] = src[v].position[0] + tx;
                dst[v].position[1] = src[v].position[1] + ty;
                dst[v].position[2] = src[v].position[2] + tz;
            }
        }
        else
        {
            const glm::mat4& m = *modelMat;
            for (unsigned int v = 0; v < numVertices; ++v)
            {
                dst[v].tex[0]    = src[v].tex[0];
                dst[v].tex[1]    = src[v].tex[1];
                dst[v].colour[0] = src[v].colour[0];
                dst[v].colour[1] = src[v].colour[1];
                dst[v].colour[2] = src[v].colour[2];
                dst[v].colour[3] = src[v].colour[3];
                const glm::vec4 p = m * glm::vec4(src[v].position[0],
                                                  src[v].position[1],
                                                  src[v].position[2],
                                                  1.0f);
                dst[v].position[0] = p.x;
                dst[v].position[1] = p.y;
                dst[v].position[2] = p.z;
            }
        }

        if (canCoalesce)
        {
            d_pendingBatches.back().vertexCount += static_cast<GLsizei>(numVertices);
        }
        else
        {
            PendingBatch batch;
            batch.texture = currentBatch.texture;
            batch.blendMode = blendMode;
            batch.clip = currentBatch.clip;
            batch.scissorX = sx;
            batch.scissorY = sy;
            batch.scissorW = sw;
            batch.scissorH = sh;
            batch.firstVertex = firstVertex;
            batch.vertexCount = static_cast<GLsizei>(numVertices);
            d_pendingBatches.push_back(batch);
        }

        pos += numVertices;
    }

    if (!d_inRendering)
        flushBatches();
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::flushBatches()
{
    if (d_pendingBatches.empty() || d_pendingVertices.empty())
    {
        d_pendingBatches.clear();
        d_pendingVertices.clear();
        return;
    }

    d_openGLStateChanger->useProgram(d_shaderStandard->getProgram());

    const float* vpPtr = glm::value_ptr(d_viewProjectionMatrix->d_matrix);
    if (!d_uploadedMatrixValid || std::memcmp(d_uploadedMatrix, vpPtr, 16 * sizeof(float)) != 0)
    {
        glUniformMatrix4fv(d_shaderStandardMatrixLoc, 1, GL_FALSE, vpPtr);
        std::memcpy(d_uploadedMatrix, vpPtr, 16 * sizeof(float));
        d_uploadedMatrixValid = true;
    }

    if (OpenGLInfo::getSingleton().isVaoSupported())
        d_openGLStateChanger->bindVertexArray(d_sharedVAO);
    else
        configureSharedVertexArray();

    d_openGLStateChanger->bindBuffer(GL_ARRAY_BUFFER, d_sharedVBO);
    const GLsizeiptr dataSize = static_cast<GLsizeiptr>(d_pendingVertices.size() * sizeof(SharedVertex));
    if (dataSize > d_sharedVBOCapacityBytes)
    {
        GLsizeiptr newCap = d_sharedVBOCapacityBytes > 0 ? d_sharedVBOCapacityBytes : 64 * 1024;
        while (newCap < dataSize)
            newCap *= 2;
        d_sharedVBOCapacityBytes = newCap;
    }
    glBufferData(GL_ARRAY_BUFFER, d_sharedVBOCapacityBytes, 0, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, dataSize, &d_pendingVertices[0]);

    for (std::vector<PendingBatch>::const_iterator it = d_pendingBatches.begin();
         it != d_pendingBatches.end(); ++it)
    {
        const PendingBatch& batch = *it;
        setupRenderingBlendMode(batch.blendMode);
        d_openGLStateChanger->setScissorTestEnabled(batch.clip);
        if (batch.clip)
            d_openGLStateChanger->scissor(batch.scissorX, batch.scissorY, batch.scissorW, batch.scissorH);
        d_openGLStateChanger->bindTexture2D(batch.texture);
        glDrawArrays(GL_TRIANGLES, batch.firstVertex, batch.vertexCount);
    }

    d_pendingBatches.clear();
    d_pendingVertices.clear();
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::setupExtraStates()
{
    glActiveTexture(GL_TEXTURE0);
    d_openGLStateChanger->bindTexture2D(0);

    if (OpenGLInfo::getSingleton().isPolygonModeSupported())
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    
    d_openGLStateChanger->blendFunc(GL_ONE, GL_ZERO);

    if (OpenGLInfo::getSingleton().isVaoSupported())
        d_openGLStateChanger->bindVertexArray(0);
    d_openGLStateChanger->useProgram(0);
    d_openGLStateChanger->bindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    d_openGLStateChanger->bindBuffer(GL_ARRAY_BUFFER, 0);
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::initialiseTextureTargetFactory()
{
    //Use OGL core implementation for FBOs
    d_rendererID += "  TextureTarget support enabled via FBO OGL 3.2 core implementation.";
    d_textureTargetFactory = CEGUI_NEW_AO OGLTemplateTargetFactory<OpenGL3FBOTextureTarget>;
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::setupRenderingBlendMode(const BlendMode mode,
                                             const bool force)
{
    // exit if mode is already set up (and update not forced)
    if ((d_activeBlendMode == mode) && !force)
        return;

    d_activeBlendMode = mode;

    if (d_activeBlendMode == BM_RTT_PREMULTIPLIED)
    {
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    else
    {
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
    }
}

//----------------------------------------------------------------------------//
Sizef OpenGL3Renderer::getAdjustedTextureSize(const Sizef& sz) const
{
    return Sizef(sz);
}

//----------------------------------------------------------------------------//
OpenGL3Shader*& OpenGL3Renderer::getShaderStandard()
{
    return d_shaderStandard;
}

//----------------------------------------------------------------------------//
GLint OpenGL3Renderer::getShaderStandardPositionLoc()
{
    return d_shaderStandardPosLoc;
}

//----------------------------------------------------------------------------//
GLint OpenGL3Renderer::getShaderStandardTexCoordLoc()
{
    return d_shaderStandardTexCoordLoc;
}

//----------------------------------------------------------------------------//
GLint OpenGL3Renderer::getShaderStandardColourLoc()
{
    return d_shaderStandardColourLoc;
}

//----------------------------------------------------------------------------//
GLint OpenGL3Renderer::getShaderStandardMatrixUniformLoc()
{
    return d_shaderStandardMatrixLoc;
}

//----------------------------------------------------------------------------//
OpenGL3StateChangeWrapper* OpenGL3Renderer::getOpenGLStateChanger()
{
    return d_openGLStateChanger;
}

//----------------------------------------------------------------------------//
void OpenGL3Renderer::initialiseOpenGLShaders()
{
    checkGLErrors();
    d_shaderManager = CEGUI_NEW_AO OpenGL3ShaderManager();
    d_shaderManager->initialiseShaders();
    d_shaderStandard = d_shaderManager->getShader(SHADER_ID_STANDARDSHADER);
    GLuint texLoc = d_shaderStandard->getUniformLocation("texture0");
    d_shaderStandard->bind();
    glUniform1i(texLoc, 0);
    d_shaderStandard->unbind();

    d_shaderStandardPosLoc = d_shaderStandard->getAttribLocation("inPosition");
    d_shaderStandardTexCoordLoc = d_shaderStandard->getAttribLocation("inTexCoord");
    d_shaderStandardColourLoc = d_shaderStandard->getAttribLocation("inColour");

    d_shaderStandardMatrixLoc = d_shaderStandard->getUniformLocation("modelViewPerspMatrix");
}

//----------------------------------------------------------------------------//
bool OpenGL3Renderer::isS3TCSupported() const
{
    return OpenGLInfo::getSingleton().isS3tcSupported();
}

//----------------------------------------------------------------------------//

} // End of  CEGUI namespace section
