#include <tst/set.hpp>
#include <tst/check.hpp>

#include <unistd.h>

#include <filesystem>
#include <fstream>

#include <fsif/native_file.hpp>

#include <aptian/configuration.hpp>

using namespace std::string_view_literals;

namespace {

// RAII helper creating a unique temp directory, removed on destruction
class temp_dir
{
	std::filesystem::path path;

public:
	temp_dir() :
		path(std::filesystem::temp_directory_path() / ("aptian_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++)))
	{
		std::filesystem::create_directories(this->path);
	}

	~temp_dir()
	{
		std::error_code ec;
		std::filesystem::remove_all(this->path, ec);
	}

	temp_dir(const temp_dir&) = delete;
	temp_dir& operator=(const temp_dir&) = delete;
	temp_dir(temp_dir&&) = delete;
	temp_dir& operator=(temp_dir&&) = delete;

	// NOTE: trailing slash, as produced by fsif::as_dir()
	std::string path_str() const
	{
		return this->path.string() + "/";
	}

private:
	static inline int counter = 0;
};

const tst::set set("configuration", [](tst::suite& suite){ // NOLINT
	suite.add("create_and_read_gpg", [](){
		temp_dir dir;

		aptian::configuration::create(dir.path_str(), "test@example.com"sv);

		// config file must exist
		fsif::native_file cfg_file(dir.path_str() + "aptian.conf");
		tst::check(cfg_file.exists());

		aptian::configuration conf(dir.path_str());
		tst::check_eq(std::string(conf.get_gpg()), std::string("test@example.com"));
	});

	suite.add("create_over_existing_fails_without_force", [](){
		temp_dir dir;

		aptian::configuration::create(dir.path_str(), "first@example.com"sv);

		// second create without force must throw
		bool thrown = false;
		try {
			aptian::configuration::create(dir.path_str(), "second@example.com"sv);
		} catch (const std::invalid_argument&) {
			thrown = true;
		}
		tst::check(thrown);

		// original config must be untouched
		aptian::configuration conf(dir.path_str());
		tst::check_eq(std::string(conf.get_gpg()), std::string("first@example.com"));
	});

	suite.add("create_over_existing_with_force", [](){
		temp_dir dir;

		aptian::configuration::create(dir.path_str(), "first@example.com"sv);
		aptian::configuration::create(dir.path_str(), "second@example.com"sv, true);

		aptian::configuration conf(dir.path_str());
		tst::check_eq(std::string(conf.get_gpg()), std::string("second@example.com"));
	});

	suite.add("read_non_existing_throws", [](){
		temp_dir dir;

		bool thrown = false;
		try {
			aptian::configuration conf(dir.path_str());
		} catch (const std::invalid_argument&) {
			thrown = true;
		}
		tst::check(thrown);
	});
});

} // namespace