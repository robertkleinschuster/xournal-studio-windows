#pragma once

#include "Bitmaps.h"

#include <array>
#include <span>

namespace xournal::app::DarkPdf
{
    /// The corners of an area that keeps its colors (a picture of the PDF page).
    using Quad = std::array<Point, 4>;

    /// Display-only luma reversal, with hue and alpha retained where the output gamut permits. The pixels inside
    /// `keep` (pixel coordinates) stay as they are.
    void Recolor(CpuBitmap& bitmap, std::span<Quad const> keep = {});

    /// The areas as one geometry, scaled by `scaleX`, `scaleY`; nothing for no areas.
    Microsoft::WRL::ComPtr<ID2D1Geometry> Geometry(ID2D1Factory* factory, std::span<Quad const> areas, double scaleX, double scaleY);

    class Drawing
    {
    public:
        /// Draws `bitmap` into `dest` with reversed luma; inside `keep` (same coordinates as `dest`) in its own colors.
        void Draw(ID2D1DeviceContext* dc, ID2D1Bitmap* bitmap, D2D1_RECT_F dest,
            D2D1_INTERPOLATION_MODE interpolation, ID2D1Geometry* keep = nullptr);

    private:
        Microsoft::WRL::ComPtr<ID2D1Device> device;
        Microsoft::WRL::ComPtr<ID2D1Effect> matrix;
    };
}
