/*
aptian - apt repository tool

Copyright (C) 2024  Ivan Gagis <igagis@gmail.com>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <http://www.gnu.org/licenses/>.*/

/* ================ LICENSE END ================ */

#include "operations.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <exception>
#include <filesystem>
#if defined(__linux__)
#	include <fcntl.h> // for AT_FDCWD
#	include <linux/fs.h> // for RENAME_EXCHANGE
#else
#	include <fcntl.h> // for open()
#endif
#include <iostream>
#include <iterator>
#include <map>
#include <thread>
#include <unordered_set>

#include <fsif/native_file.hpp>
#include <sys/file.h> // for flock()
#include <tml/tree.hpp>
#include <unistd.h> // for close()
#include <utki/debug.hpp>
#include <utki/string.hpp>
#include <utki/util.hpp>

#include "configuration.hpp"
#include "packages.hpp"

using namespace std::string_literals;
using namespace std::string_view_literals;

using namespace aptian;

/*
For APT repository format info refer to: https://wiki.debian.org/DebianRepository/Format

NOTE: source repository is not supported at the moment, only binary.
See https://github.com/igagis/aptian/issues/19

APT repository directory structure:

dists
	<dists>
		<comps>
			binary-<archs>
				Packages
				Packages.gz
				Packages.xz
		InRelease
		Release
		Release.gpg
pool
	<dists>
		<comps>
			<prefix>
				<package-source-name>
					<package-files>
aptian.conf

*/

namespace {
constexpr std::string_view dists_subdir = "dists/"sv;
constexpr std::string_view pool_subdir = "pool/"sv;
constexpr std::string_view tmp_subdir = "tmp/"sv;
constexpr std::string_view lib_prefix = "lib"sv;
constexpr std::string_view binary_prefix = "binary-"sv;
constexpr std::string_view control_filename = "control"sv;
constexpr std::string_view packages_filename = "Packages"sv;
constexpr std::string_view release_filename = "Release"sv;
constexpr std::string_view release_gpg_filename = "Release.gpg"sv;
constexpr std::string_view inrelease_filename = "InRelease"sv;
constexpr std::string_view pubkey_gpg_filename = "pubkey.gpg"sv;

// lock file permissions: owner can read/write, everyone else can read
constexpr int lock_file_mode = 0644;

// interval between successive flock() retry attempts while waiting for the lock
constexpr int lock_retry_interval_ms = 100;
} // namespace

namespace {
std::string apt_pool_prefix(std::string_view package_name)
{
	utki::assert(!package_name.empty());

	constexpr auto lib_prefix_size = lib_prefix.size() + 1;
	if (package_name.starts_with(lib_prefix) && package_name.size() >= lib_prefix_size) {
		return fsif::as_dir(package_name.substr(0, lib_prefix_size));
	}
	return fsif::as_dir(package_name.substr(0, 1));
}
} // namespace

void aptian::init( //
	std::string_view dir,
	std::string_view gpg,
	bool force
)
{
	utki::assert(!dir.empty());
	utki::assert(!gpg.empty());

	fsif::native_file dir_file(dir);

	if (!dir_file.exists()) {
		std::stringstream ss;
		ss << "directory '" << dir << "' does not exist";
		throw std::invalid_argument(ss.str());
	}

	std::cout << "initialize APT repository" << std::endl;

	std::cout << "create configuration file" << std::endl;
	configuration::create(dir, gpg, force);

	auto pubkey_gpg_path = utki::cat(dir, pubkey_gpg_filename);
	std::cout << "create " << pubkey_gpg_path << std::endl;
	std::filesystem::remove(pubkey_gpg_path);
	if (std::system( //
			utki::cat(
				"gpg",
				" --batch", // Use  batch  mode.  Never ask, do not allow interactive commands.
				" --armor --export --output=",
				pubkey_gpg_path,
				' ',
				gpg
			)
				.c_str()
		) != 0)
	{
		throw std::runtime_error(utki::cat("could not create gpg ", pubkey_gpg_filename, " file"));
	}

	std::cout << "done" << std::endl;
}

namespace {
struct repo_dirs {
	std::string base;
	std::string dist_rel; // relative to base dir
	std::string dist;
	std::string comp; // directory under dist dir
	std::string pool; // relative to base dir
	std::string tmp;
};

file_hashes get_file_hashes(const repo_dirs& dirs, std::string_view path)
{
	std::filesystem::create_directories(dirs.tmp);
	auto md5_path = utki::cat(dirs.tmp, "md5");
	auto sha1_path = utki::cat(dirs.tmp, "sha1");
	auto sha256_path = utki::cat(dirs.tmp, "sha256");
	auto sha512_path = utki::cat(dirs.tmp, "sha512");
	if (std::system(utki::cat("md5sum ", path, " | cut -d\" \" -f1 > ", md5_path).c_str()) != 0) {
		throw std::runtime_error( //
			utki::cat("could not calculcate md5 hash sum of ", path)
		);
	}
	if (std::system(utki::cat("sha1sum ", path, " | cut -d\" \" -f1 > ", sha1_path).c_str()) != 0) {
		throw std::runtime_error( //
			utki::cat("could not calculcate sha1 hash sum of ", path)
		);
	}
	if (std::system(utki::cat("sha256sum ", path, " | cut -d\" \" -f1 > ", sha256_path).c_str()) != 0) {
		throw std::runtime_error( //
			utki::cat("could not calculcate sha256 hash sum of ", path)
		);
	}
	if (std::system(utki::cat("sha512sum ", path, " | cut -d\" \" -f1 > ", sha512_path).c_str()) != 0) {
		throw std::runtime_error( //
			utki::cat("could not calculcate sha512 hash sum of  ", path)
		);
	}

	return file_hashes{
		.md5 = std::string(utki::trim(utki::make_string_view(fsif::native_file(md5_path).load()))),
		.sha1 = std::string(utki::trim(utki::make_string_view(fsif::native_file(sha1_path).load()))),
		.sha256 = std::string(utki::trim(utki::make_string_view(fsif::native_file(sha256_path).load()))),
		.sha512 = std::string(utki::trim(utki::make_string_view(fsif::native_file(sha512_path).load())))
	};
}

struct unadded_package {
	std::string file_path;
	package pkg;
	file_hashes hashes;
};

std::vector<unadded_package> prepare_control_info(utki::span<const std::string> package_paths, const repo_dirs& dirs)
{
	std::vector<unadded_package> unadded_packages;

	for (const auto& pkg_path : package_paths) {
		auto filename = fsif::not_dir(pkg_path);
		auto suffix = fsif::suffix(filename);
		if (suffix != "deb" && suffix != "ddeb") {
			std::cout << "unsupported package suffix: ." << suffix << std::endl;
			std::cout << "  skipping: " << filename << std::endl;
			continue;
		}

		fsif::native_file tmp_dir_file(dirs.tmp);
		if (tmp_dir_file.exists()) {
			std::filesystem::remove_all(tmp_dir_file.path());
		}
		tmp_dir_file.make_dir();

		// extract control information from deb package to tmp directory
		if (std::system(utki::cat("dpkg-deb --control ", pkg_path, " ", dirs.tmp).c_str()) != 0) {
			throw std::runtime_error(utki::cat("could not extract control information from ", filename));
		}

		package pkg( //
			utki::trim( //
				utki::make_string_view( //
					fsif::native_file( //
						utki::cat(dirs.tmp, control_filename)
					)
						.load()
				)
			)
		);

		auto pkg_name = pkg.get_name();

		auto pkg_pool_dir = utki::cat(dirs.pool, apt_pool_prefix(pkg_name), fsif::as_dir(pkg_name));

		auto pkg_pool_path = utki::cat(pkg_pool_dir, filename);

		auto hashes = get_file_hashes(dirs, pkg_path);

		pkg.append(pkg_pool_path, fsif::native_file(pkg_path).size(), hashes);

		unadded_packages.push_back( //
			{//
			 .file_path = pkg_path,
			 .pkg = std::move(pkg),
			 .hashes = std::move(hashes)
			}
		);
	}

	return unadded_packages;
}
} // namespace

namespace {
bool files_identical(std::string_view path1, std::string_view path2)
{
	fsif::native_file f1(path1);
	fsif::native_file f2(path2);

	fsif::file::guard g1(f1, fsif::mode::read);
	fsif::file::guard g2(f2, fsif::mode::read);

	// cheap check first: different sizes means different files
	if (f1.size() != f2.size()) {
		return false;
	}

	constexpr auto buf_size = 0x10000;
	std::vector<uint8_t> buf1(buf_size);
	std::vector<uint8_t> buf2(buf_size);

	for (;;) {
		auto num_bytes1 = f1.read(buf1);
		auto num_bytes2 = f2.read(buf2);
		if (num_bytes1 != num_bytes2) {
			// one file reached EOF earlier than the other
			return false;
		}
		if (num_bytes1 == 0) {
			// EOF reached on both, files are identical
			return true;
		}
		// NOTE: std::equal with explicit range instead of buf1 == buf2, because
		// the buffers may hold stale data beyond num_bytes1 (last chunk is
		// partial), and only the bytes actually read should be compared.
		// The cast is needed because std::next() takes a signed difference_type,
		// while num_bytes1 is size_t; the cast is safe, as num_bytes1 never
		// exceeds the size of the buffers
		const auto num_bytes = static_cast<std::iter_difference_t<decltype(buf1.begin())>>(num_bytes1);
		if (!std::equal(buf1.begin(), std::next(buf1.begin(), num_bytes), buf2.begin())) {
			return false;
		}
	}
}
} // namespace

namespace {
void add_packages_to_pool(utki::span<const unadded_package> packages, const repo_dirs& dirs)
{
	for (const auto& p : packages) {
		const auto& filename = p.pkg.fields.filename;
		auto path = utki::cat(dirs.base, filename);

		if (fsif::native_file(path).exists()) {
			if (files_identical(path, p.file_path)) {
				std::cout << "package " << p.pkg.fields.filename
						  << " already exists in the pool and has same content, skip adding" << std::endl;
				continue;
			}

			throw std::invalid_argument( //
				utki::cat(
					"package ", //
					p.pkg.fields.filename,
					" already exists in the pool and is different. Remove the existing package first before adding another one."
				)
			);
		}

		std::filesystem::create_directories(fsif::dir(path));

		std::cout << "add " << filename << std::endl;
		std::filesystem::copy(p.file_path, path);
	}
}
} // namespace

namespace {

// offset added to the ASCII value of non-letter characters so that they sort
// after letters in the dpkg version comparison ordering
constexpr int vercmp_nonletter_offset = 256;

// maps a character to its ordering weight in dpkg version comparison: '~'
// sorts before everything (including the end of string), the end of string
// sorts before letters, and letters sort before all other characters
int vercmp_order(char c)
{
	if (c == '~') {
		return -1;
	}
	if (c == '\0') {
		return 0;
	}
	if (std::isalpha(static_cast<unsigned char>(c))) {
		return static_cast<int>(static_cast<unsigned char>(c));
	}
	return static_cast<int>(static_cast<unsigned char>(c)) + vercmp_nonletter_offset;
}

// compares two version fragments (an upstream version or a revision) according
// to dpkg rules: the fragments are viewed as alternating runs of non-digit and
// digit characters; non-digit runs are compared character-by-character using
// vercmp_order(), and digit runs are compared as integers (leading zeros are
// insignificant)
int vercmp_part(std::string_view a, std::string_view b)
{
	size_t ia = 0;
	size_t ib = 0;

	for (;;) {
		// compare the next run of non-digit characters (or the end of the strings)
		for (;;) {
			const char ca = ia < a.size() ? a[ia] : '\0';
			const char cb = ib < b.size() ? b[ib] : '\0';

			const bool a_nondigit = ca != '\0' && !std::isdigit(static_cast<unsigned char>(ca));
			const bool b_nondigit = cb != '\0' && !std::isdigit(static_cast<unsigned char>(cb));

			if (!a_nondigit && !b_nondigit) {
				// both positions hold a digit (or both are at the end): the non-digit run is over
				break;
			}

			const int oa = vercmp_order(ca);
			const int ob = vercmp_order(cb);
			if (oa != ob) {
				return oa < ob ? -1 : 1;
			}

			ia += ca != '\0' ? 1 : 0;
			ib += cb != '\0' ? 1 : 0;
		}

		// compare the next run of digit characters as integers
		{
			size_t da = 0;
			while (ia + da < a.size() && std::isdigit(static_cast<unsigned char>(a[ia + da]))) {
				++da;
			}
			size_t db = 0;
			while (ib + db < b.size() && std::isdigit(static_cast<unsigned char>(b[ib + db]))) {
				++db;
			}

			// strip leading zeros, then compare by significant-digit count, then lexicographically
			size_t za = 0;
			while (za < da && a[ia + za] == '0') {
				++za;
			}
			size_t zb = 0;
			while (zb < db && b[ib + zb] == '0') {
				++zb;
			}
			const size_t na = da - za;
			const size_t nb = db - zb;

			if (na != nb) {
				return na < nb ? -1 : 1;
			}

			const int cmp = std::char_traits<char>::compare(&a[ia + za], &b[ib + zb], na);
			if (cmp != 0) {
				return cmp < 0 ? -1 : 1;
			}

			ia += da;
			ib += db;
		}

		// if both fragments are fully consumed, they are equal
		if (ia >= a.size() && ib >= b.size()) {
			return 0;
		}
	}
}

} // namespace

int aptian::dpkg_vercmp(std::string_view v1, std::string_view v2)
{
	// the epoch is the leading number before the first ':', or 0 if absent.
	// returns the epoch digits (leading zeros stripped, empty means 0) and sets rest
	auto extract_epoch = [](std::string_view v, std::string_view& rest) {
		size_t i = 0;
		while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) {
			++i;
		}
		if (i < v.size() && v[i] == ':') {
			rest = v.substr(i + 1);
			auto digits = v.substr(0, i);
			size_t z = 0;
			while (z < digits.size() && digits[z] == '0') {
				++z;
			}
			return std::string_view(digits.data() + z, digits.size() - z);
		}
		rest = v;
		return std::string_view{};
	};

	std::string_view rest1;
	std::string_view rest2;
	const auto epoch1 = extract_epoch(v1, rest1);
	const auto epoch2 = extract_epoch(v2, rest2);

	// epochs are compared as integers (empty epoch means 0)
	if (epoch1.size() != epoch2.size()) {
		return epoch1.size() < epoch2.size() ? -1 : 1;
	}
	if (epoch1.size() > 0) {
		// equal-length digit strings compare the same lexicographically and
		// numerically, so string_view::compare() gives the numeric ordering
		const int cmp = epoch1.compare(epoch2);
		if (cmp != 0) {
			return cmp < 0 ? -1 : 1;
		}
	}

	// split the remainder into upstream version and revision at the last '-'
	auto split_revision = [](std::string_view v) {
		const auto dash = v.rfind('-');
		if (dash == std::string_view::npos) {
			return std::pair<std::string_view, std::string_view>{v, std::string_view{}};
		}
		return std::pair<std::string_view, std::string_view>{v.substr(0, dash), v.substr(dash + 1)};
	};

	const auto [up1, rev1] = split_revision(rest1);
	const auto [up2, rev2] = split_revision(rest2);

	int res = vercmp_part(up1, up2);
	if (res != 0) {
		return res;
	}

	return vercmp_part(rev1, rev2);
}

namespace {
class architectures
{
	std::map<std::string, std::vector<package>, std::less<>> archs;

	std::string comp_dir;

	auto& load_arch(std::string_view arch)
	{
		auto packages_path = utki::cat(this->comp_dir, binary_prefix, arch, '/', packages_filename);

		auto packages = [&]() {
			fsif::native_file file(packages_path);
			if (file.exists()) {
				return aptian::read_packages_file(file);
			}
			return decltype(archs)::value_type::second_type();
		}();

		auto res = this->archs.insert(decltype(archs)::value_type(arch, std::move(packages)));
		utki::assert(res.second);

		return res.first->second;
	}

	auto& get_arch(std::string_view arch)
	{
		auto i = this->archs.find(arch);
		if (i == this->archs.end()) {
			return this->load_arch(arch);
		}
		return i->second;
	}

public:
	architectures(std::string comp_dir) :
		comp_dir(std::move(comp_dir))
	{}

	// loads all architectures that exist in the component directory
	void load_all_archs()
	{
		for (const auto& f : fsif::native_file(this->comp_dir).list_dir()) {
			if (fsif::is_dir(f) && f.starts_with(binary_prefix)) {
				this->load_arch(fsif::as_file(f).substr(binary_prefix.size()));
			}
		}
	}

	// removes all entries matching the given package name and version
	// (empty version matches any version) and returns the removed packages
	std::vector<package> remove(std::string_view package_name, std::string_view version)
	{
		std::vector<package> removed;

		for (auto& arch_packages : this->archs) {
			const auto& arch = arch_packages.first;
			auto& packages = arch_packages.second;

			for (auto i = packages.begin(); i != packages.end();) {
				if ( //
					i->fields.package == package_name && //
					(version.empty() || i->fields.version == version)
				)
				{
					std::cout << "remove " << i->fields.package << "(version: " << i->fields.version
							  << ", arch: " << arch << ")" << std::endl;

					removed.push_back(std::move(*i));
					i = packages.erase(i);
				} else {
					++i;
				}
			}
		}

		return removed;
	}

	// removes all but the latest version of each package, the latest version is
	// determined per architecture by dpkg version comparison; returns the removed
	// packages. see https://github.com/igagis/aptian/issues/20
	std::vector<package> prune_older_versions()
	{
		std::vector<package> removed;

		for (auto& arch_packages : this->archs) {
			const auto& arch = arch_packages.first;
			auto& packages = arch_packages.second;

			// find the latest version for each package name within this architecture
			std::map<std::string, std::string, std::less<>> latest_version;
			for (const auto& p : packages) {
				auto i = latest_version.find(p.fields.package);
				if (i == latest_version.end()) {
					latest_version.emplace(p.fields.package, p.fields.version);
				} else if (aptian::dpkg_vercmp(p.fields.version, i->second) > 0) {
					i->second = p.fields.version;
				}
			}

			// keep only the entries whose version is the latest for their package
			std::vector<package> kept;
			kept.reserve(packages.size());
			for (auto& p : packages) {
				const auto latest_it = latest_version.find(p.fields.package);
				if (latest_it->second == p.fields.version) {
					kept.emplace_back(std::move(p));
				} else {
					std::cout << "remove " << p.fields.package << "(version: " << p.fields.version << ", arch: " << arch
							  << ")" << std::endl;
					removed.emplace_back(std::move(p));
				}
			}

			packages = std::move(kept);
		}

		return removed;
	}

	void add(package pkg)
	{
		const auto& arch = pkg.fields.architecture;

		utki::assert(!arch.empty());

		auto& packages = this->get_arch(arch);

		auto i = std::ranges::find_if( //
			packages,
			[&](const auto& p) {
				return //
					p.fields.package == pkg.fields.package && //
					p.fields.version == pkg.fields.version;
			}
		);
		if (i != packages.end()) {
			std::cout << "package " << pkg.fields.package << "(version: " << pkg.fields.version
					  << ", arch: " << pkg.fields.architecture << ") already exists, skip adding" << std::endl;
			return;
		}

		std::cout << "add " << pkg.fields.package << "(version: " << pkg.fields.version
				  << ", arch: " << pkg.fields.architecture << ")" << std::endl;

		packages.push_back(std::move(pkg));
	}

	void write_packages()
	{
		for (const auto& arch : this->archs) {
			auto bin_dir = utki::cat(this->comp_dir, binary_prefix, arch.first, '/');

			std::filesystem::create_directories(bin_dir);

			auto packages_path = utki::cat(bin_dir, packages_filename);

			{
				fsif::native_file packages_file(packages_path);
				fsif::file::guard packages_file_guard(packages_file, fsif::mode::create);

				// NOTE: Packages file does not have to be sorted by package name:
				// per Debian policy apt parses the file, it does not rely on ordering.
				packages_file.write(to_string(arch.second));
			}

			if (std::system(utki::cat("gzip --keep --force ", packages_path).c_str()) != 0) {
				throw std::runtime_error(utki::cat("could not gzip ", packages_path, " file"));
			}

			// xz-compressed copy of the Packages file, see
			// https://github.com/igagis/aptian/issues/1
			if (std::system(utki::cat("xz --keep --force ", packages_path).c_str()) != 0) {
				throw std::runtime_error(utki::cat("could not xz-compress ", packages_path, " file"));
			}
		}
	}
};
} // namespace

namespace {
void add_to_architectures(std::vector<unadded_package> packages, const repo_dirs& dirs)
{
	architectures archs(dirs.comp);

	for (auto& p : packages) {
		archs.add(std::move(p.pkg));
	}

	archs.write_packages();
}
} // namespace

namespace {
std::vector<std::string> list_archs(const repo_dirs& dirs)
{
	std::vector<std::string> ret;
	for (const auto& f : fsif::native_file(dirs.comp).list_dir()) {
		if (fsif::is_dir(f) && f.starts_with(binary_prefix)) {
			auto arch = fsif::as_file(f).substr(binary_prefix.size());
			ret.emplace_back(arch);
		}
	}
	return ret;
}
} // namespace

namespace {
std::vector<std::string> list_components(const repo_dirs& dirs)
{
	std::vector<std::string> ret;
	for (const auto& f : fsif::native_file(dirs.dist).list_dir()) {
		if (fsif::is_dir(f)) {
			ret.emplace_back(fsif::as_file(f));
		}
	}
	return ret;
}
} // namespace

namespace {
std::string get_cur_date(const repo_dirs& dirs)
{
	constexpr std::string_view cur_date_filename = "cur_date"sv;
	auto cur_date_path = utki::cat(dirs.tmp, cur_date_filename);

	std::filesystem::create_directories(dirs.tmp);
	if (std::system(utki::cat("date --rfc-email --utc > ", cur_date_path).c_str()) != 0) {
		throw std::runtime_error("failed to invoke 'date'");
	}
	return std::string(utki::trim(utki::make_string_view(fsif::native_file(cur_date_path).load())));
}
} // namespace

namespace {
struct file_hash_info {
	std::string path; // path within dists/<dist>
	size_t size;
	file_hashes hashes;
};

std::vector<file_hash_info> list_files_for_release(const repo_dirs& dirs)
{
	std::filesystem::create_directories(dirs.tmp);

	std::vector<file_hash_info> ret;

	for (const auto& comp_dir : fsif::native_file(dirs.dist).list_dir()) {
		if (!fsif::is_dir(comp_dir)) {
			continue;
		}
		auto comp_path = utki::cat(dirs.dist, comp_dir);
		for (const auto& arch_dir : fsif::native_file(comp_path).list_dir()) {
			if (!fsif::is_dir(arch_dir)) {
				continue;
			}
			auto arch_path = utki::cat(comp_path, arch_dir);
			for (const auto& file : fsif::native_file(arch_path).list_dir()) {
				if (fsif::is_dir(file)) {
					continue;
				}
				auto path = utki::cat(arch_path, file);

				ret.push_back( //
					{//
					 .path = utki::cat(comp_dir, arch_dir, file),
					 .size =
						 [&]() {
							 uint64_t s = fsif::native_file(path).size();
							 // on 32bit system size_t is only 32 bit, so cannot store all the file sizes
							 if constexpr (sizeof(size_t) < sizeof(uint64_t)) {
								 if (s > uint64_t(std::numeric_limits<size_t>::max())) {
									 throw std::invalid_argument(utki::cat("file too big (", s, "): ", path));
								 }
							 }
							 return size_t(s);
						 }(),
					 .hashes = get_file_hashes(dirs, path)
					}
				);
			}
		}
	}

	return ret;
}
} // namespace

namespace {
void create_release_file(const repo_dirs& dirs, std::string_view dist, std::string_view gpg)
{
	auto archs = list_archs(dirs);
	auto comps = list_components(dirs);

	std::stringstream rs;
	rs << "Origin: aptian" << '\n';
	rs << "Label: aptian" << '\n';
	rs << "Suite: " << dist << '\n';
	rs << "Codename: " << dist << '\n';
	rs << "NotAutomatic: no" << '\n';
	rs << "ButAutomaticUpgrades: no" << '\n';
	rs << "Components: " << utki::join(comps, ' ') << '\n';
	rs << "Architectures: " << utki::join(archs, ' ') << '\n';
	rs << "Date: " << get_cur_date(dirs) << '\n';

	auto files_for_release = list_files_for_release(dirs);

	rs << "MD5Sum:" << '\n';
	for (const auto& f : files_for_release) {
		rs << ' ' << f.hashes.md5 << ' ' << f.size << ' ' << f.path << '\n';
	}

	rs << "SHA1:" << '\n';
	for (const auto& f : files_for_release) {
		rs << ' ' << f.hashes.sha1 << ' ' << f.size << ' ' << f.path << '\n';
	}

	rs << "SHA256:" << '\n';
	for (const auto& f : files_for_release) {
		rs << ' ' << f.hashes.sha256 << ' ' << f.size << ' ' << f.path << '\n';
	}

	rs << "SHA512:" << '\n';
	for (const auto& f : files_for_release) {
		rs << ' ' << f.hashes.sha512 << ' ' << f.size << ' ' << f.path << '\n';
	}

	auto release_path = utki::cat(dirs.dist, release_filename);
	std::cout << "create " << utki::cat(dirs.dist_rel, release_filename) << std::endl;
	{
		fsif::native_file release_file(release_path);
		fsif::file::guard file_guard(release_file, fsif::mode::create);
		release_file.write(rs.str());
	}

	auto release_gpg_path = utki::cat(dirs.dist, release_gpg_filename);
	std::cout << "create " << utki::cat(dirs.dist_rel, release_gpg_filename) << std::endl;
	std::filesystem::remove(release_gpg_path);
	if (std::system( //
			utki::cat(
				"gpg",
				" --batch", // Use  batch  mode.  Never ask, do not allow interactive commands.
				" --armor --detach-sign --sign --no-tty --use-agent --local-user=",
				gpg,
				" --output=",
				release_gpg_path,
				' ',
				release_path
			)
				.c_str()
		) != 0)
	{
		throw std::runtime_error(utki::cat("could not create gpg signature of ", release_filename, " file"));
	}

	auto inrelease_path = utki::cat(dirs.dist, inrelease_filename);
	std::cout << "create " << utki::cat(dirs.dist_rel, inrelease_filename) << std::endl;
	std::filesystem::remove(inrelease_path);
	if (std::system( //
			utki::cat(
				"gpg --clearsign --no-tty --use-agent --local-user=",
				gpg,
				" --output=",
				inrelease_path,
				' ',
				release_path
			)
				.c_str()
		) != 0)
	{
		throw std::runtime_error(utki::cat("could not create ", inrelease_filename, " file"));
	}
}
} // namespace

namespace {
#if defined(__linux__)
/**
 * @brief Atomically exchanges two filesystem paths.
 *
 * Wrapper around the renameat2() syscall with the RENAME_EXCHANGE flag
 * (Linux >= 3.15, glibc >= 2.28). It swaps the directory entries of the two
 * paths in a single atomic operation: after the call, path1 holds whatever
 * path2 held before and vice versa.
 *
 * This is used to swap the staged dist directory in place of the real one
 * without any window where the dist directory is missing: a plain
 * rename(staging, dist) is not possible while dist exists (rename() fails
 * with ENOTEMPTY on non-empty target directories), and the fallback
 * two-step rename(dist, backup) + rename(staging, dist) leaves a tiny window
 * where dist does not exist.
 *
 * @return true if the exchange succeeded, false otherwise (in which case the
 * caller should fall back to the two-step rename).
 */
bool rename_exchange(const std::filesystem::path& path1, const std::filesystem::path& path2)
{
	if (::renameat2(AT_FDCWD, path1.c_str(), AT_FDCWD, path2.c_str(), RENAME_EXCHANGE) != 0) {
		return false;
	}
	return true;
}
#endif

/**
 * @brief Exclusive lock on an APT repository distribution.
 *
 * The lock is implemented with flock() on the <base>/dists/<dist>.lock file.
 *
 * NOTE: the lock file is placed *outside* the dists/<dist> directory (as a
 * sibling, <dist>.lock), because the dist directory is swapped atomically by
 * dist_transaction (see https://github.com/igagis/aptian/issues/8): a lock
 * file inside the dist directory would be moved away together with it, and
 * other processes would then lock a different file, defeating the purpose.
 *
 * flock() locks are released automatically by the kernel when the process
 * terminates (even if killed), so no stale lock cleanup is needed.
 *
 * If the lock cannot be acquired immediately:
 * - timeout == 0: fail immediately with an error (default behavior)
 * - timeout > 0: retry until the given number of seconds elapses
 *
 * See https://github.com/igagis/aptian/issues/7
 */
class dist_lock
{
	int fd = -1;

public:
	dist_lock(std::string_view lock_path, unsigned timeout_sec)
	{
		// ensure the directory for the lock file exists
		std::filesystem::create_directories(fsif::dir(lock_path));

		std::string lock_path_str(lock_path);

		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
		this->fd = ::open(lock_path_str.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, lock_file_mode);
		if (this->fd == -1) {
			throw std::runtime_error( //
				utki::cat("could not open lock file ", lock_path_str, ": ", std::strerror(errno))
			);
		}

		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_sec);

		for (;;) {
			if (::flock(this->fd, LOCK_EX | LOCK_NB) == 0) {
				// lock acquired
				return;
			}

			if (errno != EWOULDBLOCK) {
				const auto err = errno;
				::close(this->fd);
				this->fd = -1;
				throw std::runtime_error( //
					utki::cat("could not lock ", lock_path_str, ": ", std::strerror(err))
				);
			}

			if (std::chrono::steady_clock::now() >= deadline) {
				// lock is held by another process and the waiting timeout has elapsed
				::close(this->fd);
				this->fd = -1;
				throw std::runtime_error( //
					utki::cat(
						"repository is locked by another process: ",
						lock_path_str,
						" (use --lock-timeout to wait for the lock)"
					)
				);
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(lock_retry_interval_ms));
		}
	}

	dist_lock(const dist_lock&) = delete;
	dist_lock& operator=(const dist_lock&) = delete;
	// the lock is tied to the underlying file descriptor, moving it would
	// require transferring the descriptor and the lock state, which is not needed
	dist_lock(dist_lock&&) = delete;
	dist_lock& operator=(dist_lock&&) = delete;

	~dist_lock()
	{
		if (this->fd != -1) {
			// closing the file descriptor releases the flock() lock
			::close(this->fd);
		}
	}
};

std::filesystem::path strip_trailing_separators(std::filesystem::path path)
{
	// NOTE: std::filesystem::path::filename() returns an empty string for paths
	// ending with a separator, so strip them off before using filename()
	auto s = path.string();
	while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
		s.pop_back();
	}
	return {s};
}

// Performs modifications to the dists/<dist> directory as a transaction:
// all changes are first applied to a temporary staging copy of the dist
// directory, and only after everything succeeds the staging directory is
// atomically swapped in place of the real one. This avoids leaving the
// repository in a corrupted state if the process is interrupted in the middle
// due to an error.
// See https://github.com/igagis/aptian/issues/8
class dist_transaction
{
	std::filesystem::path dist_path;
	std::filesystem::path staging_path;
	std::filesystem::path backup_path;

public:
	dist_transaction(std::filesystem::path dist_path) :
		dist_path(strip_trailing_separators(std::move(dist_path)))
	{
		// staging and backup directories are siblings of the dist directory,
		// so that rename() happens within the same filesystem and is atomic
		this->staging_path = this->dist_path.parent_path() / (this->dist_path.filename().string() + "-tmp");
		this->backup_path = this->dist_path.parent_path() / (this->dist_path.filename().string() + "-old");

		// clean up leftover staging/backup directories from a previously
		// interrupted run
		std::filesystem::remove_all(this->staging_path);
		std::filesystem::remove_all(this->backup_path);

		if (std::filesystem::exists(this->dist_path)) {
			// stage a copy of the current dist directory
			std::filesystem::copy( //
				this->dist_path,
				this->staging_path,
				std::filesystem::copy_options::recursive
			);
		} else {
			// first add: dist directory does not exist yet
			std::filesystem::create_directories(this->dist_path);
		}
	}

	dist_transaction(const dist_transaction&) = delete;
	dist_transaction& operator=(const dist_transaction&) = delete;
	// the transaction holds filesystem state (staging/backup paths) tied to its
	// lifetime, moving it would complicate the rollback logic, which is not needed
	dist_transaction(dist_transaction&&) = delete;
	dist_transaction& operator=(dist_transaction&&) = delete;

	~dist_transaction()
	{
		// if an exception was thrown, drop the staging directory and leave the
		// original dist directory untouched
		if (std::uncaught_exceptions() != 0) {
			std::error_code ec;
			std::filesystem::remove_all(this->staging_path, ec);
			return;
		}

		// swap the staging directory in place of the dist directory
		try {
			if (!std::filesystem::exists(this->dist_path)) {
				// dist directory was removed in the meantime, nothing to swap with
				std::filesystem::rename(this->staging_path, this->dist_path);
			} else {
#if defined(__linux__)
				if (rename_exchange(this->dist_path, this->staging_path)) {
					// atomic exchange succeeded: the staging path now holds the old
					// dist directory content, so just remove it
					std::filesystem::remove_all(this->staging_path);
				} else
#endif
				{
					// fallback: two-step rename. NOTE: there is a tiny window
					// between the two renames where the dist directory does not
					// exist
					std::filesystem::rename(this->dist_path, this->backup_path);
					std::filesystem::rename(this->staging_path, this->dist_path);
					std::filesystem::remove_all(this->backup_path);
				}
			}
		} catch (const std::exception& e) {
			// NOTE: destructors must not throw; report the error and leave the
			// staging directory in place so it can be recovered manually
			std::cerr << "error: failed to swap dist directory: " << e.what() << std::endl;
			std::cerr << "staged changes are kept in " << this->staging_path.string() << std::endl;
		}
	}

	// returns the path of the staging directory, which should be used as the
	// dist directory for all modifications
	const std::filesystem::path& get_staging_path() const noexcept
	{
		return this->staging_path;
	}
};
} // namespace

void aptian::add( //
	std::string_view dir,
	std::string_view dist,
	std::string_view comp,
	utki::span<const std::string> package_paths,
	unsigned lock_timeout
)
{
	utki::assert(!dir.empty());
	utki::assert(!dist.empty());
	utki::assert(!comp.empty());
	utki::assert(!package_paths.empty());

	// lock the dist before accessing the repository, so that concurrent runs
	// do not interfere with each other
	// NOTE: the lock file is a sibling of the dist directory, not inside it,
	// because the dist directory is swapped atomically by the transaction
	// NOTE: fsif::not_dir() cannot be used here, because it strips whole
	// directory paths, so fsif::as_file() is used to get the dist name without
	// the trailing slash
	dist_lock lock( //
		utki::cat(dir, dists_subdir, fsif::as_file(dist), ".lock"),
		lock_timeout
	);

	configuration config(dir);

	repo_dirs dirs = {
		.base = std::string(dir),
		.dist_rel = utki::cat(dists_subdir, fsif::as_dir(dist)),
		.dist = utki::cat(dir, dirs.dist_rel),
		.comp = utki::cat(dirs.dist, fsif::as_dir(comp)),
		.pool = utki::cat(pool_subdir, fsif::as_dir(dist), fsif::as_dir(comp)),
		.tmp = utki::cat(dir, tmp_subdir)
	};

	auto unadded_packages = prepare_control_info(package_paths, dirs);

	add_packages_to_pool(unadded_packages, dirs);

	{
		// modify the dist directory transactionally
		dist_transaction transaction(std::filesystem::path(dirs.dist));

		// redirect all dist modifications to the staging directory
		auto staging_dirs = dirs;
		staging_dirs.dist = fsif::as_dir(transaction.get_staging_path().string());
		staging_dirs.comp = utki::cat(staging_dirs.dist, fsif::as_dir(comp));

		add_to_architectures(std::move(unadded_packages), staging_dirs);

		create_release_file(staging_dirs, dist, config.get_gpg());
	}

	std::filesystem::remove_all(dirs.tmp);

	std::cout << "done" << std::endl;
}

void aptian::rm( //
	std::string_view dir,
	std::string_view dist,
	std::string_view comp,
	std::string_view version,
	utki::span<const std::string> package_names,
	unsigned lock_timeout
)
{
	utki::assert(!dir.empty());
	utki::assert(!dist.empty());
	utki::assert(!package_names.empty());

	// lock the dist before accessing the repository, so that concurrent runs
	// do not interfere with each other
	dist_lock lock( //
		utki::cat(dir, dists_subdir, fsif::as_file(dist), ".lock"),
		lock_timeout
	);

	configuration config(dir);

	repo_dirs dirs = {
		.base = std::string(dir),
		.dist_rel = utki::cat(dists_subdir, fsif::as_dir(dist)),
		.dist = utki::cat(dir, dirs.dist_rel),
		.comp = utki::cat(dirs.dist, fsif::as_dir(comp)),
		.pool = utki::cat(pool_subdir, fsif::as_dir(dist), fsif::as_dir(comp)),
		.tmp = utki::cat(dir, tmp_subdir)
	};

	if (!fsif::native_file(dirs.dist).exists()) {
		throw std::invalid_argument( //
			utki::cat("dist directory ", dirs.dist_rel, " does not exist")
		);
	}

	// determine the components to process
	std::vector<std::string> comps;
	if (!comp.empty()) {
		comps.emplace_back(comp);
	} else {
		comps = list_components(dirs);
	}

	std::vector<std::string> matched_names;
	std::vector<std::string> removed_pool_files;

	{
		// modify the dist directory transactionally
		dist_transaction transaction(std::filesystem::path(dirs.dist));

		// redirect all dist modifications to the staging directory
		auto staging_dirs = dirs;
		staging_dirs.dist = fsif::as_dir(transaction.get_staging_path().string());

		for (const auto& c : comps) {
			auto comp_path = utki::cat(staging_dirs.dist, fsif::as_dir(c));

			if (!fsif::native_file(comp_path).exists()) {
				if (!comp.empty()) {
					// explicitly requested component does not exist
					throw std::invalid_argument( //
						utki::cat("component ", c, " does not exist in dist ", dist)
					);
				}
				continue;
			}

			architectures archs(comp_path);
			archs.load_all_archs();

			for (const auto& name : package_names) {
				auto removed = archs.remove(name, version);
				if (removed.empty()) {
					continue;
				}

				if (std::ranges::find(matched_names, name) == matched_names.end()) {
					matched_names.emplace_back(name);
				}

				for (auto& p : removed) {
					// Filename field holds the pool-relative path of the package file
					removed_pool_files.emplace_back(p.fields.filename);
				}
			}

			archs.write_packages();
		}

		if (matched_names.empty()) {
			throw std::invalid_argument("no matching packages found");
		}

		// warn about the requested package names that were not found
		for (const auto& name : package_names) {
			if (std::ranges::find(matched_names, name) == matched_names.end()) {
				std::cout << "warning: package " << name << " not found" << std::endl;
			}
		}

		create_release_file(staging_dirs, dist, config.get_gpg());
	}

	// remove the package files from the pool. NOTE: this is done after the
	// dist directory has been updated successfully, so that a failure here
	// leaves orphan files in the pool (harmless) instead of dangling
	// references in the Packages file (corrupt repository)
	for (const auto& filename : removed_pool_files) {
		auto path = utki::cat(dirs.base, filename);
		if (std::filesystem::remove(path)) {
			std::cout << "remove from pool: " << filename << std::endl;

			// remove the package directory if it became empty;
			// non-throwing variant, since the directory may still hold other versions
			std::error_code ec;
			std::filesystem::remove(fsif::dir(path), ec);
		}
	}

	std::filesystem::remove_all(dirs.tmp);

	std::cout << "done" << std::endl;
}

namespace {
// Recursively removes empty subdirectories under `root` (bottom-up), so that
// directories left empty after removing orphan pool files are pruned.
// `root` itself is not removed.
void prune_empty_subdirs(const std::filesystem::path& root)
{
	std::error_code ec;

	// collect subdirectories first, since we remove them while iterating
	std::vector<std::filesystem::path> subdirs;
	for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
		if (ec) {
			break;
		}
		if (entry.is_directory()) {
			subdirs.emplace_back(entry);
		}
	}

	for (const auto& subdir : subdirs) {
		// prune the children first, so that this directory may become empty
		prune_empty_subdirs(subdir);
		// remove() only succeeds if the directory is empty
		std::filesystem::remove(subdir, ec);
	}
}
} // namespace

namespace {

// returns the list of dists to operate on. if dist is not empty, only that dist
// is returned (throws if it does not exist), otherwise all dists under dists/
std::vector<std::string> list_dists(const std::string& base, std::string_view dist)
{
	std::vector<std::string> dists;
	if (!dist.empty()) {
		auto dist_path = utki::cat(base, dists_subdir, fsif::as_dir(dist));
		// NOTE: fsif::is_dir() is a purely syntactic check (trailing slash), so
		// exists() must be used to detect whether the dist directory is really there
		if (!fsif::native_file(dist_path).exists()) {
			throw std::invalid_argument( //
				utki::cat("dist directory ", dists_subdir, fsif::as_dir(dist), " does not exist")
			);
		}
		dists.emplace_back(dist);
	} else {
		auto dists_dir = utki::cat(base, dists_subdir);
		if (fsif::native_file(dists_dir).exists()) {
			for (const auto& f : fsif::native_file(dists_dir).list_dir()) {
				if (!fsif::is_dir(f)) {
					continue;
				}
				auto dist_name = fsif::as_file(f);
				// skip transaction staging/backup directories (see dist_transaction)
				if (dist_name.ends_with("-tmp") || dist_name.ends_with("-old")) {
					continue;
				}
				dists.emplace_back(dist_name);
			}
		}
	}
	return dists;
}

// removes from pool/<dist>/ all files that are not referenced by any Packages
// file of the dist, and prunes the directories that became empty.
// NOTE: this function does NOT acquire the dist lock; the caller must hold it
// (see https://github.com/igagis/aptian/issues/20).
// returns the number of removed files
size_t clean_dist_pool(const std::string& base, std::string_view dist)
{
	// collect all pool paths referenced by any Packages file of this dist.
	// the Filename field holds the pool-relative path, e.g.
	// "pool/focal/main/m/myci/myci_0.1.167_all.deb"
	std::unordered_set<std::string> referenced;

	auto dist_path = utki::cat(base, dists_subdir, fsif::as_dir(dist));

	// iterate over all components of this dist
	for (const auto& comp_entry : fsif::native_file(dist_path).list_dir()) {
		if (!fsif::is_dir(comp_entry)) {
			continue;
		}

		auto comp_path = utki::cat(dist_path, fsif::as_dir(fsif::as_file(comp_entry)));

		for (const auto& f : fsif::native_file(comp_path).list_dir()) {
			if (!fsif::is_dir(f) || !f.starts_with(binary_prefix)) {
				continue;
			}

			auto packages_path = utki::cat(comp_path, f, packages_filename);

			fsif::native_file packages_file(packages_path);
			if (!packages_file.exists()) {
				continue;
			}

			for (const auto& p : read_packages_file(packages_file)) {
				if (!p.fields.filename.empty()) {
					referenced.insert(p.fields.filename);
				}
			}
		}
	}

	// walk pool/<dist>/ and remove files that are not referenced by any Packages file
	auto pool_dist_path = utki::cat(base, pool_subdir, fsif::as_dir(dist));

	fsif::native_file pool_dist_file(pool_dist_path);
	if (!pool_dist_file.exists()) {
		// no pool for this dist, nothing to clean
		return 0;
	}

	size_t removed = 0;

	for (const auto& entry : std::filesystem::recursive_directory_iterator(pool_dist_path)) {
		if (!entry.is_regular_file()) {
			continue;
		}

		// compute the path relative to the repo base to match the Filename
		// field format. All paths returned by the iterator start with `base`,
		// since pool_dist_path is built from `base`
		auto path_str = entry.path().string();
		if (!path_str.starts_with(base)) {
			continue;
		}
		auto rel = path_str.substr(base.size());

		if (referenced.contains(rel)) {
			// still referenced, keep
			continue;
		}

		// orphan file - remove it
		std::cout << "remove orphan: " << rel << std::endl;
		std::error_code ec;
		std::filesystem::remove(entry.path(), ec);
		if (!ec) {
			++removed;
		}
	}

	// prune directories that became empty after removing orphan files
	prune_empty_subdirs(pool_dist_path);

	return removed;
}
} // namespace

void aptian::clean( //
	std::string_view dir,
	std::string_view dist,
	unsigned lock_timeout
)
{
	utki::assert(!dir.empty());

	// validate that dir is an aptian repository: the ctor throws if aptian.conf
	// is missing. the GPG key is not needed for cleaning, so the configuration
	// object is not used any further
	const configuration repo_config(dir);

	const std::string base(dir);

	const auto dists = list_dists(base, dist);

	size_t total_removed = 0;

	for (const auto& d : dists) {
		// lock the dist so that concurrent add/rm do not interfere: add copies
		// files into the pool before updating the Packages file, so an unlocked
		// clean could delete files that are just being added
		dist_lock lock( //
			utki::cat(base, dists_subdir, fsif::as_file(d), ".lock"),
			lock_timeout
		);

		const auto removed = clean_dist_pool(base, d);

		if (removed > 0) {
			std::cout << "dist " << d << ": removed " << removed << " orphan file(s)" << std::endl;
		}

		total_removed += removed;
	}

	if (total_removed == 0) {
		std::cout << "pool is clean" << std::endl;
	} else {
		std::cout << "removed " << total_removed << " orphan file(s) in total" << std::endl;
	}

	std::cout << "done" << std::endl;
}

void aptian::prune( //
	std::string_view dir,
	std::string_view dist,
	std::string_view comp,
	unsigned lock_timeout
)
{
	utki::assert(!dir.empty());

	const std::string base(dir);

	// validate that dir is an aptian repository and obtain the GPG key needed to
	// regenerate the release signatures after pruning
	configuration config(dir);

	const auto dists = list_dists(base, dist);

	size_t total_pruned = 0;

	for (const auto& d : dists) {
		// lock the dist for the whole operation: the registry update must not race
		// with concurrent add/rm, and the pool cleanup below must run while the
		// lock is still held (clean_dist_pool() does not lock on its own).
		// flock() locks are per open-file-description, so the lock cannot be
		// released and re-acquired via aptian::clean() without a race window
		dist_lock lock( //
			utki::cat(base, dists_subdir, fsif::as_file(d), ".lock"),
			lock_timeout
		);

		repo_dirs dirs = {
			.base = base,
			.dist_rel = utki::cat(dists_subdir, fsif::as_dir(d)),
			.dist = utki::cat(base, dirs.dist_rel),
			.comp = {},
			.pool = utki::cat(pool_subdir, fsif::as_dir(d)),
			.tmp = utki::cat(base, tmp_subdir)
		};

		// determine the components to prune
		std::vector<std::string> comps;
		if (!comp.empty()) {
			auto comp_path = utki::cat(dirs.dist, fsif::as_dir(comp));
			if (!fsif::native_file(comp_path).exists()) {
				throw std::invalid_argument( //
					utki::cat("component ", comp, " does not exist in dist ", d)
				);
			}
			comps.emplace_back(comp);
		} else {
			comps = list_components(dirs);
		}

		size_t pruned = 0;

		{
			// modify the dist directory transactionally, so that a failure leaves
			// the repository untouched (see dist_transaction)
			dist_transaction transaction(std::filesystem::path(dirs.dist));

			// redirect all dist modifications to the staging directory
			auto staging_dirs = dirs;
			staging_dirs.dist = fsif::as_dir(transaction.get_staging_path().string());

			// list_archs() (used when regenerating the Release file) lists the
			// binary-<arch> directories inside dirs.comp, so point it at a component
			// directory. pruning never removes arch directories, so any component
			// yields the correct set of architectures
			if (comps.empty()) {
				staging_dirs.comp = staging_dirs.dist;
			} else {
				staging_dirs.comp = utki::cat(staging_dirs.dist, fsif::as_dir(comps.front()));
			}

			for (const auto& c : comps) {
				auto comp_path = utki::cat(staging_dirs.dist, fsif::as_dir(c));

				if (!fsif::native_file(comp_path).exists()) {
					continue;
				}

				architectures archs(comp_path);
				archs.load_all_archs();

				const auto removed = archs.prune_older_versions();
				pruned += removed.size();

				archs.write_packages();
			}

			// only regenerate the release file if something was actually pruned,
			// to avoid unnecessarily re-signing and bumping the release date on a
			// no-op run
			if (pruned > 0) {
				create_release_file(staging_dirs, d, config.get_gpg());
			}
		}

		if (pruned == 0) {
			std::cout << "dist " << d << ": nothing to prune" << std::endl;
			continue;
		}

		// remove the .deb files of the pruned versions from the pool. this is done
		// after the dist directory has been updated successfully, and reuses the
		// clean logic: the pruned files are now unreferenced, so clean_dist_pool()
		// removes them and prunes the emptied directories
		const auto cleaned = clean_dist_pool(base, d);

		std::filesystem::remove_all(dirs.tmp);

		std::cout << "dist " << d << ": pruned " << pruned << " version(s), removed " << cleaned << " orphan file(s)"
				  << std::endl;

		total_pruned += pruned;
	}

	if (total_pruned == 0) {
		std::cout << "nothing to prune" << std::endl;
	} else {
		std::cout << "pruned " << total_pruned << " version(s) in total" << std::endl;
	}

	std::cout << "done" << std::endl;
}
