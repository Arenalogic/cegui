/***********************************************************************
    created:    19 Dec 2026
    author:     Arenalogic

    purpose:    PNG image codec based on libpng (replaces the FreeImage
                codec in the Arenalogic fork)
*************************************************************************/
/***************************************************************************
 *   Copyright (C) 2004 - 2026 Paul D Turner & The CEGUI Development Team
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
#include "CEGUI/ImageCodecModules/Libpng/ImageCodec.h"
#include "CEGUI/Logger.h"
#include "CEGUI/Size.h"
#include "CEGUI/Texture.h"

#include <png.h>

#include <cstring>
#include <new>
#include <vector>

namespace
{
// Larger pictures are refused before any pixel memory is allocated (ACT's
// largest GUI picture is 4000 x 4000).
const png_uint_32 kMaxDimension = 16384;

// What one decode reads and what libpng said about it. The libpng callbacks
// only copy messages into these fixed buffers (they never allocate, log or
// throw); load() logs them after the libpng structs are gone.
struct DecodeState
{
    const CEGUI::uint8* data;
    size_t size;
    size_t offset;
    char error[160];
    char warning[160];
};

struct Decoded
{
    std::vector<CEGUI::uint8> pixels;
    std::vector<png_bytep> rows;
    png_uint_32 width;
    png_uint_32 height;
};

// Owns the libpng read structs: they are destroyed on every way out of load(),
// a C++ exception included.
struct ReadStructs
{
    png_structp png;
    png_infop info;

    ReadStructs() : png(0), info(0) {}
    ~ReadStructs() { if (png != 0) png_destroy_read_struct(&png, info != 0 ? &info : 0, 0); }
};

void copyMessage(char* to, size_t capacity, png_const_charp message)
{
    const char* from = message != 0 ? message : "unknown error";
    size_t i = 0;
    for (; i + 1 < capacity && from[i] != '\0'; ++i)
        to[i] = from[i];
    to[i] = '\0';
}

void readFromMemory(png_structp png, png_bytep out, png_size_t count)
{
    DecodeState* state = static_cast<DecodeState*>(png_get_io_ptr(png));
    if (count > state->size - state->offset)
        png_error(png, "the image data ends early");
    std::memcpy(out, state->data + state->offset, count);
    state->offset += count;
}

void onError(png_structp png, png_const_charp message)
{
    DecodeState* state = static_cast<DecodeState*>(png_get_error_ptr(png));
    copyMessage(state->error, sizeof(state->error), message);
    png_longjmp(png, 1);
}

void onWarning(png_structp png, png_const_charp message)
{
    DecodeState* state = static_cast<DecodeState*>(png_get_error_ptr(png));
    if (state->warning[0] == '\0')
        copyMessage(state->warning, sizeof(state->warning), message);
}

#ifdef _MSC_VER
// C4611: setjmp and C++ object destruction; decode() owns no object with a destructor.
#   pragma warning(disable: 4611)
#endif

// Decodes into out as 8-bit RGBA, top-left pixel first, straight alpha and no
// gamma correction, and reads the stream to its IEND. A libpng error longjmps
// back here; only out (reached through a reference) and the libpng structs
// live across the setjmp.
bool decode(png_structp png, png_infop info, Decoded& out)
{
    if (setjmp(png_jmpbuf(png)))
        return false;

    png_set_user_limits(png, kMaxDimension, kMaxDimension);
    png_read_info(png, info);

    const int colourType = png_get_color_type(png, info);
    png_set_strip_16(png);
    png_set_packing(png);
    png_set_expand(png); // palette -> RGB, grey below 8 bits -> 8 bits, tRNS -> alpha
    if (colourType == PNG_COLOR_TYPE_GRAY || colourType == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);
    png_set_filler(png, 0xFF, PNG_FILLER_AFTER); // opaque alpha where the picture has none
    png_set_interlace_handling(png);
    png_read_update_info(png, info);

    out.width = png_get_image_width(png, info);
    out.height = png_get_image_height(png, info);
    const size_t rowBytes = png_get_rowbytes(png, info);
    if (rowBytes != size_t(out.width) * 4)
        png_error(png, "unexpected row size after conversion to RGBA");

    out.pixels.resize(rowBytes * out.height);
    out.rows.resize(out.height);
    for (png_uint_32 y = 0; y < out.height; ++y)
        out.rows[y] = &out.pixels[y * rowBytes];

    png_read_image(png, &out.rows[0]);
    png_read_end(png, 0);
    return true;
}

} // namespace

// Start of CEGUI namespace section
namespace CEGUI
{
LibpngImageCodec::LibpngImageCodec()
    : ImageCodec(String("LibpngImageCodec - libpng ") + PNG_LIBPNG_VER_STRING + " based PNG codec")
{
    d_supportedFormat = "png";
}

LibpngImageCodec::~LibpngImageCodec()
{
}

Texture* LibpngImageCodec::load(const RawDataContainer& data, Texture* result)
{
    if (data.getSize() < 8 || png_sig_cmp(const_cast<uint8*>(data.getDataPtr()), 0, 8) != 0)
    {
        Logger::getSingleton().logEvent(
            "LibpngImageCodec: the image data is not a PNG file", Errors);
        return 0;
    }

    DecodeState state;
    state.data = data.getDataPtr();
    state.size = data.getSize();
    state.offset = 0;
    state.error[0] = '\0';
    state.warning[0] = '\0';

    Decoded decoded;
    bool decodedOk = false;
    bool outOfMemory = false;
    {
        ReadStructs structs;
        structs.png = png_create_read_struct(PNG_LIBPNG_VER_STRING, &state, &onError, &onWarning);
        if (structs.png != 0)
            structs.info = png_create_info_struct(structs.png);
        if (structs.info == 0)
        {
            outOfMemory = true;
        }
        else
        {
            png_set_read_fn(structs.png, &state, &readFromMemory);
            CEGUI_TRY
            {
                decodedOk = decode(structs.png, structs.info, decoded);
            }
            CEGUI_CATCH(std::bad_alloc&)
            {
                outOfMemory = true;
            }
        }
    }

    if (state.warning[0] != '\0')
        Logger::getSingleton().logEvent(String("LibpngImageCodec: ") + state.warning, Warnings);
    if (outOfMemory)
    {
        Logger::getSingleton().logEvent("LibpngImageCodec: out of memory decoding the image", Errors);
        return 0;
    }
    if (!decodedOk || decoded.width == 0 || decoded.height == 0)
    {
        Logger::getSingleton().logEvent(String("LibpngImageCodec: ") + state.error, Errors);
        return 0;
    }

    result->loadFromMemory(&decoded.pixels[0],
                           Sizef(static_cast<float>(decoded.width), static_cast<float>(decoded.height)),
                           Texture::PF_RGBA);
    return result;
}

} // End of CEGUI namespace section
