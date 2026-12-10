relic_add_test(relic_util_tests
    SOURCES
        UtilTests.cpp
    DEPS
        relic_util
    LABELS
        "util;rt-safety")

relic_add_test(relic_param_tests
    SOURCES
        ParamTests.cpp
    DEPS
        relic_params
    LABELS
        "params;rt-safety")
