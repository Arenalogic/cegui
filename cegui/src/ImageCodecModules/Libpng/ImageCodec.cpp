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

struct MemoryReader
{
    const CEGUI::uint8* data;
    size_t size;
    size_t offset;
};

struct Decoded
{
    std::vector<CEGUI::uint8> pixels;
    std::vector<png_bytep> rows;
    png_uint_32 width;
    png_uint_32 height;
};

void readFromMemory(png_structp png, png_bytep out, png_size_t count)
{
    MemoryReader* reader = static_cast<MemoryReader*>(png_get_io_ptr(png));
    if (count > reader->size - reader->offset)
        png_error(png, "the image data ends early");
    std::memcpy(out, reader->data + reader->offset, count);
    reader->offset += count;
}

void logError(png_structp png, png_const_charp message)
{
    CEGUI::Logger::getSingleton().logEvent(
        CEGUI::String("LibpngImageCodec: ") + message, CEGUI::Errors);
    png_longjmp(png, 1);
}

void logWarning(png_structp, png_const_charp message)
{
    CEGUI::Logger::getSingleton().logEvent(
        CEGUI::String("LibpngImageCodec: ") + message, CEGUI::Warnings);
}

#ifdef _MSC_VER
// C4611: setjmp and C++ object destruction; decode() owns no object with a destructor.
#   pragma warning(disable: 4611)
#endif

// Decodes into out as 8-bit RGBA, top-left pixel first, straight alpha and no
// gamma correction. A libpng error longjmps back here; only out (reached
// through a reference) and the libpng structs live across the setjmp.
bool decode(png_structp png, png_infop info, MemoryReader& reader, Decoded& out)
{
    if (setjmp(png_jmpbuf(png)))
        return false;

    png_set_read_fn(png, &reader, &readFromMemory);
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

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, 0, &logError, &logWarning);
    if (png == 0)
        return 0;
    png_infop info = png_create_info_struct(png);
    if (info == 0)
    {
        png_destroy_read_struct(&png, 0, 0);
        return 0;
    }

    MemoryReader reader = { data.getDataPtr(), data.getSize(), 0 };
    Decoded decoded;
    bool decodedOk = false;
    CEGUI_TRY
    {
        decodedOk = decode(png, info, reader, decoded);
    }
    CEGUI_CATCH(std::bad_alloc&)
    {
        Logger::getSingleton().logEvent(
            "LibpngImageCodec: out of memory decoding the image", Errors);
    }
    png_destroy_read_struct(&png, &info, 0);

    if (!decodedOk || decoded.width == 0 || decoded.height == 0)
        return 0;

    result->loadFromMemory(&decoded.pixels[0],
                           Sizef(static_cast<float>(decoded.width), static_cast<float>(decoded.height)),
                           Texture::PF_RGBA);
    return result;
}

} // End of CEGUI namespace section
