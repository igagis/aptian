#include <tst/set.hpp>
#include <tst/check.hpp>

#include <fsif/span_file.hpp>
#include <fsif/native_file.hpp>

#include <filesystem>
#include <fstream>
#include <vector>

#include <aptian/packages.hpp>

using namespace std::string_literals;
using namespace std::string_view_literals;

// size of the sample .deb file recorded in the test Packages entries
constexpr size_t sample_deb_size = 167312;

// maximum number of parent directories to ascend when searching for the sample data file
constexpr int max_sample_search_depth = 5;

namespace{
const tst::set set("packages", [](tst::suite& suite){ // NOLINT
    suite.add("parse_2_packages", [](){
        std::vector<aptian::package> expected{
            "Package: libantigrain0-dbg" "\n"
            "Source: libantigrain" "\n"
            "Version: 2.8.7" "\n"
            "Architecture: amd64" "\n"
            "Maintainer: Ivan Gagis <igagis@gmail.com>" "\n"
            "Installed-Size: 189" "\n"
            "Depends: libantigrain0 (= 2.8.7)" "\n"
            "Section: debug" "\n"
            "Priority: extra" "\n"
            "Description: debugging symbols for libantigrain0 package." "\n"
            "Build-Ids: 1b017cdcff1ccdaeea6fc28e73fb94fe0f2abc1a" "\n"
            "Filename: pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb" "\n"
            "MD5sum: 1ce93b01faf88feb4603ab26d14ac9d8" "\n"
            "SHA1: c5537f5947cfdc8c91139cb35a7f6c35f56bffc1" "\n"
            "SHA256: b1f9a1227804979de77875a2d65096cd1e92cbacb409d31d8478384d6fecc9e2" "\n"
            "SHA512: cf98478027c4e054ee47f381cad2125454227eb68a9d20400da77a41989f59441d3d9b41216cd4dbe1eb337801b5996c1d897c8a7bf6f615a13979cb998b493b" "\n"
            "Size: 167312"sv,

            "Package: libaumiks-dev" "\n"
            "Source: libaumiks" "\n"
            "Version: 0.3.30" "\n"
            "Architecture: all" "\n"
            "Maintainer: Ivan Gagis <igagis@gmail.com>" "\n"
            "Installed-Size: 192" "\n"
            "Depends: libaumiks0 (= 0.3.30), libaumiks0-dbg (= 0.3.30), libfsif-dev, libaudout-dev" "\n"
            "Suggests: libaumiks-doc" "\n"
            "Section: devel" "\n"
            "Priority: extra" "\n"
            "Description: Audio mixing and playback engine in C++." "\n"
            " libaumiks is a library written in C++ which allows easy audio playback." "\n"
            " It has sound mixer for playing several sounds simultaneously." "\n"
            "Filename: pool/focal/main/liba/libaumiks/libaumiks-dev_0.3.30_all.deb" "\n"
            "MD5sum: 0082880df1082463f3ad3ff5ce5ebaf8" "\n"
            "SHA1: b845f92bd21696d50651896310bc84eea205053d" "\n"
            "SHA256: c729d04ea5b67837481f915033c89cc873dfefd423b5f7def1e9e1b099678de0" "\n"
            "SHA512: 1d23aebc473582fc62780a756778b5dd21c85f2574f79ca689b8a74cd01d67395a935b73edd424c8b34926529877766d816a98d0e66fdee89764c95555dae75b" "\n"
            "Size: 27548"sv,
        };

        const auto expected_string = aptian::to_string(expected);

        // std::cout << "exp str = " << expected_string << std::endl;

        fsif::span_file fi(expected_string);
        auto packages = aptian::read_packages_file(fi);

        // std::cout << "packages[0] = " << packages[1].to_string() << std::endl;
        // std::cout << "expected[0] = " << expected[1].to_string() << std::endl;

        tst::check_eq(packages.size(), expected.size());
        tst::check_eq(packages[0].to_string(), expected[0].to_string());
        tst::check_eq(packages[1].to_string(), expected[1].to_string());

        tst::check_eq(std::string(packages[0].fields.package), std::string("libantigrain0-dbg"));
        tst::check_eq(std::string(packages[0].fields.version), std::string("2.8.7"));
        tst::check_eq(std::string(packages[0].fields.filename), std::string("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"));

        tst::check_eq(std::string(packages[1].fields.package), std::string("libaumiks-dev"));
        tst::check_eq(std::string(packages[1].fields.version), std::string("0.3.30"));
        tst::check_eq(std::string(packages[1].fields.filename), std::string("pool/focal/main/liba/libaumiks/libaumiks-dev_0.3.30_all.deb"));
    });

    suite.add("package_copy_constructor", [](){
        aptian::package p1(
            "Package: libantigrain0-dbg" "\n"
            "Source: libantigrain" "\n"
            "Version: 2.8.7" "\n"
            "Architecture: amd64" "\n"
            "Maintainer: Ivan Gagis <igagis@gmail.com>" "\n"
            "Installed-Size: 189" "\n"
            "Depends: libantigrain0 (= 2.8.7)" "\n"
            "Section: debug" "\n"
            "Priority: extra" "\n"
            "Description: debugging symbols for libantigrain0 package." "\n"
            "Build-Ids: 1b017cdcff1ccdaeea6fc28e73fb94fe0f2abc1a" "\n"
            "Filename: pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb" "\n"
            "MD5sum: 1ce93b01faf88feb4603ab26d14ac9d8" "\n"
            "SHA1: c5537f5947cfdc8c91139cb35a7f6c35f56bffc1" "\n"
            "SHA256: b1f9a1227804979de77875a2d65096cd1e92cbacb409d31d8478384d6fecc9e2" "\n"
            "SHA512: cf98478027c4e054ee47f381cad2125454227eb68a9d20400da77a41989f59441d3d9b41216cd4dbe1eb337801b5996c1d897c8a7bf6f615a13979cb998b493b" "\n"
            "Size: 167312" "\n"sv
        );

        aptian::package p2(p1);

        tst::check_eq(p1.fields.package, p2.fields.package);
        tst::check_eq(p1.fields.version, p2.fields.version);
        tst::check_eq(p1.fields.architecture, p2.fields.architecture);
        tst::check_eq(p1.fields.source, p2.fields.source);
        tst::check_eq(p1.fields.filename, p2.fields.filename);

        tst::check_ne(p1.fields.package.data(), p2.fields.package.data());
        tst::check_ne(p1.fields.version.data(), p2.fields.version.data());
        tst::check_ne(p1.fields.architecture.data(), p2.fields.architecture.data());
        tst::check_ne(p1.fields.source.data(), p2.fields.source.data());
        tst::check_ne(p1.fields.filename.data(), p2.fields.filename.data());

        tst::check_eq(std::string(p1.fields.package), std::string("libantigrain0-dbg"sv));
        tst::check_eq(std::string(p1.fields.version), std::string("2.8.7"sv));
        tst::check_eq(std::string(p1.fields.architecture), std::string("amd64"sv));
        tst::check_eq(std::string(p1.fields.source), std::string("libantigrain"sv));
        tst::check_eq(std::string(p1.fields.filename), std::string("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"sv));
    });

    suite.add("package_append", [](){
        aptian::package p(
            "Package: libantigrain0-dbg\n"
            "Version: 2.8.7\n"
            "Architecture: amd64\n"
        );

        const aptian::file_hashes hashes{
            .md5 = "1ce93b01faf88feb4603ab26d14ac9d8",
            .sha1 = "c5537f5947cfdc8c91139cb35a7f6c35f56bffc1",
            .sha256 = "b1f9a1227804979de77875a2d65096cd1e92cbacb409d31d8478384d6fecc9e2",
            .sha512 = "cf98478027c4e054ee47f381cad2125454227eb68a9d20400da77a41989f59441d3d9b41216cd4dbe1eb337801b5996c1d897c8a7bf6f615a13979cb998b493b",
        };

        p.append("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"sv, sample_deb_size, hashes);

        tst::check_eq(std::string(p.fields.package), std::string("libantigrain0-dbg"));
        tst::check_eq(std::string(p.fields.version), std::string("2.8.7"));
        tst::check_eq(std::string(p.fields.architecture), std::string("amd64"));
        tst::check_eq(std::string(p.fields.filename), std::string("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"));

        const auto str = p.to_string();
        tst::check(str.find("Size: 167312\n"sv) != std::string::npos);
        tst::check(str.find("Filename: pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb\n"sv) != std::string::npos);
        tst::check(str.find("MD5sum: " + hashes.md5 + "\n") != std::string::npos);
        tst::check(str.find("SHA1: " + hashes.sha1 + "\n") != std::string::npos);
        tst::check(str.find("SHA256: " + hashes.sha256 + "\n") != std::string::npos);
        tst::check(str.find("SHA512: " + hashes.sha512 + "\n") != std::string::npos);
    });

    suite.add("add_new_package_roundtrip", [](){
        // simulate the 'add' workflow: package parsed from control info,
        // then file info appended, serialized into Packages file content,
        // and parsed back - the result must be identical.
        aptian::package original(
            "Package: libantigrain0-dbg\n"
            "Source: libantigrain\n"
            "Version: 2.8.7\n"
            "Architecture: amd64\n"
            "Maintainer: Ivan Gagis <igagis@gmail.com>\n"
            "Depends: libantigrain0 (= 2.8.7)\n"
            "Description: debugging symbols for libantigrain0 package.\n"
        );

        const aptian::file_hashes hashes{
            .md5 = "1ce93b01faf88feb4603ab26d14ac9d8",
            .sha1 = "c5537f5947cfdc8c91139cb35a7f6c35f56bffc1",
            .sha256 = "b1f9a1227804979de77875a2d65096cd1e92cbacb409d31d8478384d6fecc9e2",
            .sha512 = "cf98478027c4e054ee47f381cad2125454227eb68a9d20400da77a41989f59441d3d9b41216cd4dbe1eb337801b5996c1d897c8a7bf6f615a13979cb998b493b",
        };

        original.append("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"sv, sample_deb_size, hashes);

        // serialize as it would be written to the Packages file
        const auto packages_file_content = aptian::to_string(utki::make_span(&original, 1));

        // parse it back
        fsif::span_file fi(packages_file_content);
        auto packages = aptian::read_packages_file(fi);

        tst::check_eq(packages.size(), size_t(1));

        const auto& p = packages[0];
        tst::check_eq(std::string(p.fields.package), std::string("libantigrain0-dbg"));
        tst::check_eq(std::string(p.fields.source), std::string("libantigrain"));
        tst::check_eq(std::string(p.fields.version), std::string("2.8.7"));
        tst::check_eq(std::string(p.fields.architecture), std::string("amd64"));
        tst::check_eq(std::string(p.fields.filename), std::string("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"));
        tst::check_eq(p.get_name(), std::string("libantigrain"));

        // unmodeled fields must survive the round trip too
        const auto str = p.to_string();
        tst::check(str.find("Maintainer: Ivan Gagis <igagis@gmail.com>\n") != std::string::npos);
        tst::check(str.find("Depends: libantigrain0 (= 2.8.7)\n") != std::string::npos);
        tst::check(str.find("Size: 167312\n") != std::string::npos);
        tst::check(str.find("MD5sum: " + hashes.md5 + "\n") != std::string::npos);
        tst::check(str.find("SHA1: " + hashes.sha1 + "\n") != std::string::npos);
        tst::check(str.find("SHA256: " + hashes.sha256 + "\n") != std::string::npos);
        tst::check(str.find("SHA512: " + hashes.sha512 + "\n") != std::string::npos);

        // re-serialization must be stable (idempotent)
        tst::check_eq(p.to_string(), str);

        // and the parsed package must equal the original one
        tst::check(p == original);
    });

    suite.add("parse_real_packages_file", [](){
        // real-life Packages file from Debian stable main (first 50 packages),
        // with multi-line fields (Tag:, Description-md5 continuation),
        // different field order and no SHA1/SHA512 hashes.
        // Locate the sample Packages file. The test runner (prorab) changes the
        // working directory to this module's makefile directory before running the
        // test, and __FILE__ may be either absolute or relative to the build root
        // depending on how the compiler was invoked, so search from both the source
        // file's directory and the current working directory.
        const std::vector<std::string> search_bases{
            std::string(std::filesystem::path{__FILE__}.parent_path()) + '/',
            std::filesystem::current_path().string() + '/',
        };
        std::string sample_path;
        for (const auto& base : search_bases) {
            std::string path = base;
            for (int i = 0; i < max_sample_search_depth; ++i) {
                const auto candidate = path + "samples/Packages.debian";
                std::ifstream probe(candidate);
                if (probe.good()) {
                    sample_path = candidate;
                    break;
                }
                path += "../";
            }
            if (!sample_path.empty()) {
                break;
            }
        }
        if (sample_path.empty()) {
            throw std::runtime_error("samples/Packages.debian not found relative to " + std::string(__FILE__));
        }

        fsif::native_file fi(sample_path);
        auto packages = aptian::read_packages_file(fi);

        tst::check(packages.size() > 0);

        // first package in the file
        const auto& p = packages[0];
        tst::check_eq(std::string(p.fields.package), std::string("0ad"));
        tst::check_eq(std::string(p.fields.version), std::string("0.27.0-2+b1"));
        tst::check_eq(std::string(p.fields.architecture), std::string("amd64"));
        tst::check_eq(std::string(p.fields.filename), std::string("pool/main/0/0ad/0ad_0.27.0-2+b1_amd64.deb"));
        // Source field has version in parentheses, get_name() returns it as-is
        tst::check_eq(p.get_name(), std::string("0ad (0.27.0-2)"));

        // all packages must have required fields parsed
        for (const auto& pkg : packages) {
            tst::check(!pkg.fields.package.empty());
            tst::check(!pkg.fields.version.empty());
            tst::check(!pkg.fields.architecture.empty());
            tst::check(!pkg.fields.filename.empty());
        }

        // round trip: serialization must re-parse to the same packages
        const auto serialized = aptian::to_string(utki::make_span(packages));
        fsif::span_file fi2(serialized);
        auto packages2 = aptian::read_packages_file(fi2);
        tst::check_eq(packages2.size(), packages.size());
        for (size_t i = 0; i < packages.size(); ++i) {
            tst::check(packages2[i] == packages[i]);
        }
    });

    suite.add("package_get_name", [](){
        aptian::package p_no_source(
            "Package: libantigrain0-dbg\n"
            "Version: 2.8.7\n"
            "Architecture: amd64\n"
        );
        tst::check_eq(p_no_source.get_name(), std::string("libantigrain0-dbg"));

        aptian::package p_with_source(
            "Package: libantigrain0-dbg\n"
            "Source: libantigrain\n"
            "Version: 2.8.7\n"
            "Architecture: amd64\n"
        );
        tst::check_eq(p_with_source.get_name(), std::string("libantigrain"));
    });

    suite.add("package_equality", [](){
        const std::string control =
            "Package: libantigrain0-dbg\n"
            "Version: 2.8.7\n"
            "Architecture: amd64\n";

        aptian::package p1(control);
        aptian::package p2(control);

        tst::check(p1 == p2);

        aptian::package p3(control + "Filename: pool/x.deb\n");
        tst::check(!(p1 == p3));

        const aptian::file_hashes h1{.md5 = "a", .sha1 = "b", .sha256 = "c", .sha512 = "d"};
        const aptian::file_hashes h2{.md5 = "a", .sha1 = "b", .sha256 = "c", .sha512 = "d"};
        const aptian::file_hashes h3{.md5 = "a", .sha1 = "b", .sha256 = "c", .sha512 = "e"};
        tst::check(h1 == h2);
        tst::check(!(h1 == h3));
    });

    suite.add("package_invalid_control", [](){
        // missing Package:
        bool thrown = false;
        try {
            aptian::package p(
                "Version: 2.8.7\n"
                "Architecture: amd64\n"
            );
        } catch (const std::invalid_argument&) {
            thrown = true;
        }
        tst::check(thrown);

        // missing Version:
        thrown = false;
        try {
            aptian::package p(
                "Package: libantigrain0-dbg\n"
                "Architecture: amd64\n"
            );
        } catch (const std::invalid_argument&) {
            thrown = true;
        }
        tst::check(thrown);

        // missing Architecture:
        thrown = false;
        try {
            aptian::package p(
                "Package: libantigrain0-dbg\n"
                "Version: 2.8.7\n"
            );
        } catch (const std::invalid_argument&) {
            thrown = true;
        }
        tst::check(thrown);
    });

    suite.add("package_move_constructor", [](){
        aptian::package p1(
            "Package: libantigrain0-dbg" "\n"
            "Source: libantigrain" "\n"
            "Version: 2.8.7" "\n"
            "Architecture: amd64" "\n"
            "Maintainer: Ivan Gagis <igagis@gmail.com>" "\n"
            "Installed-Size: 189" "\n"
            "Depends: libantigrain0 (= 2.8.7)" "\n"
            "Section: debug" "\n"
            "Priority: extra" "\n"
            "Description: debugging symbols for libantigrain0 package." "\n"
            "Build-Ids: 1b017cdcff1ccdaeea6fc28e73fb94fe0f2abc1a" "\n"
            "Filename: pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb" "\n"
            "MD5sum: 1ce93b01faf88feb4603ab26d14ac9d8" "\n"
            "SHA1: c5537f5947cfdc8c91139cb35a7f6c35f56bffc1" "\n"
            "SHA256: b1f9a1227804979de77875a2d65096cd1e92cbacb409d31d8478384d6fecc9e2" "\n"
            "SHA512: cf98478027c4e054ee47f381cad2125454227eb68a9d20400da77a41989f59441d3d9b41216cd4dbe1eb337801b5996c1d897c8a7bf6f615a13979cb998b493b" "\n"
            "Size: 167312" "\n"sv
        );

        aptian::package p2(std::move(p1));

        // NOLINTNEXTLINE(bugprone-use-after-move)
        p1.fields.filename = "";

        tst::check_eq(std::string(p2.fields.package), std::string("libantigrain0-dbg"sv));
        tst::check_eq(std::string(p2.fields.version), std::string("2.8.7"sv));
        tst::check_eq(std::string(p2.fields.architecture), std::string("amd64"sv));
        tst::check_eq(std::string(p2.fields.source), std::string("libantigrain"sv));
        tst::check_eq(std::string(p2.fields.filename), std::string("pool/focal/main/liba/libantigrain/libantigrain0-dbg_2.8.7_amd64.deb"sv));
    });
});
}
