#include "base/about.h"
#include "base/util.h"
#include "base/version.h"
#include "base/zapp.h"
#include "base/win_encoding.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>
#include <string>
#include <utility>
#include <fstream>
#include <fmt/format.h>

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include "miniz.h"

#include <windows.h>

using json = nlohmann::json;

struct MemoryStruct {
  char *memory;
  size_t size;
};
 
static size_t
WriteMemoryCallback(void *contents, size_t size, size_t nmemb, void *userp)
{
  size_t realsize = size * nmemb;
  struct MemoryStruct *mem = (struct MemoryStruct *)userp;
 
  char *ptr = (char*)realloc(mem->memory, mem->size + realsize + 1);
  if(!ptr) {
    /* out of memory! */
    printf("not enough memory (realloc returned NULL)\n");
    return 0;
  }
 
  mem->memory = ptr;
  memcpy(&(mem->memory[mem->size]), contents, realsize);
  mem->size += realsize;
  mem->memory[mem->size] = 0;
 
  return realsize;
}

namespace fs = std::filesystem;

static bool headless;
static std::string platform = getReleasePlatform();
static std::string channel = getReleaseChannel();
static std::string current_version = getVersionString();

static std::ofstream out;

// Returns the button that was pressed, or 0 if the dialog could not be shown.
static int message_box(const char* title, const std::string& msg, UINT type)
{
	return MessageBoxW(nullptr, util::utf8_to_wide(msg).c_str(), util::utf8_to_wide(title).c_str(), type);
}

[[noreturn]] static void fatal(std::string msg)
{
	if (headless)
		printf("[fatal] %s\n", msg.c_str());
	else
		message_box("ZQuest Classic: I AM ERROR", msg, MB_OK | MB_ICONERROR);

	out << "[fatal] " << msg.c_str() << '\n';
	out.close();
	zapp_exit(1);
}

[[noreturn]] static void done(std::string msg)
{
	if (headless)
		printf("[done] %s\n", msg.c_str());
	else
		message_box("ZQuest Classic Updater", msg, MB_OKCANCEL | MB_ICONINFORMATION);

	out << "[done] " << msg.c_str() << '\n';
	out.close();
	zapp_exit(0);
}

static bool prompt(std::string msg)
{
	out << "[prompt] " << msg.c_str() << '\n';
	if (headless)
	{
		printf("[prompt] %s\n", msg.c_str());
		return true;
	}

	// Only an explicit "yes" may start an update. A dialog that could not be
	// shown returns 0, and that must not be taken for consent.
	return message_box("ZQuest Classic Updater", msg, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

static std::string get_url_part(CURLU* h, CURLUPart part)
{
	char* value = nullptr;
	if (curl_url_get(h, part, &value, 0) != CURLUE_OK || !value)
		return "";
	std::string result = value;
	curl_free(value);
	if (part != CURLUPART_PATH)
		util::lowerstr(result);
	return result;
}

// Release assets must come from the project's GitHub releases over https. A server on this
// machine is also allowed (over http too), which is what the tests use.
static bool is_allowed_asset_url(const std::string& url, bool& is_local)
{
	is_local = false;
	CURLU* h = curl_url();
	if (!h)
		return false;

	bool ok = false;
	if (curl_url_set(h, CURLUPART_URL, url.c_str(), 0) == CURLUE_OK)
	{
		std::string scheme = get_url_part(h, CURLUPART_SCHEME);
		std::string host = get_url_part(h, CURLUPART_HOST);
		std::string path = get_url_part(h, CURLUPART_PATH);
		bool has_user = !get_url_part(h, CURLUPART_USER).empty() || !get_url_part(h, CURLUPART_PASSWORD).empty();
		std::string port = get_url_part(h, CURLUPART_PORT);

		if (!has_user)
		{
			if (host == "127.0.0.1" || host == "localhost" || host == "[::1]")
			{
				is_local = true;
				ok = scheme == "http" || scheme == "https";
			}
			else
			{
				ok = scheme == "https" && host == "github.com" && (port.empty() || port == "443")
					&& path.starts_with("/ZQuestClassic/ZQuestClassic/releases/download/");
			}
		}
	}

	curl_url_cleanup(h);
	return ok;
}

// Only https (or http too, for a local server), and a bounded number of redirects.
static void restrict_protocols(CURL* curl, bool allow_http)
{
#if LIBCURL_VERSION_NUM >= 0x075500
	const char* protocols = allow_http ? "http,https" : "https";
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protocols);
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protocols);
#else
	long protocols = allow_http ? (CURLPROTO_HTTP | CURLPROTO_HTTPS) : CURLPROTO_HTTPS;
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS, protocols);
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, protocols);
#endif
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
}

// Returns the latest release of the configured channel.
static std::tuple<std::string, std::string> get_next_release()
{
	std::string json_url = fmt::format("https://zquestclassic.com/releases/{}.json", channel);

	struct MemoryStruct chunk;
	chunk.memory = (char*)malloc(1);
	if (!chunk.memory)
		return {};
	// The parser below reads this buffer as a NUL-terminated string, and the write
	// callback never runs at all for an empty response body.
	chunk.memory[0] = 0;
	chunk.size = 0;

	CURL *curl_handle = curl_easy_init();
	if (!curl_handle)
	{
		free(chunk.memory);
		return {};
	}

	curl_easy_setopt(curl_handle, CURLOPT_URL, json_url.c_str());
	curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
	curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void *)&chunk);
	curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, "libcurl-agent/1.0");
	curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl_handle, CURLOPT_FAILONERROR, 1L);
	restrict_protocols(curl_handle, false);
	CURLcode res = curl_easy_perform(curl_handle);
	curl_easy_cleanup(curl_handle);

	if (res != CURLE_OK) {
		fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
		free(chunk.memory);
		return {};
	}

	std::string tag_name, asset_url;
	// A response that parses but does not have the expected schema must not take the
	// process down: reading a missing or mistyped field throws, and nothing between
	// here and main catches it.
	try
	{
		auto data = json::parse(chunk.memory, nullptr, false);
		if (data.is_object())
		{
			if (auto tag = data.find("tagName"); tag != data.end() && tag->is_string())
				tag_name = tag->get<std::string>();

			if (auto assets = data.find("assets"); assets != data.end() && assets->is_array())
			{
				for (auto& asset_json : *assets)
				{
					if (!asset_json.is_object())
						continue;

					auto name = asset_json.find("name");
					auto url = asset_json.find("url");
					if (name == asset_json.end() || !name->is_string())
						continue;
					if (url == asset_json.end() || !url->is_string())
						continue;

					if (name->get<std::string>().contains(platform))
					{
						asset_url = url->get<std::string>();
						break;
					}
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "failed to read release json: %s\n", e.what());
		tag_name.clear();
		asset_url.clear();
	}

	free(chunk.memory);

	return {tag_name, asset_url};
}

static bool download_file(std::string url, bool allow_http, fs::path dest, std::string& error)
{
	CURL *curl = curl_easy_init();
	if (!curl)
	{
		error = "Failed to init curl";
		return false;
	}

	// Download to a temporary path and only move it into place once the whole
	// transfer succeeded. An interrupted download - or an HTTP error page, which
	// curl writes to the file just like any other body - would otherwise be left
	// at `dest`, where -cache reuses it forever.
	fs::path temp_dest = dest;
	temp_dest += ".part";

	FILE *fp = fopen(temp_dest.string().c_str(), "wb");
	if (!fp)
	{
		error = "Failed to open file";
		curl_easy_cleanup(curl);
		return false;
	}

	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, NULL);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	restrict_protocols(curl, allow_http);
	CURLcode res = curl_easy_perform(curl);

	long response_code = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
	curl_easy_cleanup(curl);
	fclose(fp);

	std::error_code ec;
	if (res != CURLE_OK)
	{
		error = curl_easy_strerror(res);
		fs::remove(temp_dest, ec);
		return false;
	}

	if (response_code >= 400)
	{
		error = fmt::format("download failed with status {}", response_code);
		fs::remove(temp_dest, ec);
		return false;
	}

	fs::rename(temp_dest, dest, ec);
	if (ec)
	{
		error = ec.message();
		fs::remove(temp_dest, ec);
		return false;
	}

	return true;
}

struct ZipEntry
{
	unsigned int index;
	std::string name;
};

// Rejects anything that would extract outside the destination folder.
static bool is_safe_archive_path(const std::string& name)
{
	if (name.empty())
		return false;
	// Zip entries always use '/'. A backslash is a separator on Windows, so an
	// entry containing one could climb out of the destination folder there.
	if (name.contains('\\'))
		return false;
	// Ex: "C:/Windows/...". `dest / name` discards `dest` entirely for these.
	if (name.size() >= 2 && name[1] == ':')
		return false;

	fs::path path(name);
	if (path.is_absolute() || path.has_root_name() || path.has_root_directory())
		return false;
	for (const auto& part : path)
	{
		if (part == "..")
			return false;
	}

	return true;
}

static bool open_zip_file(mz_zip_archive& archive, std::vector<ZipEntry>& files, fs::path zip_path, std::string& error)
{
	memset(&archive, 0, sizeof(archive));
	files.clear();

	if (!mz_zip_reader_init_file(&archive, zip_path.string().c_str(), 0))
	{
		error = mz_zip_get_error_string(archive.m_last_error);
		return false;
	}

	mz_zip_archive_file_stat info;
	for (unsigned int i = 0; i < mz_zip_reader_get_num_files(&archive); ++i)
	{
		if (!mz_zip_reader_file_stat(&archive, i, &info))
		{
			error = mz_zip_get_error_string(archive.m_last_error);
			mz_zip_reader_end(&archive);
			return false;
		}

		if (mz_zip_reader_is_file_a_directory(&archive, i))
			continue;

		if (!is_safe_archive_path(info.m_filename))
		{
			error = fmt::format("unsafe path in archive: {}", info.m_filename);
			mz_zip_reader_end(&archive);
			return false;
		}

		files.push_back({i, info.m_filename});
	}

	return true;
}

// Every path written is appended to `extracted`, before it is written, so a failed
// install can clean up after itself.
static bool unzip_file(mz_zip_archive& archive, const std::vector<ZipEntry>& files, fs::path dest, std::vector<fs::path>& extracted, std::string& error)
{
	for (const auto& file : files)
	{
		fs::path dest_path = dest / file.name;
		if (dest_path.has_parent_path())
			fs::create_directories(dest_path.parent_path());

		extracted.push_back(dest_path);
		if (!mz_zip_reader_extract_to_file(&archive, file.index, dest_path.string().c_str(), 0))
		{
			error = mz_zip_get_error_string(archive.m_last_error);
			mz_zip_reader_end(&archive);
			return false;
		}
	}

	mz_zip_reader_end(&archive);
	return true;
}

// Each release archive is tens of megabytes and nothing else ever cleans this
// folder up, so only the one just installed is worth keeping. Best effort, and
// nothing here may throw: the install already succeeded by the time this runs.
static void prune_cache(const fs::path& cache_folder, const fs::path& keep)
{
	std::error_code ec;
	for (fs::directory_iterator it(cache_folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
	{
		std::error_code ignored;
		if (it->path() != keep && it->is_regular_file(ignored))
			fs::remove(it->path(), ignored);
	}
}

static bool install_release_impl(std::string asset_url, bool use_cache, std::string& error)
{
	bool is_local_url;
	if (!is_allowed_asset_url(asset_url, is_local_url))
	{
		error = fmt::format("Refusing to download from unexpected URL: {}", asset_url);
		return false;
	}

	fs::path root_dir = "";
	if (!fs::exists(root_dir / "base_config"))
	{
		error = "Unexpected root directory";
		return false;
	}

	fs::path cache_folder = root_dir / ".updater-cache";
	const char* cache_folder_override = std::getenv("ZC_UPDATER_CACHE_FOLDER");
	if (cache_folder_override)
		cache_folder = cache_folder_override;

	std::string cache_name = asset_url;
	util::sanitize(cache_name);
	fs::path zip_path = cache_folder / cache_name;

	mz_zip_archive archive;
	std::vector<ZipEntry> files;
	bool opened = false;

	// A cached archive is never trusted: one that does not open is thrown away and
	// downloaded again, otherwise a single bad file wedges the updater for good.
	if (use_cache && fs::exists(zip_path))
	{
		std::string cache_error;
		opened = open_zip_file(archive, files, zip_path, cache_error);
		if (!opened)
		{
			std::error_code ec;
			fs::remove(zip_path, ec);
		}
	}

	if (!opened)
	{
		fs::create_directories(cache_folder);
		if (!download_file(asset_url, is_local_url, zip_path, error))
			return false;

		if (!open_zip_file(archive, files, zip_path, error))
		{
			std::error_code ec;
			fs::remove(zip_path, ec);
			return false;
		}
	}

	// Windows locks the filesystem of loaded binaries. We can rename the currently loaded binary files
	// so our new ones can go to the right place. zapp.cpp will clean these up on startup.
	fs::path active_files_dir = root_dir / ".updater-active-files";

	// Every file moved aside, and every file written, so that a failure part way
	// through can put the installation back the way it was. zapp.cpp deletes
	// .updater-active-files on the next startup of any app, so without a rollback
	// the only copy of each displaced file is lost and the install is unrecoverable.
	std::vector<std::pair<fs::path, fs::path>> moved;
	std::vector<fs::path> extracted;

	// Undoes the install and fills in `error`. A file that cannot be put back is
	// still in .updater-active-files, but only until the next app startup, so the
	// error tells the user to rescue it before then.
	auto fail = [&](std::string why) {
		std::error_code ec;
		for (auto it = extracted.rbegin(); it != extracted.rend(); ++it)
			fs::remove(*it, ec);

		int unrestored = 0;
		for (auto it = moved.rbegin(); it != moved.rend(); ++it)
		{
			fs::rename(it->second, it->first, ec);
			if (ec)
			{
				out << "[rollback] could not restore " << it->first.string() << ": " << ec.message() << '\n';
				unrestored++;
			}
		}

		error = why;
		if (unrestored)
			error += fmt::format(" ({} original files could not be restored, see updater.log."
				" Copy them out of .updater-active-files before starting any ZQuest Classic app, or they will be deleted)", unrestored);
		return false;
	};

	try
	{
		fs::create_directories(active_files_dir);

		for (auto& file : files)
		{
			fs::path old_path = root_dir / file.name;
			if (!fs::exists(old_path))
				continue;

			fs::path new_path = active_files_dir / file.name;
			fs::create_directories(new_path.parent_path());
			fs::rename(old_path, new_path);
			moved.push_back({old_path, new_path});
		}

		if (!unzip_file(archive, files, root_dir, extracted, error))
		{
			// The archive opened, but one of its entries would not extract. Keeping
			// it would make every later attempt fail the same way.
			std::error_code ec;
			fs::remove(zip_path, ec);
			return fail(error);
		}
	}
	catch (const std::exception& e)
	{
		mz_zip_reader_end(&archive);
		return fail(e.what());
	}

	// A folder named by ZC_UPDATER_CACHE_FOLDER is not the updater's to clean.
	if (!cache_folder_override)
		prune_cache(cache_folder, use_cache ? zip_path : fs::path());

	return true;
}

static bool install_release(std::string asset_url, bool use_cache, std::string& error)
{
	// The filesystem calls here throw rather than reporting through `error`, and an
	// uncaught one in a /SUBSYSTEM:WINDOWS binary is a silent crash.
	try
	{
		return install_release_impl(asset_url, use_cache, error);
	}
	catch (const std::exception& e)
	{
		if (error.empty())
			error = e.what();
		return false;
	}
}

int32_t main(int32_t argc, char* argv[])
{
	common_main_setup(App::updater, argc, argv);
	// common_main_setup moves into the install folder, which is where this belongs.
	out.open("updater.log", std::ios::binary);

	bool cache = used_switch(argc, argv, "-cache") > 0;
	headless = used_switch(argc, argv, "-headless") > 0;

	if (used_switch(argc, argv, "-install"))
	{
		int asset_url_arg = used_switch(argc, argv, "-asset-url");
		if (!asset_url_arg)
			fatal("Missing required -asset-url");
		if (asset_url_arg + 1 >= argc)
			fatal("Missing value for -asset-url");

		std::string error;
		bool success = install_release(argv[asset_url_arg + 1], cache, error);
		if (success)
			done("Success!");
		else
			fatal("Failed: " + error);
	}

	auto [new_version, asset_url] = get_next_release();
	if (new_version.empty() || asset_url.empty())
	{
		fatal("Could not find next version");
	}

	if (used_switch(argc, argv, "-print-next-release"))
	{
		printf("tag_name %s\n", new_version.c_str());
		printf("asset_url %s\n", asset_url.c_str());
		zapp_exit(0);
	}

	if (current_version == new_version)
	{
		std::string msg = fmt::format("Already on latest version: {}. Would you like to continue anyway?", new_version);
		if (!prompt(msg))
			return 0;
	}
	else
	{
		std::string msg = fmt::format("Would you like to upgrade from {} to {}? This should take less than a minute.", current_version, new_version);
		if (!prompt(msg))
			return 0;
	}

	std::string error;
	bool success = install_release(asset_url, cache, error);
	if (success)
		done("Success!");
	else
		fatal("Failed: " + error);

	return 0;
}

// TODO: make this not needed to compile...
void zprint2(const char * const format,...)
{
	char buf[8192];
	
	va_list ap;
	va_start(ap, format);
	vsnprintf(buf, 8192, format, ap);
	va_end(ap);

	printf("%s", buf);
}
