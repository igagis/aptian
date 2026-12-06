#include <tst/set.hpp>
#include <tst/check.hpp>

#include <ostream>
#include <vector>

#include <aptian/operations.hpp>

namespace{
const tst::set set("operations", [](tst::suite& suite){ // NOLINT
	// the test cases are derived from the Debian policy version comparison rules
	// and dpkg's own vercmp test vectors; see
	// https://www.debian.org/doc/debian-policy/ch-controlfields.html#version
	suite.add("dpkg_vercmp", [](){
		struct test_case {
			const char* v1;
			const char* v2;
			// expected sign of dpkg_vercmp(v1, v2): <0, 0 or >0
			int expected_sign;
		};

		const std::vector<test_case> test_cases{
			// identical versions
			{.v1 = "1.0", .v2 = "1.0", .expected_sign = 0},
			{.v1 = "", .v2 = "", .expected_sign = 0},

			// basic numeric comparison (digits compared as integers, not
			// lexicographically)
			{.v1 = "1.0", .v2 = "2.0", .expected_sign = -1},
			{.v1 = "2.0", .v2 = "1.0", .expected_sign = 1},
			{.v1 = "1.0", .v2 = "1.0.1", .expected_sign = -1},
			{.v1 = "9.0", .v2 = "10.0", .expected_sign = -1},
			{.v1 = "1.9", .v2 = "1.10", .expected_sign = -1},
			{.v1 = "1.02", .v2 = "1.2", .expected_sign = 0}, // leading zeros are insignificant

			// epoch comparison (an epoch always beats a missing epoch)
			{.v1 = "1.0", .v2 = "1:1.0", .expected_sign = -1},
			{.v1 = "1:1.0", .v2 = "1.0", .expected_sign = 1},
			{.v1 = "1:00.1", .v2 = "2:00.2", .expected_sign = -1},
			{.v1 = "2:1.0", .v2 = "1:2.0", .expected_sign = 1},
			{.v1 = "1:1.0", .v2 = "1:1.0", .expected_sign = 0},
			{.v1 = "0:1.0", .v2 = "1.0", .expected_sign = 0}, // explicit epoch 0 equals missing epoch

			// '~' sorts before everything, including the end of string
			{.v1 = "1.0~rc1", .v2 = "1.0", .expected_sign = -1},
			{.v1 = "1.0", .v2 = "1.0~rc1", .expected_sign = 1},
			{.v1 = "1.0~", .v2 = "1.0", .expected_sign = -1},
			{.v1 = "1.0~~", .v2 = "1.0~", .expected_sign = -1},
			{.v1 = "1.0~alpha", .v2 = "1.0~beta", .expected_sign = -1},
			{.v1 = "1.0~beta", .v2 = "1.0~alpha", .expected_sign = 1},
			// a second '~' sorts before the letter 'b'
			{.v1 = "1.0~a~b", .v2 = "1.0~a~~", .expected_sign = 1},

			// '+' sorts after everything except '~'
			{.v1 = "1.0", .v2 = "1.0+", .expected_sign = -1},
			{.v1 = "1.0+", .v2 = "1.0", .expected_sign = 1},
			{.v1 = "1.0+foo", .v2 = "1.0", .expected_sign = 1},
			{.v1 = "1.0+", .v2 = "1.0+1", .expected_sign = -1},
			{.v1 = "1.0+a", .v2 = "1.0+b", .expected_sign = -1},

			// revision (after the last '-') comparison
			{.v1 = "1.0-1", .v2 = "1.0-2", .expected_sign = -1},
			{.v1 = "1.0-2", .v2 = "1.0-1", .expected_sign = 1},
			{.v1 = "1.0-1", .v2 = "1.0-1", .expected_sign = 0},
			{.v1 = "1.0", .v2 = "1.0-1", .expected_sign = -1}, // a revision beats no revision
			{.v1 = "1.0-1", .v2 = "1.0", .expected_sign = 1},

			// letters sort before other non-digit characters and after '~'
			{.v1 = "1.0~", .v2 = "1.0a", .expected_sign = -1},
			{.v1 = "1.0a", .v2 = "1.0b", .expected_sign = -1},

			// combined epoch, upstream and revision
			{.v1 = "1:1.0~b", .v2 = "1:1.0", .expected_sign = -1},
			{.v1 = "1:1.0", .v2 = "1:1.0+", .expected_sign = -1},
			{.v1 = "1:1.0-1", .v2 = "1:1.0-2", .expected_sign = -1},
			{.v1 = "2:1.0", .v2 = "1:1.0-1", .expected_sign = 1},
		};

		for (const auto& tc : test_cases) {
			const int res = aptian::dpkg_vercmp(tc.v1, tc.v2);
			const int res_sign = (res < 0) ? -1 : (res > 0 ? 1 : 0);

			tst::check( //
				res_sign == tc.expected_sign,
				[&](std::ostream& o) {
					o << "dpkg_vercmp(\"" << tc.v1 << "\", \"" << tc.v2 << "\") = " << res << ", expected sign "
					  << tc.expected_sign;
				}
			);
		}
	});
});
} // namespace