#include "../../frontend/utility/win-dll-blocklist-lookup.h"

#include <catch2/catch_test_macros.hpp>

#include <util/base.h>
#include <util/windows/dll-blocklist.h>

#include <util/windows/WinHandle.hpp>

#include <array>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace {
struct FilenameQuery {
	NTSTATUS first = STATUS_SUCCESS;
	NTSTATUS retry = STATUS_SUCCESS;
	unsigned calls = 0;
	void (*alter)(UNICODE_STRING &, SIZE_T &) = nullptr;

	static NTSTATUS STDMETHODCALLTYPE query(HANDLE, PVOID base, MAPPED_FILENAME_INFO_CLASS, PVOID buffer,
						SIZE_T capacity, PSIZE_T bytes)
	{
		auto &self = *static_cast<FilenameQuery *>(base);
		const auto status = ++self.calls == 1 ? self.first : self.retry;
		if (status < 0) {
			return status;
		}

		auto *name = static_cast<UNICODE_STRING *>(buffer);
		*bytes = sizeof(*name) + sizeof(wchar_t);
		if (*bytes > capacity) {
			return STATUS_BUFFER_TOO_SMALL;
		}
		name->Buffer = reinterpret_cast<wchar_t *>(name + 1);
		*name->Buffer = L'x';
		name->Length = name->MaximumLength = sizeof(wchar_t);
		if (self.alter) {
			self.alter(*name, *bytes);
		}
		return status;
	}
};

LPVOID WINAPI failAllocation(LPVOID, SIZE_T, DWORD, DWORD)
{
	return nullptr;
}

std::string blockedLog()
{
	log_handler_t previous;
	void *context;
	base_get_log_handler(&previous, &context);
	std::string log;
	base_set_log_handler(
		[](int, const char *format, va_list args, void *param) {
			char line[512];
			std::vsnprintf(line, sizeof(line), format, args);
			static_cast<std::string *>(param)->append(line).append("\n");
		},
		&log);
	log_blocked_dlls();
	base_set_log_handler(previous, context);
	return log;
}
} // namespace

TEST_CASE("Windows DLL blocklist allows unresolved filenames and counts each failure once", "[windows][modules]")
{
	FilenameQuery query;
	dll_blocklist_lookup lookup{FilenameQuery::query, VirtualAlloc,
				    [](const wchar_t *, size_t, uint32_t) { return true; }, 0};
	unsigned expectedCalls = 1;

	SECTION("Initial query fails")
	{
		query.first = STATUS_UNSUCCESSFUL;
	}
	SECTION("Long path allocation fails")
	{
		query.first = STATUS_BUFFER_OVERFLOW;
		lookup.allocate = failAllocation;
	}
	SECTION("Long path retry fails")
	{
		query.first = STATUS_BUFFER_TOO_SMALL;
		query.retry = STATUS_UNSUCCESSFUL;
		expectedCalls = 2;
	}
	SECTION("Long path retry returns a truncated name")
	{
		query.first = STATUS_INFO_LENGTH_MISMATCH;
		query.alter = [](UNICODE_STRING &, SIZE_T &bytes) {
			--bytes;
		};
		expectedCalls = 2;
	}
	SECTION("Missing filename buffer")
	{
		query.alter = [](UNICODE_STRING &name, SIZE_T &) {
			name.Buffer = nullptr;
		};
	}
	SECTION("Empty filename")
	{
		query.alter = [](UNICODE_STRING &name, SIZE_T &) {
			name.Length = 0;
		};
	}
	SECTION("Incomplete character")
	{
		query.alter = [](UNICODE_STRING &name, SIZE_T &) {
			--name.Length;
		};
	}
	SECTION("Length exceeds the declared buffer")
	{
		query.alter = [](UNICODE_STRING &name, SIZE_T &) {
			name.MaximumLength = 0;
		};
	}
	SECTION("Reported size exceeds the supplied buffer")
	{
		query.alter = [](UNICODE_STRING &, SIZE_T &bytes) {
			bytes = SIZE_MAX;
		};
	}

	CHECK_FALSE(is_mapped_image_blocked(&lookup, nullptr, &query, 0));
	CHECK(query.calls == expectedCalls);
	CHECK(lookup.failures == 1);

	FilenameQuery next;
	next.first = STATUS_BUFFER_OVERFLOW;
	lookup.allocate = VirtualAlloc;
	CHECK(is_mapped_image_blocked(&lookup, nullptr, &next, 0));
	CHECK(next.calls == 2);
	CHECK(lookup.failures == 1);
}

TEST_CASE("Windows DLL blocklist checks complete paths, releases rejected images and counts concurrent attempts",
	  "[windows][modules]")
{
	auto temp = fs::canonical(fs::temp_directory_path()).wstring();
	if (temp.rfind(L"\\\\?\\", 0) != 0) {
		temp = temp.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC\\" + temp.substr(2) : L"\\\\?\\" + temp;
	}
	const auto root = fs::path(temp) / (L"obs-blocklist-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
					    std::to_wstring(GetTickCount64()));
	REQUIRE(fs::create_directory(root));
	struct Cleanup {
		fs::path root;
		~Cleanup()
		{
			std::error_code ignored;
			fs::remove_all(root, ignored);
		}
	} cleanup{root};

	const auto deep = root / std::wstring(150, L'a') / std::wstring(150, L'b');
	REQUIRE(fs::create_directories(deep));
	const auto allowed = deep / L"obs-UnityCaptureFilter64bit.dll";
	const auto blocked = deep / L"UnityCaptureFilter64bit.dll";
	REQUIRE(fs::copy_file(OBS_TEST_DLL, allowed));
	REQUIRE(fs::copy_file(OBS_TEST_DLL, blocked));

	install_dll_blocklist_hook();
	{
		WinModule control = LoadLibraryW(allowed.c_str());
		REQUIRE(control.Valid());
	}
	{
		WinModule rejected = LoadLibraryW(blocked.c_str());
		REQUIRE_FALSE(rejected.Valid());
	}
	CHECK(blockedLog().find("'\\unitycapturefilter64bit.dll' 1 time.") != std::string::npos);

	const auto restrictedDir = root / L"Live3DVirtualCam";
	REQUIRE(fs::create_directory(restrictedDir));
	for (const auto &dir : {deep, restrictedDir}) {
		const auto file = dir / L"lib64.dll";
		REQUIRE(fs::copy_file(OBS_TEST_DLL, file));
		WinModule module = LoadLibraryW(file.c_str());
		CHECK(module.Valid() == (dir == deep));
	}

	constexpr size_t workers = 4;
	constexpr size_t attempts = 8;
	std::atomic_uint accepted{0};
	{
		WinHandle file =
			CreateFileW(blocked.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		REQUIRE(file.Valid());
		WinHandle image = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
		REQUIRE(image.Valid());
		std::array<std::thread, workers> threads;
		std::atomic_bool start{false};
		for (auto &thread : threads) {
			thread = std::thread([&] {
				while (!start.load()) {
					std::this_thread::yield();
				}
				for (size_t i = 0; i < attempts; ++i) {
					if (void *view = MapViewOfFile(image, FILE_MAP_READ, 0, 0, 0)) {
						++accepted;
						UnmapViewOfFile(view);
					}
				}
			});
		}
		start.store(true);
		for (auto &thread : threads) {
			thread.join();
		}
	}
	CHECK(accepted == 0);
	const auto count = std::to_string(1 + workers * attempts);
	CHECK(blockedLog().find("'\\unitycapturefilter64bit.dll' " + count + " times.") != std::string::npos);
	// Windows refuses deletion while an image section still has mapped views.
	CHECK(DeleteFileW(blocked.c_str()));
}
