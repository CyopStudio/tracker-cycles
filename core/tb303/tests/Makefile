# Host tests of core/tb303 (parameters, patches, notes, controllers).
PATCHES ?=
test:
	$(CXX) -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined test_part.cpp ../tb303_part.cpp ../tb303_presets.cpp -o /tmp/tb303_test
	/tmp/tb303_test $(PATCHES)
.PHONY: test
