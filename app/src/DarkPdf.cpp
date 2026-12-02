#include "DarkPdf.h"

#include "DarkColors.h"
#include "xournal/base/Error.h"

#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace xournal::app::DarkPdf
{
    namespace
    {
        constexpr float Red = 0.2126f, Green = 0.7152f, Blue = 0.0722f;
        constexpr float Contrast = 1.80f;
        constexpr float Offset(unsigned channel) { return Contrast - 1 + channel / 255.0f; }

        class RestoreTransform
        {
        public:
            explicit RestoreTransform(ID2D1DeviceContext* dc) : dc(dc) { dc->GetTransform(&value); }
            ~RestoreTransform() { dc->SetTransform(value); }
            D2D1_MATRIX_3X2_F value{};

        private:
            ID2D1DeviceContext* dc;
        };
    }

    namespace
    {
        // The pixels whose centers lie inside one of the (convex) quads.
        std::vector<bool> Covered(UINT width, UINT height, std::span<Quad const> quads)
        {
            std::vector<bool> covered(static_cast<size_t>(width) * height);
            for (auto const& quad : quads)
            {
                double left = quad[0].x, right = left, top = quad[0].y, bottom = top;
                for (auto p : quad)
                {
                    left = std::min(left, p.x), right = std::max(right, p.x);
                    top = std::min(top, p.y), bottom = std::max(bottom, p.y);
                }
                if (!(right > 0) || !(bottom > 0) || !(left < width) || !(top < height)) continue;
                UINT x0 = static_cast<UINT>(std::max(0.0, std::floor(left))), x1 = static_cast<UINT>(std::min<double>(width, std::ceil(right)));
                UINT y0 = static_cast<UINT>(std::max(0.0, std::floor(top))), y1 = static_cast<UINT>(std::min<double>(height, std::ceil(bottom)));
                for (UINT y = y0; y < y1; ++y)
                {
                    for (UINT x = x0; x < x1; ++x)
                    {
                        // Inside: on the same side of all four edges (either winding).
                        bool positive = false, negative = false;
                        for (size_t i = 0; i < quad.size(); ++i)
                        {
                            Point a = quad[i], b = quad[(i + 1) % quad.size()];
                            double side = (b.x - a.x) * (y + 0.5 - a.y) - (b.y - a.y) * (x + 0.5 - a.x);
                            positive = positive || side > 0;
                            negative = negative || side < 0;
                        }
                        if (positive != negative) covered[static_cast<size_t>(y) * width + x] = true;
                    }
                }
            }
            return covered;
        }
    }

    Microsoft::WRL::ComPtr<ID2D1Geometry> Geometry(ID2D1Factory* factory, std::span<Quad const> areas, double scaleX, double scaleY)
    {
        if (areas.empty()) return nullptr;
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        Check("CreatePathGeometry (PDF pictures)", factory->CreatePathGeometry(&path));
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        Check("ID2D1PathGeometry::Open (PDF pictures)", path->Open(&sink));
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        for (auto const& quad : areas)
        {
            // One winding for all, so overlapping pictures add up.
            double area = 0;
            for (size_t i = 0; i < quad.size(); ++i)
            {
                Point a = quad[i], b = quad[(i + 1) % quad.size()];
                area += a.x * b.y - b.x * a.y;
            }
            auto at = [&](size_t i) {
                Point p = quad[area < 0 ? quad.size() - 1 - i : i];
                return D2D1::Point2F(static_cast<float>(p.x * scaleX), static_cast<float>(p.y * scaleY));
            };
            sink->BeginFigure(at(0), D2D1_FIGURE_BEGIN_FILLED);
            for (size_t i = 1; i < quad.size(); ++i) sink->AddLine(at(i));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        Check("ID2D1GeometrySink::Close (PDF pictures)", sink->Close());
        return path;
    }

    void Recolor(CpuBitmap& bitmap, std::span<Quad const> keep)
    {
        auto& pixels = bitmap.pixels;
        std::vector<bool> kept;
        if (!keep.empty()) kept = Covered(bitmap.width, bitmap.height, keep);
        for (size_t i = 0; i + 3 < pixels.size(); i += 4)
        {
            if (i / 4 < kept.size() && kept[i / 4]) continue;
            float alpha = pixels[i + 3];
            float luma = Red * pixels[i + 2] + Green * pixels[i + 1] + Blue * pixels[i];
            float shift = -Contrast * luma;
            auto channel = [&](float value, unsigned sheet) {
                return static_cast<std::uint8_t>(std::lround(std::clamp(value + shift + Offset(sheet) * alpha, 0.0f, alpha)));
            };
            pixels[i] = channel(pixels[i], DarkColors::Sheet.b);
            pixels[i + 1] = channel(pixels[i + 1], DarkColors::Sheet.g);
            pixels[i + 2] = channel(pixels[i + 2], DarkColors::Sheet.r);
        }
    }

    void Drawing::Draw(ID2D1DeviceContext* dc, ID2D1Bitmap* bitmap, D2D1_RECT_F dest,
        D2D1_INTERPOLATION_MODE interpolation, ID2D1Geometry* keep)
    {
        Microsoft::WRL::ComPtr<ID2D1Device> current;
        dc->GetDevice(&current);
        if (!matrix || current.Get() != device.Get())
        {
            Microsoft::WRL::ComPtr<ID2D1Effect> effect;
            Check("CreateEffect(ColorMatrix)", dc->CreateEffect(CLSID_D2D1ColorMatrix, &effect));
            constexpr float r = -Contrast * Red, g = -Contrast * Green, b = -Contrast * Blue;
            constexpr D2D1_MATRIX_5X4_F colors{
                1 + r, r, r, 0, g, 1 + g, g, 0, b, b, 1 + b, 0, 0, 0, 0, 1,
                Offset(DarkColors::Sheet.r), Offset(DarkColors::Sheet.g), Offset(DarkColors::Sheet.b), 0
            };
            Check("ColorMatrix: matrix", effect->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, colors));
            Check("ColorMatrix: clamp", effect->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE));
            device = std::move(current);
            matrix = std::move(effect);
        }

        {
            D2D1_SIZE_F size = bitmap->GetSize();
            RestoreTransform restore(dc);
            dc->SetTransform(D2D1::Matrix3x2F::Scale((dest.right - dest.left) / size.width,
                (dest.bottom - dest.top) / size.height) * D2D1::Matrix3x2F::Translation(dest.left, dest.top) * restore.value);
            matrix->SetInput(0, bitmap);
            dc->DrawImage(matrix.Get(), nullptr, nullptr, interpolation);
            matrix->SetInput(0, nullptr);
        }
        if (!keep) return;
        // The same bitmap once more, in its own colors, where the pictures are (Direct2D manages the layer).
        dc->PushLayer(D2D1::LayerParameters1(dest, keep), nullptr);
        dc->DrawBitmap(bitmap, dest, 1.0f, interpolation);
        dc->PopLayer();
    }
}
