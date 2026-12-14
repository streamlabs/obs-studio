#include <catch2/catch_test_macros.hpp>

#include "../../plugins/recording-split.h"
#include <util/dstr.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

namespace {
namespace fs = std::filesystem;

struct RecordingDirectory {
	fs::path path = fs::temp_directory_path() / ("obs.split-" + std::to_string(os_gettime_ns()));

	RecordingDirectory() { REQUIRE(fs::create_directory(path)); }
	~RecordingDirectory()
	{
		std::error_code ec;
		fs::remove_all(path, ec);
	}
};

TEST_CASE("Recording splits preserve completed segments when names repeat", "[output][recording]")
{
	RecordingDirectory directory;
	std::unique_ptr<signal_handler_t, decltype(&signal_handler_destroy)> handler(signal_handler_create(),
										     signal_handler_destroy);
	REQUIRE(handler);
	REQUIRE(signal_handler_add(handler.get(), RESOLVE_SPLIT_FILE_SIGNAL));

	const auto split = [&](const char *name, bool space) {
		DStr path;
		dstr_copy(path, (directory.path / name).generic_u8string().c_str());
		select_split_filename(handler.get(), path, space);
		return fs::u8path(path->array);
	};

	SECTION("No host resolver")
	{
		const auto first = directory.path / "clip.mkv";
		REQUIRE(split("clip.mkv", false) == first);
		REQUIRE(std::ofstream(first).good());
		const auto second = split("clip.mkv", false);
		REQUIRE(second == directory.path / "clip_2.mkv");
		REQUIRE(std::ofstream(second).good());
		CHECK(split("clip.mkv", false) == directory.path / "clip_3.mkv");
		CHECK(split("clip.mkv", true) == directory.path / "clip (2).mkv");
		REQUIRE(std::ofstream(directory.path / "clip").good());
		CHECK(split("clip", false) == directory.path / "clip_2");
	}

	SECTION("The host can reserve a path or decline to resolve it")
	{
		struct Request {
			bool overwrite = true;
			std::string proposed;
			std::string resolved;
		} request;
		const auto resolve = [](void *data, calldata_t *cd) {
			auto &req = *static_cast<Request *>(data);
			calldata_get_bool(cd, "allow_overwrite", &req.overwrite);
			req.proposed = calldata_string(cd, "proposed_file");
			calldata_set_string(cd, "resolved_file", req.resolved.c_str());
		};
		signal_handler_connect(handler.get(), "resolve_split_file", resolve, &request);
		const auto first = directory.path / "clip.mkv";
		REQUIRE(std::ofstream(first).good());
		CHECK(split("clip.mkv", false) == directory.path / "clip_2.mkv");
		CHECK_FALSE(request.overwrite);
		CHECK(request.proposed == first.generic_u8string());

		const auto reserved = directory.path / "reserved.mkv";
		REQUIRE(std::ofstream(reserved).good());
		request.resolved = reserved.generic_u8string();
		CHECK(split("clip.mkv", false) == reserved);
	}
}
} // namespace
