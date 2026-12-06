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

#include "cli.hpp"

#include <iostream>

#include <clargs/parser.hpp>
#include <fsif/util.hpp>
#include <utki/string.hpp>

#include "operations.hpp"

using namespace aptian;

using namespace std::string_literals;
using namespace std::string_view_literals;

extern const char* const program_version;

namespace {
constexpr std::string_view program_name = "aptian"sv;
} // namespace

namespace {
void handle_init_command(utki::span<std::string_view> args)
{
	bool help = false;
	bool force = false;
	std::string dir;
	std::string gpg;

	clargs::parser p;

	p.add( //
		"help"s,
		"show 'init' command help information"s,
		[&]() {
			help = true;
			p.stop();
		}
	);

	p.add( //
		"force"s,
		"overwrite existing configuration file if any"s,
		[&]() {
			force = true;
		}
	);

	p.add( //
		'd',
		"dir"s,
		"path to base directory for creating repository structure, must be empty"s,
		[&](std::string_view v) {
			dir = v;
		}
	);

	p.add( //
		'k',
		"gpg"s,
		"GPG key to use for signing"s,
		[&](std::string_view v) {
			gpg = v;
		}
	);

	p.parse(args);

	if (help) {
		std::cout << "initialize APT repository" << '\n';
		std::cout << '\n';
		std::cout << "Usage:" << '\n';
		std::cout << "  " << program_name << " init [--force] --dir=<base-repo-dir> --gpg=<gpg-key>" << '\n';
		std::cout << '\n';
		std::cout << "Options:" << '\n';
		std::cout << p.description();
		std::cout << '\n';
		std::cout << "Example:" << '\n';
		std::cout << "  " << program_name << " init --dir=/var/www/repo/ --gpg=mailbox@somemail.com" << '\n';
		std::cout << std::endl;
		return;
	}

	if (dir.empty()) {
		throw std::invalid_argument("--dir argument is not given");
	}
	if (gpg.empty()) {
		throw std::invalid_argument("--gpg argument is not given");
	}

	init(fsif::as_dir(dir), gpg, force);
}
} // namespace

namespace {
void handle_add_command(utki::span<std::string_view> args)
{
	bool help = false;
	std::string dir;
	std::string dist;
	std::string comp;
	unsigned lock_timeout = 0;

	clargs::parser p;

	p.add( //
		"help"s,
		"show 'add' command help information"s,
		[&]() {
			help = true;
			p.stop();
		}
	);

	p.add( //
		'd',
		"dir"s,
		"path to base directory of APT repository"s,
		[&](std::string_view v) {
			dir = v;
		}
	);

	p.add( //
		"dist"s,
		"name of *nix distribution, e.g. 'bookworm', 'jammy'"s,
		[&](std::string_view v) {
			dist = v;
		}
	);

	p.add( //
		"comp"s,
		"name of APT component, e.g. 'main'"s,
		[&](std::string_view v) {
			comp = v;
		}
	);

	p.add( //
		"lock-timeout"s,
		"lock waiting timeout in seconds, 0 means fail immediately if the repository is locked by another process"s,
		[&](std::string_view v) {
			try {
				lock_timeout = static_cast<unsigned>(std::stoul(std::string(v)));
			} catch (const std::exception&) {
				throw std::invalid_argument(utki::cat("invalid --lock-timeout value: ", v));
			}
		}
	);

	auto packages = p.parse(args);

	if (help) {
		std::cout << "add packages to APT repository" << '\n';
		std::cout << '\n';
		std::cout << "Usage:" << '\n';
		std::cout
			<< "  " << program_name
			<< " add [--lock-timeout=<seconds>] --dir=<repo-base-dir> --dist=<distribution> --comp=<component>"
			<< " package1.deb [package2.deb ...]" << '\n';
		std::cout << '\n';
		std::cout << "Options:" << '\n';
		std::cout << p.description();
		std::cout << '\n';
		std::cout << "Example:" << '\n';
		std::cout << "  " << program_name
				  << " add --dir=/var/www/repo/ --dist=bookworm --comp=main my-package_1.0.0_amd64.deb" << '\n';
		std::cout << std::endl;
		return;
	}

	if (dir.empty()) {
		throw std::invalid_argument("--dir argument is not given");
	}
	if (dist.empty()) {
		throw std::invalid_argument("--dist argument is not given");
	}
	if (comp.empty()) {
		throw std::invalid_argument("--comp argument is not given");
	}
	if (packages.empty()) {
		throw std::invalid_argument("no package files given");
	}

	add( //
		fsif::as_dir(dir),
		dist,
		comp,
		packages,
		lock_timeout
	);
}
} // namespace

namespace {
void handle_rm_command(utki::span<std::string_view> args)
{
	bool help = false;
	std::string dir;
	std::string dist;
	std::string comp;
	std::string version;
	unsigned lock_timeout = 0;

	clargs::parser p;

	p.add( //
		"help"s,
		"show 'rm' command help information"s,
		[&]() {
			help = true;
			p.stop();
		}
	);

	p.add( //
		'd',
		"dir"s,
		"path to base directory of APT repository"s,
		[&](std::string_view v) {
			dir = v;
		}
	);

	p.add( //
		"dist"s,
		"name of *nix distribution, e.g. 'bookworm', 'jammy'"s,
		[&](std::string_view v) {
			dist = v;
		}
	);

	p.add( //
		"comp"s,
		"name of APT component, e.g. 'main'; if not given, remove from all components"s,
		[&](std::string_view v) {
			comp = v;
		}
	);

	p.add( //
		"version"s,
		"version of the package to remove; if not given, remove all versions"s,
		[&](std::string_view v) {
			version = v;
		}
	);

	p.add( //
		"lock-timeout"s,
		"lock waiting timeout in seconds, 0 means fail immediately if the repository is locked by another process"s,
		[&](std::string_view v) {
			try {
				lock_timeout = static_cast<unsigned>(std::stoul(std::string(v)));
			} catch (const std::exception&) {
				throw std::invalid_argument(utki::cat("invalid --lock-timeout value: ", v));
			}
		}
	);

	auto packages = p.parse(args);

	if (help) {
		std::cout << "remove packages from APT repository" << '\n';
		std::cout << '\n';
		std::cout << "Usage:" << '\n';
		std::cout
			<< "  " << program_name
			<< " rm [--comp=<component>] [--version=<version>] [--lock-timeout=<seconds>]"
			<< " --dir=<repo-base-dir> --dist=<distribution> package1 [package2 ...]" << '\n';
		std::cout << '\n';
		std::cout << "Options:" << '\n';
		std::cout << p.description();
		std::cout << '\n';
		std::cout << "Example:" << '\n';
		std::cout
			<< "  " << program_name
			<< " rm --dir=/var/www/repo/ --dist=bookworm --comp=main my-package" << '\n';
		std::cout << std::endl;
		return;
	}

	if (dir.empty()) {
		throw std::invalid_argument("--dir argument is not given");
	}
	if (dist.empty()) {
		throw std::invalid_argument("--dist argument is not given");
	}
	if (packages.empty()) {
		throw std::invalid_argument("no package names given");
	}

	rm( //
		fsif::as_dir(dir),
		dist,
		comp,
		version,
		packages,
		lock_timeout
	);
}
} // namespace

namespace {
void handle_clean_command(utki::span<std::string_view> args)
{
	bool help = false;
	std::string dir;
	std::string dist;
	unsigned lock_timeout = 0;

	clargs::parser p;

	p.add( //
		"help"s,
		"show 'clean' command help information"s,
		[&]() {
			help = true;
			p.stop();
		}
	);

	p.add( //
		'd',
		"dir"s,
		"path to base directory of APT repository"s,
		[&](std::string_view v) {
			dir = v;
		}
	);

	p.add( //
		"dist"s,
		"name of *nix distribution, e.g. 'bookworm', 'jammy'; if not given, clean all distributions"s,
		[&](std::string_view v) {
			dist = v;
		}
	);

	p.add( //
		"lock-timeout"s,
		"lock waiting timeout in seconds, 0 means fail immediately if the repository is locked by another process"s,
		[&](std::string_view v) {
			try {
				lock_timeout = static_cast<unsigned>(std::stoul(std::string(v)));
			} catch (const std::exception&) {
				throw std::invalid_argument(utki::cat("invalid --lock-timeout value: ", v));
			}
		}
	);

	p.parse(args);

	if (help) {
		std::cout << "clean APT repository pool" << '\n';
		std::cout << '\n';
		std::cout
			<< "Removes all files from the pool that are not referenced by any Packages file." << '\n';
		std::cout << '\n';
		std::cout << "Usage:" << '\n';
		std::cout
			<< "  " << program_name
			<< " clean [--dist=<distribution>] [--lock-timeout=<seconds>] --dir=<repo-base-dir>" << '\n';
		std::cout << '\n';
		std::cout << "Options:" << '\n';
		std::cout << p.description();
		std::cout << '\n';
		std::cout << "Example:" << '\n';
		std::cout << "  " << program_name << " clean --dir=/var/www/repo/" << '\n';
		std::cout << std::endl;
		return;
	}

	if (dir.empty()) {
		throw std::invalid_argument("--dir argument is not given");
	}

	clean( //
		fsif::as_dir(dir),
		dist,
		lock_timeout
	);
}

void handle_prune_command(utki::span<std::string_view> args)
{
	bool help = false;
	std::string dir;
	std::string dist;
	std::string comp;
	unsigned lock_timeout = 0;

	clargs::parser p;

	p.add( //
		"help"s,
		"show 'prune' command help information"s,
		[&]() {
			help = true;
			p.stop();
		}
	);

	p.add( //
		'd',
		"dir"s,
		"path to base directory of APT repository"s,
		[&](std::string_view v) {
			dir = v;
		}
	);

	p.add( //
		"dist"s,
		"name of *nix distribution, e.g. 'bookworm', 'jammy'; if not given, prune all distributions"s,
		[&](std::string_view v) {
			dist = v;
		}
	);

	p.add( //
		"comp"s,
		"name of component, e.g. 'main'; if not given, prune all components"s,
		[&](std::string_view v) {
			comp = v;
		}
	);

	p.add( //
		"lock-timeout"s,
		"lock waiting timeout in seconds, 0 means fail immediately if the repository is locked by another process"s,
		[&](std::string_view v) {
			try {
				lock_timeout = static_cast<unsigned>(std::stoul(std::string(v)));
			} catch (const std::exception&) {
				throw std::invalid_argument(utki::cat("invalid --lock-timeout value: ", v));
			}
		}
	);

	p.parse(args);

	if (help) {
		std::cout << "prune APT repository" << '\n';
		std::cout << '\n';
		std::cout << "Removes all versions of each package except the latest one (the latest is determined" << '\n';
		std::cout << "by Debian version comparison), and cleans up the orphaned package files from the pool." << '\n';
		std::cout << '\n';
		std::cout << "Usage:" << '\n';
		std::cout << "  " << program_name << " prune [--dist=<distribution>] [--comp=<component>]" << '\n';
		std::cout << "                                 [--lock-timeout=<seconds>] --dir=<repo-base-dir>" << '\n';
		std::cout << '\n';
		std::cout << "Options:" << '\n';
		std::cout << p.description();
		std::cout << '\n';
		std::cout << "Example:" << '\n';
		std::cout << "  " << program_name << " prune --dir=/var/www/repo/" << '\n';
		std::cout << std::endl;
		return;
	}

	if (dir.empty()) {
		throw std::invalid_argument("--dir argument is not given");
	}

	prune( //
		fsif::as_dir(dir),
		dist,
		comp,
		lock_timeout
	);
}
} // namespace

namespace {
void handle_command(std::string_view command, utki::span<std::string_view> args)
{
	if (command == "init") {
		handle_init_command(args);
	} else if (command == "add") {
		handle_add_command(args);
	} else if (command == "rm") {
		handle_rm_command(args);
	} else if (command == "clean") {
		handle_clean_command(args);
	} else if (command == "prune") {
		handle_prune_command(args);
	} else {
		std::stringstream ss;
		ss << "invalid commad given: " << command;
		throw std::invalid_argument(ss.str());
	}
}
} // namespace

namespace {

void print_commands_list()
{
	std::cout << "Commands:" << "\n";
	std::cout << "  init   initialize APT repository directory structure" << "\n";
	std::cout << "  add    add debian packages to an APT repository" << "\n";
	std::cout << "  rm     remove debian packages from an APT repository" << "\n";
	std::cout << "  clean  remove unreferenced files from the pool" << "\n";
	std::cout << "  prune  remove all but the latest version of each package" << "\n";
}

void print_help(std::string_view args_description)
{
	std::cout << program_name << ' ' << program_version << " - Debian APT repository management tool" << "\n";
	std::cout << "\n";
	std::cout << "Usage:" << "\n";
	std::cout << "  " << program_name << " [options] <command> [--help] [command arguments]" << "\n";
	std::cout << "\n";
	print_commands_list();
	std::cout << "\n";
	std::cout << "Options:" << "\n";
	std::cout << args_description << std::endl;
}
} // namespace

int aptian::handle_cli(int argc, const char** argv)
{
	bool no_action = true;

	clargs::parser p;

	p.add( //
		"help",
		"print help message",
		[&]() {
			print_help(p.description());
			p.stop();
			no_action = false;
		}
	);

	p.add( //
		"version",
		"print program version",
		[&]() {
			std::cout << program_name << ' ' << program_version << std::endl;
			p.stop();
			no_action = false;
		}
	);

	p.add([&](std::string_view command, utki::span<std::string_view> cmd_args) {
		handle_command(command, cmd_args);
		no_action = false;
	});

	p.parse(argc, argv);

	if (no_action) {
		std::cout << "ERROR: no command given. Run with --help to see available commands." << std::endl;
		return 1;
	}

	return 0;
}
