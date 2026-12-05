include prorab.mk
include prorab-test.mk

$(eval $(call prorab-include, ../../../src/app/makefile))

# NOTE: prorab-config must be called here (not only via the included app makefile),
# because the include pushes/pops the config stack and would reset $(c) back to 'default'.
# This makes config/default.mk apply its 'rel' override, same as in tests/unit/makefile.
$(eval $(call prorab-config, ../../../config))

this__aptian_bin := $(abspath $(d)../../../src/app/out/$(c)/aptian)

this_test_cmd := $(d)test.sh $(this__aptian_bin)
this_test_deps := $(this__aptian_bin) $(d)arm64/myci_0.1.167_all.deb
this_test_ld_path := $(prorab_space)

$(eval $(prorab-test))