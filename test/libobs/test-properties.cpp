#include <catch2/catch_test_macros.hpp>

#include <obs-properties.h>

#include <memory>

TEST_CASE("Boolean list properties return added and inserted values", "[properties]")
{
	std::unique_ptr<obs_properties_t, decltype(&obs_properties_destroy)> properties(obs_properties_create(),
											obs_properties_destroy);
	REQUIRE(properties);

	obs_property_t *list = obs_properties_add_list(properties.get(), "enabled", "Enabled", OBS_COMBO_TYPE_LIST,
						       OBS_COMBO_FORMAT_BOOL);
	REQUIRE(list);
	REQUIRE(obs_property_list_add_bool(list, "Enabled", true) == 0);
	REQUIRE(obs_property_list_add_bool(list, "Disabled", false) == 1);
	CHECK(obs_property_list_item_bool(list, 0));
	CHECK_FALSE(obs_property_list_item_bool(list, 1));

	obs_property_list_insert_bool(list, 1, "Inserted", true);
	CHECK(obs_property_list_item_bool(list, 0));
	CHECK(obs_property_list_item_bool(list, 1));
	CHECK_FALSE(obs_property_list_item_bool(list, 2));
	CHECK_FALSE(obs_property_list_item_bool(list, 3));
}
