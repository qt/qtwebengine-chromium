/*
* Copyright 2023 Google LLC
*
* Use of this source code is governed by a BSD-style license that can be
* found in the LICENSE file.
*/
#ifndef sktext_gpu_VertexFiller_DEFINED
#define sktext_gpu_VertexFiller_DEFINED

#include "include/core/SkMatrix.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkScalar.h"
#include "include/core/SkSpan.h"
#include "include/core/SkTypes.h"
#include "include/private/base/SkTLogic.h"
#include "src/base/SkVx.h"
#include "src/core/SkColorData.h"

#include <cstddef>
#include <optional>
#include <tuple>

class SkReadBuffer;
class SkWriteBuffer;

namespace skgpu {
enum class MaskFormat : int;

namespace graphite {
class DrawWriter;
class Rect;
class Transform;
}
}

namespace sktext::gpu {
class Glyph;
class SubRunAllocator;

enum FillerType {
    kIsDirect,
    kIsTransformed
};

// -- VertexFiller ---------------------------------------------------------------------------------
// The VertexFiller assumes that all points, glyph atlas entries, and bounds are created with
// respect to the CreationMatrix. This assumes that mapping any point, mask or bounds through the
// CreationMatrix will result in the proper device position. In order to draw using an arbitrary
// PositionMatrix, calculate a
//
//    viewDifference = [PositionMatrix] * [CreationMatrix] ^ -1.
//
// The viewDifference is used to map all points, masks and bounds to position to the device
// respecting the PositionMatrix.
class VertexFiller {
public:
    VertexFiller(skgpu::MaskFormat maskFormat,
                 const SkMatrix &creationMatrix,
                 SkRect creationBounds,
                 SkSpan<const SkPoint> leftTop,
                 bool canDrawDirect);

    static VertexFiller Make(skgpu::MaskFormat maskType,
                             const SkMatrix &creationMatrix,
                             SkRect creationBounds,
                             SkSpan<const SkPoint> positions,
                             SubRunAllocator *alloc,
                             FillerType fillerType);

    int unflattenSize() const { return fLeftTop.size_bytes(); }

    // These are only available if the Ganesh backend is compiled in (see GaneshVertexFiller.cpp)
    size_t vertexStride(const SkMatrix &matrix) const;
    void fillVertexData(int offset, int count,
                        SkSpan<const Glyph*> glyphs,
                        const SkPMColor4f& color,
                        const SkMatrix& positionMatrix,
                        SkIRect clip,
                        void* vertexBuffer) const;

    // This is only available if the Graphite backend is compiled in (see GraphiteVertexFiller.cpp)
    void fillInstanceData(skgpu::graphite::DrawWriter* dw,
                          int offset, int count,
                          unsigned short flags,
                          skvx::uint2 ssboIndex,
                          SkSpan<const Glyph*> glyphs,
                          SkScalar depth) const;

    std::tuple<skgpu::graphite::Rect, skgpu::graphite::Transform> boundsAndDeviceMatrix(
            const skgpu::graphite::Transform& localToDevice,
            SkPoint drawOrigin,
            bool supportBilerpAtlas = true) const;

    // Return true if the positionMatrix represents an integer translation. Return the device
    // bounding box of all the glyphs. If the bounding box is empty, then something went singular
    // and this operation should be dropped.
    std::tuple<bool, SkRect> deviceRectAndCheckTransform(const SkMatrix &positionMatrix) const;

    skgpu::MaskFormat grMaskType() const { return fMaskType; }
    bool isLCD() const;

    int count() const { return SkCount(fLeftTop); }

    // Taken as parts from the refactor of the backend in
    // https://skia-review.googlesource.com/c/skia/+/1121037,
    // which would have been too much to entirely backport.
    SkSpan<const SkPoint> topLefts() const { return fLeftTop; }
    bool canDrawDirect() const { return fCanDrawDirect; }

    const SkMatrix& creationMatrix() const { return fCreationMatrix; }

    SkMatrix viewDifference(const SkMatrix &positionMatrix) const;

    // Direct-mask glyph positions and draw offsets are limited to +/-kMaxDirectCoord. Their sum
    // then stays well inside the range where floats represent every integer exactly, and inside
    // the int32 range used when clipping direct-mask quads.
    static constexpr SkScalar kMaxDirectCoord = 1 << 21;  // 2,097,152

    // Returns true if pt is finite, integral, and within +/-kMaxDirectCoord. Direct-mask glyphs
    // are packed into the atlas without padding, so their device positions must be integers for
    // texel centers to align with pixel centers.
    static bool ValidDirectPosition(SkPoint pt);

    // Returns true, and the device-space offset, if positionMatrix differs from creationMatrix
    // only by an integer translation that is a valid direct-mask offset; otherwise returns
    // {false, {0, 0}}. positionMatrix must be computed the same way it was at creation time,
    // i.e. drawMatrix.preTranslate(drawOrigin) in single precision, so that drawing with an
    // unchanged matrix yields a bit-exact zero offset.
    static std::tuple<bool, SkVector> CanUseDirect(const SkMatrix& creationMatrix,
                                                   const SkMatrix& positionMatrix);

private:
    const skgpu::MaskFormat fMaskType;
    const bool fCanDrawDirect;
    const SkMatrix fCreationMatrix;
    const SkRect fCreationBounds;
    const SkSpan<const SkPoint> fLeftTop;
};

}  // namespace sktext::gpu

#endif
