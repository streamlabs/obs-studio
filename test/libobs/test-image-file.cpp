#include <catch2/catch_test_macros.hpp>

#include <graphics/image-file.h>
#include <util/bmem.h>

#include <chrono>
#include <filesystem>
#include <fstream>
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
	constexpr char valid_gif[] = "GIF89a"
				     "\x01\x00\x01\x00\x80\x00\x00"
				     "\x00\x00\x00\xff\xff\xff"
				     "\x2c\x00\x00\x00\x00\x01\x00\x01\x00\x00"
				     "\x02\x02\x44\x01\x00"
				     "\x2c\x00\x00\x00\x00\x01\x00\x01\x00\x00"
				     "\x02\x02\x44\x01\x00\x3b";
	TemporaryImage gif(".gif", std::string_view(valid_gif, sizeof(valid_gif) - 1));
	REQUIRE(std::filesystem::file_size(gif.path) == sizeof(valid_gif) - 1);

	gs_image_file_ex_t image{};
	const auto utf8_path = gif.path.u8string();
	gs_image_file_ex_init(&image, reinterpret_cast<const char *>(utf8_path.c_str()), GS_IMAGE_ALPHA_STRAIGHT);
	CHECK(image.loaded);
	CHECK(image.is_animated_gif);
	CHECK(image.space == GS_CS_SRGB);
	gs_image_file_ex_free(&image);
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
