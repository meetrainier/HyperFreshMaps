#include "hfm/tile.hpp"

#include <gtest/gtest.h>

TEST(Projection, EquatorAndWorldEndpoints) {
    const auto center = hfm::xyz(0, 0, 1);
    EXPECT_DOUBLE_EQ(center.x, 1);
    EXPECT_DOUBLE_EQ(center.y, 1);
    const auto northwest = hfm::xyz(-180, hfm::max_latitude, 1);
    EXPECT_DOUBLE_EQ(northwest.x, 0);
    EXPECT_DOUBLE_EQ(northwest.y, 0);
    const auto southeast = hfm::xyz(180, -hfm::max_latitude, 1);
    EXPECT_DOUBLE_EQ(southeast.x, 2);
    EXPECT_DOUBLE_EQ(southeast.y, 2);
    EXPECT_THROW(hfm::xyz(0, 90, 1), hfm::InputError);
}

TEST(TileKey, ChecksDomain) {
    EXPECT_EQ(hfm::tile_path({1, 1, 0}), "tiles/1/1/0.pbf");
    EXPECT_THROW(hfm::tile_path({1, 2, 0}), hfm::InputError);
    EXPECT_THROW(hfm::tile_path({31, 1, 0}), hfm::InputError);
}

TEST(Compiler, EmptyAndBufferedCandidates) {
    hfm::BuildStats stats;
    EXPECT_TRUE(hfm::compile_tile({1, 0, 0}, {}, stats).bytes.empty());
    const auto source = hfm::read_geojson(R"({"type":"FeatureCollection","features":[
        {"type":"Feature","id":"edge","properties":{"kind":"road"},
         "geometry":{"type":"LineString","coordinates":[[0,10],[0,11]]}}]})");
    const auto candidates = hfm::assign_tiles(source.features, {1, 1});
    ASSERT_EQ(candidates.size(), 2);
    for (const auto& [key, features] : candidates) {
        const auto tile = hfm::compile_tile(key, features, stats);
        ASSERT_FALSE(tile.bytes.empty());
        EXPECT_EQ(hfm::inspect_tile(key, tile.bytes)["layers"][0]["features"][0]["source_id"], "edge");
    }
}

TEST(Inspector, RejectsInvalidWire) {
    EXPECT_THROW(hfm::inspect_tile({0, 0, 0}, "\xff"), hfm::ValidationError);
}
