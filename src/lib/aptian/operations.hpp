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

#pragma once

#include <string_view>

#include <utki/span.hpp>

namespace aptian {

void init( //
	std::string_view dir,
	std::string_view gpg,
	bool force = false
);

void add( //
	std::string_view dir,
	std::string_view dist,
	std::string_view comp,
	utki::span<const std::string> package_paths,
	// lock waiting timeout in seconds; 0 - fail immediately if the repository is locked
	unsigned lock_timeout = 0
);

void rm( //
	std::string_view dir,
	std::string_view dist,
	// component to remove from; empty - remove from all components
	std::string_view comp,
	// version to remove; empty - remove all versions of the package
	std::string_view version,
	utki::span<const std::string> package_names,
	// lock waiting timeout in seconds; 0 - fail immediately if the repository is locked
	unsigned lock_timeout = 0
);

void clean( //
	std::string_view dir,
	// distribution to clean the pool of; empty - clean all distributions
	std::string_view dist,
	// lock waiting timeout in seconds; 0 - fail immediately if the repository is locked
	unsigned lock_timeout = 0
);

void prune( //
	std::string_view dir,
	// distribution to prune; empty - prune all distributions
	std::string_view dist,
	// component to prune; empty - prune all components
	std::string_view comp,
	// lock waiting timeout in seconds; 0 - fail immediately if the repository is locked
	unsigned lock_timeout = 0
);

// compares two Debian package version strings according to dpkg's version
// comparison rules (epoch:upstream-revision).
// returns a negative value if v1 < v2, zero if equal, positive if v1 > v2.
int dpkg_vercmp(std::string_view v1, std::string_view v2);

} // namespace aptian
