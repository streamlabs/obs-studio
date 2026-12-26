#include <catch2/catch_test_macros.hpp>

#include <util/platform.h>

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {

class TestFiles {
public:
	std::filesystem::path root;

	TestFiles()
	{
		std::string pattern = (std::filesystem::temp_directory_path() / "obs-path-safe-XXXXXX").string();
		if (mkdtemp(pattern.data()))
			root = pattern;
	}

	~TestFiles()
	{
		if (root.empty())
			return;
		// remove_all removes links themselves and does not recurse through them.
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	}
};

} // namespace

TEST_CASE("Path safety check reports why a path was rejected", "[util][file][posix]")
{
	TestFiles files;
	REQUIRE_FALSE(files.root.empty());
	std::ofstream(files.root / "target.bin", std::ios::binary) << "x";

	CHECK(os_is_path_safe(files.root.c_str()));
	CHECK(os_is_path_safe((files.root.string() + "/").c_str()));
	errno = 0;
	CHECK_FALSE(os_is_path_safe((files.root / "missing").c_str()));
	CHECK(errno == ENOENT);
	errno = 0;
	CHECK_FALSE(os_is_path_safe((files.root / "target.bin").c_str()));
	CHECK(errno == ENOTDIR);
	errno = 0;
	CHECK_FALSE(os_is_path_safe(""));
	CHECK(errno == EINVAL);

	CHECK(os_check_path_safe(files.root.c_str()) == 0);
	CHECK(os_check_path_safe((files.root / "missing").c_str()) == ENOENT);
	CHECK(os_check_path_safe((files.root / "missing" / "deeper").c_str()) == ENOENT);
	CHECK(os_check_path_safe((files.root / "target.bin").c_str()) == ENOTDIR);
	CHECK(os_check_path_safe((files.root / "target.bin" / "deeper").c_str()) == ENOTDIR);
	CHECK(os_check_path_safe("") == EINVAL);
	CHECK(os_check_path_safe(nullptr) == EINVAL);
}

// Unlike Windows, symbolic links are ordinary here (/tmp is one on macOS), so they are followed.
TEST_CASE("Path safety check follows symbolic links", "[util][file][posix]")
{
	TestFiles files;
	REQUIRE_FALSE(files.root.empty());
	const auto target = files.root / "target";
	REQUIRE(std::filesystem::create_directory(target));
	std::ofstream(files.root / "target.bin", std::ios::binary) << "x";

	std::filesystem::create_directory_symlink(target, files.root / "linked-dir");
	std::filesystem::create_symlink(files.root / "target.bin", files.root / "linked.bin");
	std::filesystem::create_directory_symlink(files.root / "missing", files.root / "dangling");

	CHECK(os_check_path_safe((files.root / "linked-dir").c_str()) == 0);
	CHECK(os_check_path_safe((files.root / "linked.bin").c_str()) == ENOTDIR);
	CHECK(os_check_path_safe((files.root / "dangling").c_str()) == ENOENT);
}
