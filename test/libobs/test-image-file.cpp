#include <catch2/catch_test_macros.hpp>

#include <graphics/image-file.h>
#include <util/bmem.h>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <graphics/half.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#endif

namespace {

class TemporaryImage {
public:
	std::filesystem::path path;

	explicit TemporaryImage(const char *extension, std::string_view contents = {})
	{
		const auto name = "obs-image-file-" +
				  std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
				  extension;
		path = std::filesystem::temp_directory_path() / name;
		std::ofstream file(path, std::ios::binary);
		if (!contents.empty()) {
			file.write(contents.data(), contents.size());
		}
	}

	~TemporaryImage()
	{
		std::error_code error;
		std::filesystem::remove(path, error);
	}
};

using namespace std::string_view_literals;
struct GifFrame {
	std::string_view data;
	bool transparent = false;
};

constexpr GifFrame blackFrame{"\x02\x02\x04\x0a\x00"sv};
constexpr GifFrame whiteFrame{"\x02\x02\x4c\x0a\x00"sv};
constexpr GifFrame emptyFrame{"\x02\x02\x2c\x01\x00"sv};
// The first pixel becomes white before the invalid LZW code. The overlay leaves that pixel transparent.
constexpr GifFrame partialFrame{"\x02\x02\xcc\x0b\x00"sv};
constexpr GifFrame overlayFrame{"\x02\x02\x44\x0a\x00"sv, true};

struct GifImage {
	gs_image_file_ex_t image{};

	explicit GifImage(std::initializer_list<GifFrame> frames, bool loop = false)
	{
		std::string contents{"GIF89a\x02\x00\x01\x00\x80\x00\x00\x00\x00\x00\xff\xff\xff"sv};
		if (loop) {
			contents += "\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00"sv;
		}
		for (const auto &frame : frames) {
			if (frame.transparent) {
				contents += "\x21\xf9\x04\x01\x0a\x00\x00\x00"sv;
			}
			contents += "\x2c\x00\x00\x00\x00\x02\x00\x01\x00\x00"sv;
			contents += frame.data;
		}
		contents += '\x3b';
		TemporaryImage gif(".gif", contents);
		REQUIRE(std::filesystem::file_size(gif.path) == contents.size());
		const auto path = gif.path.u8string();
		gs_image_file_ex_init(&image, reinterpret_cast<const char *>(path.c_str()), GS_IMAGE_ALPHA_PREMULTIPLY);
	}

	~GifImage() { gs_image_file_ex_free(&image); }
	GifImage(const GifImage &) = delete;
	GifImage &operator=(const GifImage &) = delete;
};

#ifdef _WIN32
struct ComApartment {
	HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	~ComApartment()
	{
		if (SUCCEEDED(result)) {
			CoUninitialize();
		}
	}
};

void writeHdrJxr(const std::filesystem::path &path)
{
	using Microsoft::WRL::ComPtr;
	ComPtr<IWICImagingFactory> factory;
	REQUIRE(SUCCEEDED(
		CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
	ComPtr<IWICStream> stream;
	REQUIRE(SUCCEEDED(factory->CreateStream(&stream)));
	REQUIRE(SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));
	ComPtr<IWICBitmapEncoder> encoder;
	REQUIRE(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatWmp, nullptr, &encoder)));
	REQUIRE(SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)));
	ComPtr<IWICBitmapFrameEncode> frame;
	REQUIRE(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)));
	REQUIRE(SUCCEEDED(frame->Initialize(nullptr)));
	REQUIRE(SUCCEEDED(frame->SetSize(1, 1)));
	WICPixelFormatGUID format = GUID_WICPixelFormat64bppRGBAHalf;
	REQUIRE(SUCCEEDED(frame->SetPixelFormat(&format)));
	REQUIRE(IsEqualGUID(format, GUID_WICPixelFormat64bppRGBAHalf));
	half pixel[] = {half_from_float(2.0f), {}, {}, half_from_float(1.0f)};
	REQUIRE(SUCCEEDED(frame->WritePixels(1, sizeof(pixel), sizeof(pixel), reinterpret_cast<BYTE *>(pixel))));
	REQUIRE(SUCCEEDED(frame->Commit()));
	REQUIRE(SUCCEEDED(encoder->Commit()));
}
#endif

} // namespace

TEST_CASE("GIF image loading rejects empty and truncated files without leaking", "[graphics][image]")
{
	for (std::string_view contents : {std::string_view{}, std::string_view{"GIF89a"},
					  std::string_view{"GIF89a\x01\x00\x01\x00\x00\x00\x00", 13}}) {
		TemporaryImage gif(".gif", contents);
		REQUIRE(std::filesystem::file_size(gif.path) == contents.size());

		const long allocations = bnum_allocs();
		gs_image_file_ex_t image{};
		const auto utf8_path = gif.path.u8string();
		gs_image_file_ex_init(&image, reinterpret_cast<const char *>(utf8_path.c_str()),
				      GS_IMAGE_ALPHA_STRAIGHT);
		CHECK_FALSE(image.loaded);
		gs_image_file_ex_free(&image);
		CHECK(bnum_allocs() == allocations);
	}
}

TEST_CASE("GIF image loading accepts a valid animated file", "[graphics][image]")
{
	GifImage gif({blackFrame, whiteFrame});
	CHECK(gif.image.loaded);
	CHECK(gif.image.is_animated_gif);
	CHECK(gif.image.space == GS_CS_SRGB);
}

TEST_CASE("GIF image loading rejects an undecodable first frame without leaking", "[graphics][image]")
{
	const long allocations = bnum_allocs();
	{
		GifImage gif({emptyFrame, whiteFrame});
		CHECK_FALSE(gif.image.loaded);
		CHECK_FALSE(gs_image_file_ex_tick(&gif.image, 150'000'000));
	}
	CHECK(bnum_allocs() == allocations);
}

TEST_CASE("GIF image playback holds the first frame when the remaining frames fail", "[graphics][image]")
{
	const long allocations = bnum_allocs();
	{
		GifImage gif({blackFrame, emptyFrame, emptyFrame});
		REQUIRE(gif.image.loaded);
		REQUIRE(gif.image.is_animated_gif);
		CHECK_FALSE(gs_image_file_ex_tick(&gif.image, 350'000'000));
		CHECK(gif.image.cur_loop == 1);
		CHECK_FALSE(gs_image_file_ex_tick(&gif.image, 100'000'000));
	}
	CHECK(bnum_allocs() == allocations);
}

TEST_CASE("GIF image playback holds the last good frame and resumes after damage", "[graphics][image]")
{
	graphics_t *graphics = nullptr;
	REQUIRE(gs_create(&graphics, OBS_TEST_AUDIO_GRAPHICS_MODULE, 0) == GS_SUCCESS);
	std::unique_ptr<graphics_t, decltype(&gs_destroy)> device(graphics, gs_destroy);
	gs_enter_context(graphics);
	struct LeaveContext {
		~LeaveContext() { gs_leave_context(); }
	} context;

	GifImage gif({blackFrame, partialFrame, overlayFrame, emptyFrame}, true);
	auto &image = gif.image;
	REQUIRE(image.loaded);
	REQUIRE(image.is_animated_gif);
	gs_image_file_ex_init_texture(&image);
	REQUIRE(image.texture);

	std::unique_ptr<gs_stagesurf_t, decltype(&gs_stagesurface_destroy)> surface(
		gs_stagesurface_create(2, 1, GS_RGBA), gs_stagesurface_destroy);
	REQUIRE(surface);
	using Pixels = std::array<uint8_t, 8>;
	const Pixels black{0, 0, 0, 255, 0, 0, 0, 255};
	const Pixels blackWhite{0, 0, 0, 255, 255, 255, 255, 255};
	auto checkTexture = [&](const Pixels &expected) {
		gs_stage_texture(surface.get(), image.texture);
		uint8_t *data = nullptr;
		uint32_t stride = 0;
		REQUIRE(gs_stagesurface_map(surface.get(), &data, &stride));
		Pixels result;
		std::memcpy(result.data(), data, result.size());
		gs_stagesurface_unmap(surface.get());
		CHECK(result == expected);
	};
	auto advance = [&](uint64_t elapsed, bool changed, const Pixels &expected) {
		CAPTURE(elapsed, image.cur_frame);
		CHECK(gs_image_file_ex_tick(&image, elapsed) == changed);
		gs_image_file_ex_update_texture(&image);
		checkTexture(expected);
	};

	checkTexture(black);
	advance(150'000'000, false, black);
	advance(100'000'000, true, blackWhite);
	advance(100'000'000, false, blackWhite);
	advance(100'000'000, true, black);

	// A slow tick can land on a damaged frame without ever displaying the good frame before it.
	advance(300'000'000, true, blackWhite);
	image.cur_frame = 0;
	image.cur_time = 0;
	image.cur_loop = 0;
	gs_image_file_ex_update_texture(&image);
	checkTexture(black);
}

#ifdef _WIN32
TEST_CASE("HDR JPEG XR image loading preserves the scRGB color space", "[graphics][image][windows]")
{
	ComApartment com;
	REQUIRE(SUCCEEDED(com.result));
	TemporaryImage jxr(".jxr");
	writeHdrJxr(jxr.path);

	gs_image_file_ex_t image{};
	const auto utf8_path = jxr.path.u8string();
	gs_image_file_ex_init(&image, reinterpret_cast<const char *>(utf8_path.c_str()), GS_IMAGE_ALPHA_PREMULTIPLY);
	CHECK(image.loaded);
	CHECK(image.format == GS_RGBA16F);
	CHECK(image.space == GS_CS_709_SCRGB);
	gs_image_file_ex_free(&image);
}
#endif
