#include <catch2/catch_test_macros.hpp>

#include "../../shared/media-playback/media-playback/decode.h"

#include <algorithm>
#include <vector>

namespace {

struct DecoderAttempts : mp_decode {
	explicit DecoderAttempts(const AVCodec *preferred) : mp_decode{} { codec = preferred; }

	const AVCodec *available = nullptr;
	const AVCodec *outOfMemory = nullptr;
	bool hardware = false;
	std::vector<const AVCodec *> attempted;

	static int open(mp_decode *decode, bool hw)
	{
		auto &self = *static_cast<DecoderAttempts *>(decode);
		CHECK(hw == self.hardware);
		self.attempted.push_back(self.codec);
		if (self.codec == self.outOfMemory) {
			return AVERROR(ENOMEM);
		}
		return self.codec == self.available ? 0 : AVERROR(ENODEV);
	}
};

TEST_CASE("Windows Media Source tries installed HEVC decoders until one opens", "[media][hevc]")
{
	const AVCodec *amf = avcodec_find_decoder_by_name("hevc_amf");
	const AVCodec *cuvid = avcodec_find_decoder_by_name("hevc_cuvid");
	if (!amf || !cuvid) {
		SKIP("Requires an FFmpeg build with both AMF and CUVID decoders");
	}

	std::vector<const AVCodec *> order{amf};
	void *iter = nullptr;
	while (const AVCodec *codec = av_codec_iterate(&iter)) {
		if (codec != amf && codec->id == AV_CODEC_ID_HEVC && av_codec_is_decoder(codec)) {
			order.push_back(codec);
		}
	}

	SECTION("A working preferred decoder is kept")
	{
		DecoderAttempts attempts(amf);
		attempts.available = amf;
		CHECK(mp_open_decoder(&attempts, false, DecoderAttempts::open) == 0);
		CHECK(attempts.attempted == std::vector<const AVCodec *>{amf});
	}

	SECTION("CUVID can open after AMF fails with either hardware preference")
	{
		order.erase(std::find(order.begin(), order.end(), cuvid) + 1, order.end());
		for (bool hw : {false, true}) {
			DecoderAttempts attempts(amf);
			attempts.hardware = hw;
			attempts.available = cuvid;
			CHECK(mp_open_decoder(&attempts, hw, DecoderAttempts::open) == 0);
			CHECK(attempts.attempted == order);
			CHECK(attempts.codec == cuvid);
		}
	}

	SECTION("Exhaustion tries each matching decoder once in registration order")
	{
		DecoderAttempts attempts(amf);
		CHECK(mp_open_decoder(&attempts, false, DecoderAttempts::open) == AVERROR(ENODEV));
		CHECK(attempts.attempted == order);
	}

	SECTION("Out of memory stops the search")
	{
		for (const AVCodec *candidate : {amf, cuvid}) {
			DecoderAttempts attempts(amf);
			attempts.outOfMemory = candidate;
			REQUIRE(mp_open_decoder(&attempts, false, DecoderAttempts::open) == AVERROR(ENOMEM));
			const auto end = std::find(order.begin(), order.end(), candidate) + 1;
			CHECK(attempts.attempted == std::vector<const AVCodec *>(order.begin(), end));
		}
	}
}

TEST_CASE("Windows Media Source keeps the selected decoder for other codecs", "[media][hevc]")
{
	for (AVCodecID id : {AV_CODEC_ID_H264, AV_CODEC_ID_VP8, AV_CODEC_ID_VP9}) {
		const AVCodec *preferred = avcodec_find_decoder(id);
		REQUIRE(preferred);
		DecoderAttempts attempts(preferred);
		CHECK(mp_open_decoder(&attempts, false, DecoderAttempts::open) == AVERROR(ENODEV));
		CHECK(attempts.attempted == std::vector<const AVCodec *>{preferred});
	}
}

} // namespace
