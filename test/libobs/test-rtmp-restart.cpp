#include <catch2/catch_test_macros.hpp>

#include <obs.hpp>

#include <atomic>
#include <chrono>
#include <climits>
#include <memory>
#include <string>
#include <thread>

extern "C" bool test_rtmp_connecting(obs_output_t *output);
extern "C" bool test_rtmp_has_bitrate_targets(obs_output_t *output, long primary, long secondary);

namespace {
struct ObsShutdownGuard {
	~ObsShutdownGuard() { obs_shutdown(); }
};

void registerEncoder(const char *id, const char *codec, obs_encoder_type type)
{
	obs_encoder_info encoder{};
	encoder.id = id;
	encoder.type = type;
	encoder.codec = codec;
	if (type == OBS_ENCODER_VIDEO) {
		encoder.caps = OBS_ENCODER_CAP_DYN_BITRATE | OBS_ENCODER_CAP_MULTITRACK_DYN_BITRATE;
	}
	encoder.get_name = [](void *) {
		return "RTMP restart test encoder";
	};
	encoder.create = [](obs_data_t *, obs_encoder_t *instance) -> void * {
		return instance;
	};
	encoder.destroy = [](void *) {
	};
	encoder.encode = [](void *, encoder_frame *, encoder_packet *, bool *received) {
		*received = false;
		return true;
	};
	encoder.get_frame_size = [](void *) -> size_t {
		return 1024;
	};
	obs_register_encoder(&encoder);
}

TEST_CASE("RTMP initializes dynamic bitrate targets for each connection", "[output][rtmp]")
{
	REQUIRE(obs_startup("en-US", nullptr, nullptr));
	ObsShutdownGuard shutdown;
	obs_module_t *module = nullptr;
	REQUIRE(obs_open_module(&module, OBS_TEST_RTMP_MODULE, OBS_TEST_RTMP_DATA_PATH) == MODULE_SUCCESS);
	REQUIRE(obs_init_module(module));

	obs_service_info serviceInfo{};
	serviceInfo.id = "rtmp_restart_test";
	serviceInfo.get_name = [](void *) {
		return "RTMP restart test service";
	};
	serviceInfo.create = [](obs_data_t *, obs_service_t *service) -> void * {
		return service;
	};
	serviceInfo.destroy = [](void *) {
	};
	serviceInfo.get_protocol = [](void *) {
		return "RTMP";
	};
	serviceInfo.get_connect_info = [](void *, uint32_t) {
		return "";
	};
	obs_register_service(&serviceInfo);

	obs_audio_info audio{48000, SPEAKERS_STEREO};
	REQUIRE(obs_reset_audio(&audio));
	video_output_info videoInfo{};
	videoInfo.name = "RTMP restart video";
	videoInfo.format = VIDEO_FORMAT_NV12;
	videoInfo.width = videoInfo.height = 16;
	videoInfo.fps_num = 30;
	videoInfo.fps_den = 1;
	videoInfo.cache_size = 1;
	videoInfo.colorspace = VIDEO_CS_709;
	video_t *rawVideo = nullptr;
	REQUIRE(video_output_open(&rawVideo, &videoInfo) == VIDEO_OUTPUT_SUCCESS);
	std::unique_ptr<video_t, decltype(&video_output_close)> video(rawVideo, video_output_close);

	registerEncoder("rtmp_restart_h264", "h264", OBS_ENCODER_VIDEO);
	registerEncoder("rtmp_restart_av1", "av1", OBS_ENCODER_VIDEO);
	registerEncoder("rtmp_restart_aac", "aac", OBS_ENCODER_AUDIO);
	OBSDataAutoRelease primarySettings = obs_data_create();
	OBSDataAutoRelease secondarySettings = obs_data_create();
	obs_data_set_int(primarySettings, "bitrate", 4000);
	obs_data_set_int(secondarySettings, "bitrate", 1000);
	OBSEncoderAutoRelease primary =
		obs_video_encoder_create("rtmp_restart_h264", "primary", primarySettings, nullptr);
	OBSEncoderAutoRelease secondary =
		obs_video_encoder_create("rtmp_restart_av1", "secondary", secondarySettings, nullptr);
	OBSEncoderAutoRelease audioEncoder = obs_audio_encoder_create("rtmp_restart_aac", "audio", nullptr, 0, nullptr);
	OBSServiceAutoRelease service = obs_service_create(serviceInfo.id, "service", nullptr, nullptr);
	OBSDataAutoRelease outputSettings = obs_data_create();
	obs_data_set_bool(outputSettings, "dyn_bitrate", true);
	OBSOutputAutoRelease output = obs_output_create("rtmp_output", "restart", outputSettings, nullptr);
	REQUIRE(primary);
	REQUIRE(secondary);
	REQUIRE(audioEncoder);
	REQUIRE(service);
	REQUIRE(output);
	obs_encoder_set_video(primary, video.get());
	obs_encoder_set_video(secondary, video.get());
	obs_encoder_set_audio(audioEncoder, obs_get_audio());
	obs_output_set_service(output, service);
	obs_output_set_video_encoder2(output, primary, 0);
	obs_output_set_video_encoder2(output, secondary, 1);
	obs_output_set_audio_encoder(output, audioEncoder, 0);
	std::atomic_int stopCode{};
	OBSSignal stopped(
		obs_output_get_signal_handler(output), "stop",
		[](void *data, calldata_t *params) {
			*static_cast<std::atomic_int *>(data) = static_cast<int>(calldata_int(params, "code"));
		},
		&stopCode);
	const auto start = [&](const char *targets = nullptr) {
		if (targets) {
			OBSDataAutoRelease settings = obs_data_create();
			obs_data_set_string(settings, "interpolation_table_data", targets);
			obs_output_update(output, settings);
		}
		stopCode = OBS_OUTPUT_SUCCESS;
		REQUIRE(obs_output_start(output));
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (test_rtmp_connecting(output) && std::chrono::steady_clock::now() < deadline) {
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		REQUIRE_FALSE(test_rtmp_connecting(output));
		REQUIRE(stopCode.load() == OBS_OUTPUT_BAD_PATH);
	};

	SECTION("Restarting RTMP rebuilds the track configuration after removing an AV1 encoder")
	{
		start();
		REQUIRE(test_rtmp_has_bitrate_targets(output, 4000, 1000));
		obs_output_set_video_encoder2(output, nullptr, 1);
		start();
		CHECK(test_rtmp_has_bitrate_targets(output, 4000, 0));
	}

	SECTION("Valid custom targets replace the default bitrates")
	{
		start("[[0,3500],[0,800]]");
		CHECK(test_rtmp_has_bitrate_targets(output, 3500, 800));
	}

	SECTION("Missing custom targets fall back to both encoders' default bitrates")
	{
		SECTION("The first encoder has no targets")
		{
			start("[[],[0,800]]");
		}
		SECTION("The second encoder is missing its final target")
		{
			start("[[0,3500],[0]]");
		}
		CHECK(test_rtmp_has_bitrate_targets(output, 4000, 1000));
	}

	SECTION("A non-integer custom target falls back to both encoders' default bitrates")
	{
		start(R"([[0,3500],[0,"800"]])");
		CHECK(test_rtmp_has_bitrate_targets(output, 4000, 1000));
	}

	SECTION("A negative custom target falls back to both encoders' default bitrates")
	{
		start("[[0,3500],[0,-1]]");
		CHECK(test_rtmp_has_bitrate_targets(output, 4000, 1000));
	}

	SECTION("Custom targets whose total exceeds the bitrate range fall back to the defaults")
	{
		const std::string targets = "[[0," + std::to_string(LONG_MAX) + "],[0,1]]";
		start(targets.c_str());
		CHECK(test_rtmp_has_bitrate_targets(output, 4000, 1000));
	}
}
} // namespace
