#include "tools/CoreBuildInfo.hpp"
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <string>

TEST_CASE("linked live core owns immutable build identity without a runtime repository") {
    const char* pointer = mamCoreBuildInfoJson();
    REQUIRE(pointer != nullptr);
    CHECK(pointer == mamCoreBuildInfoJson());
    const auto identity = nlohmann::json::parse(pointer);
    CHECK(identity.at("schema_version") == 1);
    CHECK(identity.at("component") == "core");
    CHECK(identity.at("cxx_standard") == 20);
    CHECK_FALSE(identity.at("version").get<std::string>().empty());
    CHECK_FALSE(identity.at("compiler_id").get<std::string>().empty());
    CHECK_FALSE(identity.at("build_type").get<std::string>().empty());
    const auto revision = identity.at("git_revision").get<std::string>();
    CHECK((revision == "unknown" || (revision.size() == 40 &&
        std::all_of(revision.begin(), revision.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        }))));
    CHECK((identity.at("git_dirty").is_boolean() || identity.at("git_dirty").is_null()));
    CHECK(identity.at("git_tag").is_string());
    CHECK(identity.at("asan").is_boolean());
    CHECK(identity.at("ubsan").is_boolean());
    CHECK(identity.at("tsan").is_boolean());
}
