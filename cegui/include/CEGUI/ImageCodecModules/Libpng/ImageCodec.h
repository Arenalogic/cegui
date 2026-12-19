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
#ifndef _CEGUILibpngImageCodec_h_
#define _CEGUILibpngImageCodec_h_
#include "../../ImageCodec.h"

#if (defined( __WIN32__ ) || defined( _WIN32 )) && !defined(CEGUI_STATIC)
#   ifdef CEGUILIBPNGIMAGECODEC_EXPORTS
#       define CEGUILIBPNGIMAGECODEC_API __declspec(dllexport)
#   else
#       define CEGUILIBPNGIMAGECODEC_API __declspec(dllimport)
#   endif
#else
#   define CEGUILIBPNGIMAGECODEC_API
#endif

// Start of CEGUI namespace section
namespace CEGUI
{
/*!
  \brief
  Image codec based on libpng. It decodes PNG only, into 8-bit RGBA with
  the top-left pixel first and straight (not premultiplied) alpha, and
  applies no gamma correction. For 8-bit PNGs that are untagged or tagged
  gAMA 1/2.2 (every picture ACT ships) these are the pixels the FreeImage
  codec produced; FreeImage corrected other gAMA values and refused some
  16-bit types this codec reduces to 8 bits. Data that is not a PNG, or
  that ends before its IEND chunk, is refused (load returns 0) and logged;
  libpng's default CRC policy applies (a bad CRC on IEND or an ancillary
  chunk is a warning).
*/
class CEGUILIBPNGIMAGECODEC_API LibpngImageCodec : public ImageCodec
{
public:
    LibpngImageCodec();
    ~LibpngImageCodec();

    Texture* load(const RawDataContainer& data, Texture* result);
};

} // End of CEGUI namespace section

#endif // end of guard _CEGUILibpngImageCodec_h_
