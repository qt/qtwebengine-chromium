/*
* Copyright 2023 Google LLC
*
* Use of this source code is governed by a BSD-style license that can be
* found in the LICENSE file.
*/
#include "include/core/SkM44.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPoint.h"
#include "include/core/SkScalar.h"
#include "include/core/SkSpan.h"
#include "src/base/SkVx.h"
#include "src/base/SkZip.h"
#include "src/gpu/AtlasTypes.h"
#include "src/gpu/BufferWriter.h"
#include "src/gpu/graphite/DrawWriter.h"
#include "src/gpu/graphite/geom/Rect.h"
#include "src/gpu/graphite/geom/Transform.h"
#include "src/text/gpu/Glyph.h"
#include "src/text/gpu/VertexFiller.h"

#include <cstdint>
#include <optional>
#include <tuple>

namespace sktext::gpu {

struct AtlasPt {
    uint16_t u;
    uint16_t v;
};

void VertexFiller::fillInstanceData(skgpu::graphite::DrawWriter* dw,
                                    int offset, int count,
                                    unsigned short flags,
                                    skvx::uint2 ssboIndex,
                                    SkSpan<const Glyph*> glyphs,
                                    SkScalar depth) const {
    auto quadData = [&]() {
        return SkMakeZip(glyphs.subspan(offset, count),
                         fLeftTop.subspan(offset, count));
    };

    skgpu::graphite::DrawWriter::Instances instances{*dw, {}, {}, 4};
    instances.reserve(count);
    // Need to send width, height, uvPos, xyPos, and strikeToSourceScale
    // pre-transform coords = (s*w*b_x + t_x, s*h*b_y + t_y)
    // where (b_x, b_y) are the vertexID coords
    for (auto [glyph, leftTop]: quadData()) {
        auto[al, at, ar, ab] = glyph->fAtlasLocator.getUVs();
        instances.append(1) << AtlasPt{uint16_t(ar-al), uint16_t(ab-at)}
                            << AtlasPt{uint16_t(al & 0x1fff), at}
                            << leftTop << /*index=*/uint16_t(al >> 13) << flags
                            << 1.0f
                            << depth << ssboIndex;
    }
}

using Rect = skgpu::graphite::Rect;
using Transform = skgpu::graphite::Transform;

std::tuple<Rect, Transform> VertexFiller::boundsAndDeviceMatrix(const Transform& localToDevice,
                                                                SkPoint drawOrigin,
                                                                bool supportBilerpAtlas) const {
    // Compute the positionMatrix exactly as it was computed when the glyphs were created, so
    // that drawing with an unchanged matrix yields a zero offset. The baked-in matrix differs from
    // the current positionMatrix by a translation if the upper 2x2 remains the same, and there's
    // no perspective. Since there's no projection, Z is irrelevant, so it's okay that
    // fCreationMatrix is an SkMatrix and has discarded the 3rd row/col, and can ignore those
    // values in localToDevice.
    SkMatrix positionMatrix = localToDevice;
    positionMatrix.preTranslate(drawOrigin.x(), drawOrigin.y());

    if (auto [directDrawCompatible, offset] = CanUseDirect(fCreationMatrix, positionMatrix);
        directDrawCompatible) {
        // The offset is a bounded integer, which means the generated mask can be accessed
        // without changing how texels would be sampled.
        return {Rect(fCreationBounds), Transform(SkM44::Translate(offset.x(), offset.y()))};
    }

    if (fCanDrawDirect && !supportBilerpAtlas) {
        // Direct-mask glyphs have no padding in the atlas when atlas bilerp is unsupported.
        // Drawing with a fractional translation or non-identical matrix causes sampling
        // outside the glyph's atlas bounds, leaking neighboring atlas texels.
        return {Rect(SkRect::MakeEmpty()), Transform::Identity()};
    }

    // Otherwise compute the relative transformation from fCreationMatrix to positionMatrix. If
    // fCreationMatrix is not invertible, return empty bounds so the draw is dropped.
    const std::optional<SkMatrix> inverse = fCreationMatrix.invert();
    if (!inverse) {
        return {Rect(SkRect::MakeEmpty()), Transform::Identity()};
    }
    return {Rect(fCreationBounds), Transform(SkM44(SkMatrix::Concat(positionMatrix, *inverse)))};
}

}  // namespace sktext::gpu
