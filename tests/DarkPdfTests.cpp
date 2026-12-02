#include "DarkPdf.h"
#include "DarkColors.h"

#include <gtest/gtest.h>

#include <d2d1_1helper.h>
#include <d3d11.h>

#include <array>
#include <vector>

using namespace xournal::app;

TEST(DarkPdf, ReversesLumaAndKeepsTransparencyAndColor)
{
    CpuBitmap bitmap{ 4, 1, { 255, 255, 255, 255, 0, 0, 0, 128, 0, 0, 0, 0, 40, 80, 140, 255 } };
    DarkPdf::Recolor(bitmap);
    auto const& pixels = bitmap.pixels;
    EXPECT_EQ(pixels[0], DarkColors::Sheet.b);
    EXPECT_EQ(pixels[1], DarkColors::Sheet.g);
    EXPECT_EQ(pixels[2], DarkColors::Sheet.r);
    EXPECT_EQ(pixels[3], 255);
    EXPECT_GT(pixels[4], 100);
    EXPECT_LE(pixels[4], pixels[7]);
    EXPECT_EQ(pixels[7], 128);
    EXPECT_EQ(std::vector<std::uint8_t>(pixels.begin() + 8, pixels.begin() + 12), (std::vector<std::uint8_t>{ 0, 0, 0, 0 }));
    EXPECT_GT(pixels[14], pixels[13]);
    EXPECT_GT(pixels[13], pixels[12]);
}

TEST(DarkPdf, PicturesKeepTheirColors)
{
    // 4 x 4 white pixels; a picture over the pixels (1, 1)-(3, 3), its corners given clockwise and counter-clockwise.
    for (DarkPdf::Quad quad : { DarkPdf::Quad{ { { 1, 1 }, { 3, 1 }, { 3, 3 }, { 1, 3 } } },
             DarkPdf::Quad{ { { 1, 3 }, { 3, 3 }, { 3, 1 }, { 1, 1 } } } })
    {
        CpuBitmap bitmap{ 4, 4, std::vector<std::uint8_t>(64, 255) };
        DarkPdf::Recolor(bitmap, std::array<DarkPdf::Quad, 1>{ quad });
        for (unsigned y = 0; y < 4; ++y)
        {
            for (unsigned x = 0; x < 4; ++x)
            {
                bool inside = x >= 1 && x < 3 && y >= 1 && y < 3;
                EXPECT_EQ(bitmap.pixels[(y * 4 + x) * 4 + 1], inside ? 255 : DarkColors::Sheet.g) << x << "," << y;
            }
        }
    }
    // A picture partly off the bitmap, and one of no area.
    CpuBitmap bitmap{ 2, 1, std::vector<std::uint8_t>(8, 255) };
    DarkPdf::Recolor(bitmap, std::array{ DarkPdf::Quad{ { { -5, -5 }, { 1, -5 }, { 1, 5 }, { -5, 5 } } },
        DarkPdf::Quad{ { { 1, 0 }, { 2, 0 }, { 2, 0 }, { 1, 0 } } } });
    EXPECT_EQ(bitmap.pixels[1], 255);
    EXPECT_EQ(bitmap.pixels[5], DarkColors::Sheet.g);
}

// The drawing on screen: Direct2D on the software device (WARP), read back.
TEST(DarkPdf, DrawingKeepsThePicturesColors)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Device> d3d;
    ASSERT_HRESULT_SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr));
    ComPtr<IDXGIDevice> dxgi;
    ASSERT_HRESULT_SUCCEEDED(d3d.As(&dxgi));
    ComPtr<ID2D1Factory1> factory;
    ASSERT_HRESULT_SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
    ComPtr<ID2D1Device> device;
    ASSERT_HRESULT_SUCCEEDED(factory->CreateDevice(dxgi.Get(), &device));
    ComPtr<ID2D1DeviceContext> dc;
    ASSERT_HRESULT_SUCCEEDED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc));

    constexpr UINT side = 4;
    auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    ComPtr<ID2D1Bitmap1> target, page, readable;
    ASSERT_HRESULT_SUCCEEDED(dc->CreateBitmap({ side, side }, nullptr, 0,
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format), &target));
    std::vector<std::uint8_t> white(side * side * 4, 255);
    ASSERT_HRESULT_SUCCEEDED(dc->CreateBitmap({ side, side }, white.data(), side * 4,
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, format), &page));
    ASSERT_HRESULT_SUCCEEDED(dc->CreateBitmap({ side, side }, nullptr, 0,
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format), &readable));

    // A picture over the middle 2 x 2 pixels, given as fractions of the page.
    DarkPdf::Quad picture{ { { 0.25, 0.25 }, { 0.75, 0.25 }, { 0.75, 0.75 }, { 0.25, 0.75 } } };
    EXPECT_EQ(DarkPdf::Geometry(factory.Get(), {}, side, side), nullptr);
    auto keep = DarkPdf::Geometry(factory.Get(), std::array<DarkPdf::Quad, 1>{ picture }, side, side);
    ASSERT_NE(keep, nullptr);

    DarkPdf::Drawing drawing;
    dc->SetTarget(target.Get());
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    drawing.Draw(dc.Get(), page.Get(), { 0, 0, side, side }, D2D1_INTERPOLATION_MODE_LINEAR, keep.Get());
    ASSERT_HRESULT_SUCCEEDED(dc->EndDraw());
    ASSERT_HRESULT_SUCCEEDED(readable->CopyFromBitmap(nullptr, target.Get(), nullptr));
    D2D1_MAPPED_RECT mapped{};
    ASSERT_HRESULT_SUCCEEDED(readable->Map(D2D1_MAP_OPTIONS_READ, &mapped));
    for (UINT y = 0; y < side; ++y)
    {
        for (UINT x = 0; x < side; ++x)
        {
            bool inside = x >= 1 && x < 3 && y >= 1 && y < 3;
            auto const* pixel = mapped.bits + y * mapped.pitch + x * 4;
            EXPECT_NEAR(pixel[1], inside ? 255 : DarkColors::Sheet.g, 1) << x << "," << y;
            EXPECT_NEAR(pixel[2], inside ? 255 : DarkColors::Sheet.r, 1) << x << "," << y;
        }
    }
    ASSERT_HRESULT_SUCCEEDED(readable->Unmap());
}

